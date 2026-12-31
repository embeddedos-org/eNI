// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: framework/src/signal_processor.c — configuration checks, lifecycle,
// epoch accounting, per-channel state, reset and feature output.
//
// The band-pass response is covered by test_fw_bandpass.c. Artifact
// rejection, samples past a full epoch, and validation of the notch,
// low-pass, high-pass and custom filters are left out here because open
// fix PRs change them; every processor below uses an artifact threshold of
// 1e9 so no epoch is rejected, and feeds whole epochs only.

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/common.h"
#include "eni/dsp.h"
#include "eni_fw/signal_processor.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            tests_failed++;                                             \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            return;                                                     \
        }                                                               \
    } while (0)

#define NO_ARTIFACTS 1e9f
#define EPOCH        64
#define RATE         256u

/* Each processor holds 256 channels of epochs and filter state (~700 KB):
 * keep them off the stack. */
static eni_fw_signal_processor_t g_sp, g_ref;

static const eni_fw_filter_config_t k_lowpass  = { ENI_FW_FILTER_LOWPASS,  0.0f, 30.0f, 1 };

/* amp * sin(2 pi hz n / RATE) + dc, n = start .. start + n - 1 */
static void make_signal(float *out, int n, int start, float amp, float hz, float dc)
{
    for (int i = 0; i < n; i++)
        out[i] = amp * (float)sin(2.0 * M_PI * (double)hz * (double)(start + i) / (double)RATE) + dc;
}

static int features_equal(const eni_dsp_features_t *a, const eni_dsp_features_t *b)
{
    for (int k = 0; k < ENI_DSP_NUM_BANDS; k++)
        if (a->band_power[k] != b->band_power[k]) return 0;
    return a->total_power == b->total_power &&
           a->spectral_entropy == b->spectral_entropy &&
           a->hjorth_activity == b->hjorth_activity &&
           a->hjorth_mobility == b->hjorth_mobility &&
           a->hjorth_complexity == b->hjorth_complexity;
}

/* ── init ── */

static void test_init_rejects_bad_config(void)
{
    TEST(init_rejects_bad_config);
    CHECK(eni_fw_signal_processor_init(NULL, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_init(&g_sp, 0, EPOCH, RATE, NO_ARTIFACTS) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_init(&g_sp, -1, EPOCH, RATE, NO_ARTIFACTS) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_init(&g_sp, ENI_FW_SP_MAX_CHANNELS + 1, EPOCH, RATE,
                                       NO_ARTIFACTS) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_init(&g_sp, 1, 0, RATE, NO_ARTIFACTS) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_init(&g_sp, 1, ENI_DSP_MAX_FFT_SIZE * 2, RATE,
                                       NO_ARTIFACTS) == ENI_ERR_INVALID);
    /* The FFT needs a power of two. */
    memset(&g_sp, 0, sizeof(g_sp));
    CHECK(eni_fw_signal_processor_init(&g_sp, 1, 100, RATE, NO_ARTIFACTS) == ENI_ERR_INVALID);
    CHECK(!g_sp.initialized);
    PASS();
}

static void test_init_accepts_limits(void)
{
    TEST(init_accepts_limits);
    CHECK(eni_fw_signal_processor_init(&g_sp, ENI_FW_SP_MAX_CHANNELS, ENI_DSP_MAX_FFT_SIZE,
                                       RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(g_sp.initialized);
    CHECK(g_sp.num_channels == ENI_FW_SP_MAX_CHANNELS);
    CHECK(g_sp.epoch_size == ENI_DSP_MAX_FFT_SIZE);
    CHECK(g_sp.sample_rate == RATE);
    CHECK(g_sp.filter_count == 0);
    CHECK(g_sp.frames_processed == 0 && g_sp.artifacts_rejected == 0);
    CHECK(g_sp.epochs[ENI_FW_SP_MAX_CHANNELS - 1].capacity == ENI_DSP_MAX_FFT_SIZE);
    eni_fw_signal_processor_shutdown(&g_sp);

    CHECK(eni_fw_signal_processor_init(&g_sp, 1, 1, RATE, NO_ARTIFACTS) == ENI_OK);
    eni_fw_signal_processor_shutdown(&g_sp);
    PASS();
}

/* Re-initialising a processor that was used starts from a clean state. */
static void test_reinit_clears_state(void)
{
    TEST(reinit_clears_state);
    float x[EPOCH];
    eni_dsp_features_t f;
    make_signal(x, EPOCH, 0, 1.0f, 10.0f, 0.0f);
    CHECK(eni_fw_signal_processor_init(&g_sp, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_add_filter(&g_sp, &k_lowpass) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH, 0, &f) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH / 2, 0, &f) == ENI_ERR_TIMEOUT);
    eni_fw_signal_processor_shutdown(&g_sp);

    CHECK(eni_fw_signal_processor_init(&g_sp, 2, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(g_sp.filter_count == 0);
    CHECK(g_sp.frames_processed == 0);
    CHECK(g_sp.epochs[0].count == 0);
    eni_fw_signal_processor_shutdown(&g_sp);
    PASS();
}

/* ── add_filter ── */

static void test_add_filter_errors(void)
{
    TEST(add_filter_errors);
    memset(&g_sp, 0, sizeof(g_sp));
    CHECK(eni_fw_signal_processor_add_filter(NULL, &k_lowpass) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_add_filter(&g_sp, &k_lowpass) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_init(&g_sp, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_add_filter(&g_sp, NULL) == ENI_ERR_INVALID);
    CHECK(g_sp.filter_count == 0);
    eni_fw_signal_processor_shutdown(&g_sp);
    CHECK(eni_fw_signal_processor_add_filter(&g_sp, &k_lowpass) == ENI_ERR_INVALID);
    PASS();
}

static void test_add_filter_capacity(void)
{
    TEST(add_filter_capacity);
    CHECK(eni_fw_signal_processor_init(&g_sp, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    for (int i = 0; i < ENI_FW_SP_MAX_FILTERS; i++)
        CHECK(eni_fw_signal_processor_add_filter(&g_sp, &k_lowpass) == ENI_OK);
    CHECK(g_sp.filter_count == ENI_FW_SP_MAX_FILTERS);
    CHECK(eni_fw_signal_processor_add_filter(&g_sp, &k_lowpass) == ENI_ERR_OVERFLOW);
    CHECK(g_sp.filter_count == ENI_FW_SP_MAX_FILTERS);
    eni_fw_signal_processor_shutdown(&g_sp);
    PASS();
}

/* ── process ── */

static void test_process_errors(void)
{
    TEST(process_errors);
    float x[EPOCH] = {0};
    eni_dsp_features_t f;
    memset(&g_sp, 0, sizeof(g_sp));
    CHECK(eni_fw_signal_processor_process(NULL, x, EPOCH, 0, &f) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH, 0, &f) == ENI_ERR_INVALID);

    CHECK(eni_fw_signal_processor_init(&g_sp, 2, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_sp, NULL, EPOCH, 0, &f) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH, 0, NULL) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH, -1, &f) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH, 2, &f) == ENI_ERR_INVALID);
    /* Refused calls buffered nothing. */
    CHECK(g_sp.epochs[0].count == 0 && g_sp.epochs[1].count == 0);
    /* The last configured channel is valid. */
    CHECK(eni_fw_signal_processor_process(&g_sp, x, 1, 1, &f) == ENI_ERR_TIMEOUT);
    CHECK(g_sp.epochs[1].count == 1);

    eni_fw_signal_processor_shutdown(&g_sp);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH, 0, &f) == ENI_ERR_INVALID);
    PASS();
}

/* A partial epoch returns ENI_ERR_TIMEOUT and leaves features_out alone; the
 * call that fills it returns the features of the whole epoch. */
static void test_process_epoch_accounting(void)
{
    TEST(process_epoch_accounting);
    float x[EPOCH];
    eni_dsp_features_t f, sentinel, ref;
    make_signal(x, EPOCH, 0, 2.0f, 10.0f, 0.0f);
    static eni_dsp_fft_ctx_t fft;
    CHECK(eni_dsp_fft_init(&fft, EPOCH) == ENI_OK);
    CHECK(eni_dsp_extract_features(&fft, x, EPOCH, (float)RATE, &ref) == ENI_OK);

    CHECK(eni_fw_signal_processor_init(&g_sp, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    memset(&sentinel, 0x5a, sizeof(sentinel));
    f = sentinel;
    CHECK(eni_fw_signal_processor_process(&g_sp, x, 0, 0, &f) == ENI_ERR_TIMEOUT);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH - 1, 0, &f) == ENI_ERR_TIMEOUT);
    CHECK(memcmp(&f, &sentinel, sizeof(f)) == 0);
    CHECK(g_sp.frames_processed == 0);

    CHECK(eni_fw_signal_processor_process(&g_sp, x + EPOCH - 1, 1, 0, &f) == ENI_OK);
    CHECK(features_equal(&f, &ref));
    CHECK(features_equal(&g_sp.channel_features[0], &ref));
    CHECK(g_sp.frames_processed == 1);
    CHECK(g_sp.epochs[0].count == 0);

    /* The next epoch starts empty: one sample does not complete it. */
    f = sentinel;
    CHECK(eni_fw_signal_processor_process(&g_sp, x, 1, 0, &f) == ENI_ERR_TIMEOUT);
    CHECK(memcmp(&f, &sentinel, sizeof(f)) == 0);
    CHECK(eni_fw_signal_processor_process(&g_sp, x + 1, EPOCH - 1, 0, &f) == ENI_OK);
    CHECK(features_equal(&f, &ref));
    CHECK(g_sp.frames_processed == 2);
    CHECK(g_sp.artifacts_rejected == 0);
    eni_fw_signal_processor_shutdown(&g_sp);
    PASS();
}

/* With no filter the features are those of the raw epoch: a 10 Hz sine at
 * 256 Hz puts most of its power in the alpha band (8-13 Hz). */
static void test_features_of_sine(void)
{
    TEST(features_of_sine);
    float x[EPOCH];
    eni_dsp_features_t f;
    make_signal(x, EPOCH, 0, 1.0f, 10.0f, 0.0f);
    CHECK(eni_fw_signal_processor_init(&g_sp, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH, 0, &f) == ENI_OK);
    CHECK(f.total_power > 0.0f);
    for (int k = 0; k < ENI_DSP_NUM_BANDS; k++)
        if (k != 2) CHECK(f.band_power[2] > f.band_power[k]);
    CHECK(f.hjorth_activity > 0.4f && f.hjorth_activity < 0.6f); /* variance of a unit sine */
    eni_fw_signal_processor_shutdown(&g_sp);
    PASS();
}

/* The filter chain runs before the epoch: a 50 Hz high-pass takes most of
 * the power out of a 10 Hz sine. */
static void test_filter_is_applied(void)
{
    TEST(filter_is_applied);
    static const eni_fw_filter_config_t hp50 = { ENI_FW_FILTER_HIGHPASS, 50.0f, 0.0f, 1 };
    float x[EPOCH];
    eni_dsp_features_t raw, filtered;
    make_signal(x, EPOCH, 0, 1.0f, 10.0f, 0.0f);

    CHECK(eni_fw_signal_processor_init(&g_sp, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH, 0, &raw) == ENI_OK);
    eni_fw_signal_processor_shutdown(&g_sp);

    CHECK(eni_fw_signal_processor_init(&g_sp, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_add_filter(&g_sp, &hp50) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH, 0, &filtered) == ENI_OK);
    eni_fw_signal_processor_shutdown(&g_sp);

    CHECK(filtered.band_power[2] > 0.0f);
    CHECK(filtered.band_power[2] < 0.5f * raw.band_power[2]);
    PASS();
}

/* Each channel keeps its own epoch and filter state: feeding channel 0 does
 * not change what channel 1 produces. */
static void test_channels_are_independent(void)
{
    TEST(channels_are_independent);
    float dc[EPOCH], x[EPOCH];
    eni_dsp_features_t f0, f1, ref;
    for (int i = 0; i < EPOCH; i++) dc[i] = 40.0f;
    make_signal(x, EPOCH, 0, 1.0f, 20.0f, 0.0f);

    CHECK(eni_fw_signal_processor_init(&g_ref, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_add_filter(&g_ref, &k_lowpass) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_ref, x, EPOCH, 0, &ref) == ENI_OK);
    eni_fw_signal_processor_shutdown(&g_ref);

    CHECK(eni_fw_signal_processor_init(&g_sp, 2, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_add_filter(&g_sp, &k_lowpass) == ENI_OK);
    /* Half an epoch on channel 0 leaves channel 1 empty. */
    CHECK(eni_fw_signal_processor_process(&g_sp, dc, EPOCH / 2, 0, &f0) == ENI_ERR_TIMEOUT);
    CHECK(g_sp.epochs[1].count == 0);
    CHECK(eni_fw_signal_processor_process(&g_sp, dc + EPOCH / 2, EPOCH / 2, 0, &f0) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH, 1, &f1) == ENI_OK);
    CHECK(features_equal(&f1, &ref));
    CHECK(features_equal(&g_sp.channel_features[1], &ref));
    CHECK(features_equal(&g_sp.channel_features[0], &f0));
    CHECK(!features_equal(&f0, &f1));
    CHECK(g_sp.frames_processed == 2);
    eni_fw_signal_processor_shutdown(&g_sp);
    PASS();
}

/* ── reset ── */

/* reset() drops a partial epoch and clears filter memory, so the next epoch
 * matches a fresh processor; filters and counters are kept. */
static void test_reset_clears_epochs_and_filter_state(void)
{
    TEST(reset_clears_epochs_and_filter_state);
    float warm[EPOCH], x[EPOCH];
    eni_dsp_features_t f, ref;
    for (int i = 0; i < EPOCH; i++) warm[i] = 30.0f;
    make_signal(x, EPOCH, 0, 1.0f, 10.0f, 0.0f);

    CHECK(eni_fw_signal_processor_init(&g_ref, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_add_filter(&g_ref, &k_lowpass) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_ref, x, EPOCH, 0, &ref) == ENI_OK);
    eni_fw_signal_processor_shutdown(&g_ref);

    CHECK(eni_fw_signal_processor_init(&g_sp, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_add_filter(&g_sp, &k_lowpass) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_sp, warm, EPOCH, 0, &f) == ENI_OK);
    CHECK(eni_fw_signal_processor_process(&g_sp, warm, EPOCH / 2, 0, &f) == ENI_ERR_TIMEOUT);

    eni_fw_signal_processor_reset(&g_sp);
    CHECK(g_sp.epochs[0].count == 0);
    CHECK(g_sp.filter_count == 1);
    CHECK(g_sp.frames_processed == 1);

    /* Half an epoch is not enough after reset: the warm half was dropped. */
    CHECK(eni_fw_signal_processor_process(&g_sp, x, EPOCH / 2, 0, &f) == ENI_ERR_TIMEOUT);
    CHECK(eni_fw_signal_processor_process(&g_sp, x + EPOCH / 2, EPOCH / 2, 0, &f) == ENI_OK);
    CHECK(features_equal(&f, &ref));
    eni_fw_signal_processor_shutdown(&g_sp);
    PASS();
}

static void test_reset_and_shutdown_ignore_bad_processor(void)
{
    TEST(reset_and_shutdown_ignore_bad_processor);
    eni_fw_signal_processor_reset(NULL);
    eni_fw_signal_processor_shutdown(NULL);
    memset(&g_sp, 0, sizeof(g_sp));
    g_sp.epochs[0].count = 7; /* not initialised: reset must not touch it */
    eni_fw_signal_processor_reset(&g_sp);
    CHECK(g_sp.epochs[0].count == 7);
    eni_fw_signal_processor_shutdown(&g_sp);
    CHECK(!g_sp.initialized);

    CHECK(eni_fw_signal_processor_init(&g_sp, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    eni_fw_signal_processor_shutdown(&g_sp);
    CHECK(!g_sp.initialized);
    eni_fw_signal_processor_shutdown(&g_sp); /* second shutdown is a no-op */
    CHECK(!g_sp.initialized);
    PASS();
}

/* ── process_multi ── */

static void test_multi_errors(void)
{
    TEST(multi_errors);
    float x[2] = {0};
    eni_dsp_features_t f[2];
    memset(&g_sp, 0, sizeof(g_sp));
    CHECK(eni_fw_signal_processor_process_multi(NULL, x, 1, f) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_process_multi(&g_sp, x, 1, f) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_init(&g_sp, 2, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    CHECK(eni_fw_signal_processor_process_multi(&g_sp, NULL, 1, f) == ENI_ERR_INVALID);
    CHECK(eni_fw_signal_processor_process_multi(&g_sp, x, 1, NULL) == ENI_ERR_INVALID);
    CHECK(g_sp.epochs[0].count == 0);
    CHECK(eni_fw_signal_processor_process_multi(&g_sp, x, 0, f) == ENI_ERR_TIMEOUT);
    eni_fw_signal_processor_shutdown(&g_sp);
    PASS();
}

/* Interleaved frames are split by channel: each channel's features equal
 * those of its samples fed alone. */
static void test_multi_deinterleaves(void)
{
    TEST(multi_deinterleaves);
    static float frames[EPOCH * 3];
    float ch[3][EPOCH];
    eni_dsp_features_t out[3], sentinel, ref;
    make_signal(ch[0], EPOCH, 0, 1.0f, 6.0f, 0.0f);
    make_signal(ch[1], EPOCH, 0, 2.0f, 10.0f, 0.0f);
    make_signal(ch[2], EPOCH, 0, 0.5f, 20.0f, 1.0f);
    for (int n = 0; n < EPOCH; n++)
        for (int c = 0; c < 3; c++) frames[n * 3 + c] = ch[c][n];

    CHECK(eni_fw_signal_processor_init(&g_sp, 3, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
    memset(&sentinel, 0x5a, sizeof(sentinel));
    for (int c = 0; c < 3; c++) out[c] = sentinel;
    CHECK(eni_fw_signal_processor_process_multi(&g_sp, frames, EPOCH - 1, out) == ENI_ERR_TIMEOUT);
    for (int c = 0; c < 3; c++) CHECK(memcmp(&out[c], &sentinel, sizeof(sentinel)) == 0);
    CHECK(g_sp.epochs[2].count == EPOCH - 1);
    CHECK(eni_fw_signal_processor_process_multi(&g_sp, frames + (EPOCH - 1) * 3, 1, out) == ENI_OK);
    CHECK(g_sp.frames_processed == 3);

    for (int c = 0; c < 3; c++) {
        CHECK(eni_fw_signal_processor_init(&g_ref, 1, EPOCH, RATE, NO_ARTIFACTS) == ENI_OK);
        CHECK(eni_fw_signal_processor_process(&g_ref, ch[c], EPOCH, 0, &ref) == ENI_OK);
        eni_fw_signal_processor_shutdown(&g_ref);
        CHECK(features_equal(&out[c], &ref));
    }
    eni_fw_signal_processor_shutdown(&g_sp);
    PASS();
}

int main(void)
{
    printf("=== ENI Framework Signal Processor Tests ===\n");
    test_init_rejects_bad_config();
    test_init_accepts_limits();
    test_reinit_clears_state();
    test_add_filter_errors();
    test_add_filter_capacity();
    test_process_errors();
    test_process_epoch_accounting();
    test_features_of_sine();
    test_filter_is_applied();
    test_channels_are_independent();
    test_reset_clears_epochs_and_filter_state();
    test_reset_and_shutdown_ignore_bad_processor();
    test_multi_errors();
    test_multi_deinterleaves();
    printf("\n=== %d passed, %d failed ===\n", tests_passed, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
