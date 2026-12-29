// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for session, calibration, and profile modules

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include "eni/session.h"
#include "eni/profile.h"
#include "eni/calibration.h"
#include "eni/transfer.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static int state_change_count = 0;
static void on_state_change(eni_session_state_t old, eni_session_state_t new, void *data)
{
    (void)old; (void)new; (void)data;
    state_change_count++;
}

static void test_session_lifecycle(void)
{
    TEST(session_lifecycle);
    eni_session_t session;
    assert(eni_session_init(&session) == ENI_OK);
    assert(eni_session_get_state(&session) == ENI_SESSION_IDLE);

    eni_session_set_callback(&session, on_state_change, NULL);
    state_change_count = 0;

    assert(eni_session_set_subject(&session, "subject-001") == ENI_OK);
    assert(eni_session_set_description(&session, "Test session") == ENI_OK);
    assert(eni_session_set_meta(&session, "paradigm", "P300") == ENI_OK);

    assert(strcmp(eni_session_get_meta(&session, "paradigm"), "P300") == 0);

    assert(eni_session_start_calibration(&session) == ENI_OK);
    assert(eni_session_get_state(&session) == ENI_SESSION_CALIBRATING);

    assert(eni_session_start(&session) == ENI_OK);
    assert(eni_session_get_state(&session) == ENI_SESSION_RUNNING);

    assert(eni_session_pause(&session) == ENI_OK);
    assert(eni_session_get_state(&session) == ENI_SESSION_PAUSED);

    assert(eni_session_resume(&session) == ENI_OK);
    assert(eni_session_get_state(&session) == ENI_SESSION_RUNNING);

    assert(eni_session_stop(&session) == ENI_OK);
    assert(eni_session_get_state(&session) == ENI_SESSION_STOPPED);

    assert(state_change_count == 5);
    eni_session_destroy(&session);
    PASS();
}

static void test_session_meta_long_key(void)
{
    TEST(session_meta_long_key);
    eni_session_t session;
    assert(eni_session_init(&session) == ENI_OK);

    /* Longer than eni_session_meta_t.key holds */
    char key[sizeof(session.metadata[0].key) + 16];
    memset(key, 'k', sizeof(key) - 1);
    key[sizeof(key) - 1] = '\0';

    assert(eni_session_set_meta(&session, key, "first") == ENI_OK);
    const char *v = eni_session_get_meta(&session, key);
    if (!v || strcmp(v, "first") != 0) { FAIL("get_meta did not find the long key"); eni_session_destroy(&session); return; }

    /* Setting it again updates the entry instead of adding a second one */
    assert(eni_session_set_meta(&session, key, "second") == ENI_OK);
    if (session.meta_count != 1) { FAIL("long key was stored twice"); eni_session_destroy(&session); return; }
    v = eni_session_get_meta(&session, key);
    if (!v || strcmp(v, "second") != 0) { FAIL("long key was not updated"); eni_session_destroy(&session); return; }

    /* A short key is still matched exactly, not by prefix */
    assert(eni_session_set_meta(&session, "run", "1") == ENI_OK);
    if (eni_session_get_meta(&session, "run.extra") != NULL) { FAIL("short key matched by prefix"); eni_session_destroy(&session); return; }

    eni_session_destroy(&session);
    PASS();
}

static void test_profile_save_load(void)
{
    TEST(profile_save_load);
    const char *path = "/tmp/eni_test_profile.json";

    eni_profile_t profile;
    assert(eni_profile_init(&profile, "user-42") == ENI_OK);
    strncpy(profile.name, "Test User", sizeof(profile.name) - 1);
    profile.num_classes = 4;
    profile.confidence_threshold = 0.85f;

    eni_profile_set_channel_cal(&profile, 0, 1.5f, -0.1f, 15.0f);
    eni_profile_set_channel_cal(&profile, 1, 1.3f, 0.05f, 20.0f);
    eni_profile_update_session(&profile, 60000);

    assert(eni_profile_save(&profile, path) == ENI_OK);

    eni_profile_t loaded;
    assert(eni_profile_load(&loaded, path) == ENI_OK);
    assert(strcmp(loaded.user_id, "user-42") == 0);
    assert(loaded.num_classes == 4);
    assert(loaded.total_sessions == 1);
    assert(loaded.valid);
    PASS();
}

/* The per-channel calibration written by eni_profile_save() must come back
 * from eni_profile_load(); otherwise a reloaded profile has gain 0 on every
 * channel. */
static void test_profile_load_keeps_channel_calibration(void)
{
    TEST(profile_load_keeps_channel_calibration);
    const char *path = "/tmp/eni_test_profile_cal.json";

    eni_profile_t profile;
    assert(eni_profile_init(&profile, "user-43") == ENI_OK);
    assert(eni_profile_set_channel_cal(&profile, 0, 1.5f, -0.1f, 15.0f) == ENI_OK);
    assert(eni_profile_set_channel_cal(&profile, 1, 1.25f, 0.05f, 20.5f) == ENI_OK);
    assert(eni_profile_save(&profile, path) == ENI_OK);

    eni_profile_t loaded;
    assert(eni_profile_load(&loaded, path) == ENI_OK);
    remove(path);

    const float gain[2] = {1.5f, 1.25f}, offset[2] = {-0.1f, 0.05f}, imp[2] = {15.0f, 20.5f};
    if (loaded.num_channels != 2) { FAIL("num_channels"); return; }
    for (int ch = 0; ch < 2; ch++) {
        if (fabsf(loaded.channel_gains[ch] - gain[ch]) > 1e-5f ||
            fabsf(loaded.channel_offsets[ch] - offset[ch]) > 1e-5f ||
            fabsf(loaded.impedance_baseline[ch] - imp[ch]) > 1e-2f) {
            char msg[160];
            snprintf(msg, sizeof(msg), "ch%d gain=%g offset=%g impedance=%g", ch,
                     loaded.channel_gains[ch], loaded.channel_offsets[ch],
                     loaded.impedance_baseline[ch]);
            FAIL(msg);
            return;
        }
    }
    PASS();
}

static void test_calibration_pipeline(void)
{
    TEST(calibration_pipeline);
    eni_calibration_t cal;
    assert(eni_calibration_init(&cal, 4, 256.0f) == ENI_OK);

    /* Stage 1: Impedance */
    assert(eni_calibration_start_impedance(&cal) == ENI_OK);
    float impedances[] = {10.0f, 15.0f, 20.0f, 12.0f};
    assert(eni_calibration_submit_impedance(&cal, impedances, 4) == ENI_OK);

    /* Stage 2: Baseline */
    assert(eni_calibration_start_baseline(&cal) == ENI_OK);
    for (int s = 0; s < 100; s++) {
        float samples[] = {0.1f, 0.2f, 0.15f, 0.12f};
        assert(eni_calibration_push_baseline_sample(&cal, samples, 4) == ENI_OK);
    }
    assert(eni_calibration_finalize_baseline(&cal) == ENI_OK);

    /* Stage 3: Thresholds */
    assert(eni_calibration_compute_thresholds(&cal, 0.95f) == ENI_OK);
    assert(eni_calibration_get_stage(&cal) == ENI_CAL_THRESHOLD);

    /* Stage 4: Validation */
    assert(eni_calibration_start_validation(&cal) == ENI_OK);
    for (int t = 0; t < 10; t++) {
        eni_calibration_submit_trial(&cal, t < 8); /* 80% accuracy */
    }
    assert(eni_calibration_get_accuracy(&cal) >= 0.7f);

    eni_profile_t profile;
    eni_profile_init(&profile, "cal-user");
    assert(eni_calibration_finalize(&cal, &profile) == ENI_OK);
    assert(eni_calibration_get_stage(&cal) == ENI_CAL_COMPLETE);
    assert(profile.num_channels == 4);

    eni_calibration_destroy(&cal);
    PASS();
}

static void test_calibration_baseline_with_offset(void)
{
    TEST(calibration_baseline_with_offset);
    /* A channel with a 4096 uV DC offset and +/-0.5 uV of signal: the
     * samples and their squares are all exact in double, so the baseline
     * must come out as mean 4096, std 0.5. */
    eni_calibration_t cal;
    assert(eni_calibration_init(&cal, 1, 256.0f) == ENI_OK);
    assert(eni_calibration_start_baseline(&cal) == ENI_OK);
    for (int s = 0; s < 256; s++) {
        float sample = (s % 2 == 0) ? 4096.5f : 4095.5f;
        assert(eni_calibration_push_baseline_sample(&cal, &sample, 1) == ENI_OK);
    }
    assert(eni_calibration_finalize_baseline(&cal) == ENI_OK);

    float mean = cal.baseline_mean[0];
    float std = cal.baseline_std[0];
    eni_calibration_destroy(&cal);
    if (mean != 4096.0f) {
        printf("(mean %.6f, expected 4096) ", (double)mean);
        FAIL("baseline mean");
        return;
    }
    if (std < 0.499f || std > 0.501f) {
        printf("(std %.6f, expected 0.5) ", (double)std);
        FAIL("baseline std");
        return;
    }
    PASS();
}

static void test_transfer_learning(void)
{
    TEST(transfer_learning);
    eni_transfer_t xfer;
    assert(eni_transfer_init(&xfer, 5) == ENI_OK);

    /* Source data */
    float src_data[50]; /* 10 samples x 5 features */
    for (int i = 0; i < 50; i++) src_data[i] = (float)i * 0.1f;
    assert(eni_transfer_fit_source(&xfer, src_data, 10) == ENI_OK);

    /* Target data — different distribution */
    float tgt_data[50];
    for (int i = 0; i < 50; i++) tgt_data[i] = (float)i * 0.2f + 1.0f;
    assert(eni_transfer_fit_target(&xfer, tgt_data, 10) == ENI_OK);

    assert(eni_transfer_compute_alignment(&xfer) == ENI_OK);
    assert(xfer.fitted);

    float input[5] = {0.5f, 1.0f, 1.5f, 2.0f, 2.5f};
    float output[5];
    assert(eni_transfer_apply(&xfer, input, output, 5) == ENI_OK);
    /* Output should be in target distribution space */
    PASS();
}

/* Two features, eight samples: feature 0 keeps one value, feature 1 varies. */
static void fill_flat_and_varying(float *data, float flat, float low, float high)
{
    for (int s = 0; s < 8; s++) {
        data[s * 2] = flat;
        data[s * 2 + 1] = s % 2 ? high : low;
    }
}

/* A channel that is flat in the source session and works in the target one */
static void test_transfer_flat_source_feature(void)
{
    static eni_transfer_t xfer;
    float src[16], tgt[16];
    TEST(transfer_flat_source_feature);
    fill_flat_and_varying(src, 5.0f, 1.0f, 3.0f);
    fill_flat_and_varying(tgt, 0.0f, 10.0f, 14.0f);
    for (int s = 0; s < 8; s++) tgt[s * 2] = s % 2 ? 4.0f : 2.0f;

    assert(eni_transfer_init(&xfer, 2) == ENI_OK);
    assert(eni_transfer_fit_source(&xfer, src, 8) == ENI_OK);
    assert(eni_transfer_fit_target(&xfer, tgt, 8) == ENI_OK);
    assert(eni_transfer_compute_alignment(&xfer) == ENI_OK);

    const float in[2] = {5.5f, 3.0f};
    float out[2];
    assert(eni_transfer_apply(&xfer, in, out, 2) == ENI_OK);
    /* 0.5 above the source mean is 0.5 above the target mean */
    if (fabsf(out[0] - 3.5f) > 1e-4f) { FAIL("flat feature was scaled"); return; }
    /* The other feature is still scaled by 2 / 1 */
    if (fabsf(out[1] - 14.0f) > 1e-4f) { FAIL("varying feature is wrong"); return; }
    PASS();
}

/* The mean of equal samples can be rounded, which must not count as variation */
static void test_transfer_flat_feature_with_rounded_mean(void)
{
    static eni_transfer_t xfer;
    float src[7], tgt[7];
    TEST(transfer_flat_feature_with_rounded_mean);
    for (int s = 0; s < 7; s++) {
        src[s] = 1000.1f;
        tgt[s] = (float)s;
    }
    assert(eni_transfer_init(&xfer, 1) == ENI_OK);
    assert(eni_transfer_fit_source(&xfer, src, 7) == ENI_OK);
    assert(eni_transfer_fit_target(&xfer, tgt, 7) == ENI_OK);
    assert(eni_transfer_compute_alignment(&xfer) == ENI_OK);

    const float in = 1001.1f;
    float out;
    assert(eni_transfer_apply(&xfer, &in, &out, 1) == ENI_OK);
    if (fabsf(out - 4.0f) > 1e-2f) { FAIL("flat feature was scaled"); return; }
    PASS();
}

int main(void)
{
    printf("=== Session & Calibration Tests ===\n");
    test_session_lifecycle();
    test_session_meta_long_key();
    test_profile_save_load();
    test_profile_load_keeps_channel_calibration();
    test_calibration_pipeline();
    test_calibration_baseline_with_offset();
    test_transfer_learning();
    test_transfer_flat_source_feature();
    test_transfer_flat_feature_with_rounded_mean();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
