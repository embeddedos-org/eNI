// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for the auto-calibration pipeline: argument checks, stage gating,
// progress callbacks, baseline statistics, thresholds and profile transfer

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/calibration.h"
#include "eni/profile.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)
/* Fail the current test and leave it; works with NDEBUG builds too. */
#define CHECK(cond, msg) do { if (!(cond)) { FAIL(msg); return; } } while(0)
#define CHECK_CAL(cond, msg) do { if (!(cond)) { eni_calibration_destroy(&cal); FAIL(msg); return; } } while(0)

static int approx(float a, float b) { return fabsf(a - b) <= 1e-4f; }

/* ---- progress callback recorder ---- */
typedef struct {
    int             calls;
    eni_cal_stage_t last_stage;
    float           last_progress;
    void           *last_data;
} progress_log_t;

static progress_log_t g_log;

static void record_progress(eni_cal_stage_t stage, float progress, void *user_data)
{
    g_log.calls++;
    g_log.last_stage = stage;
    g_log.last_progress = progress;
    g_log.last_data = user_data;
}

/* Run baseline with ch0 alternating 1,3 (mean 2, std 1) and ch1 constant 5
 * (mean 5, std 0) for `pairs` pairs of samples. */
static eni_status_t run_baseline(eni_calibration_t *cal, int pairs)
{
    eni_status_t rc = eni_calibration_start_baseline(cal);
    if (rc != ENI_OK) return rc;
    for (int i = 0; i < pairs; i++) {
        const float lo[2] = {1.0f, 5.0f};
        const float hi[2] = {3.0f, 5.0f};
        if ((rc = eni_calibration_push_baseline_sample(cal, lo, 2)) != ENI_OK) return rc;
        if ((rc = eni_calibration_push_baseline_sample(cal, hi, 2)) != ENI_OK) return rc;
    }
    return eni_calibration_finalize_baseline(cal);
}

static void test_init_args_and_defaults(void)
{
    TEST(cal_init_args_and_defaults);
    eni_calibration_t cal;
    CHECK(eni_calibration_init(NULL, 4, 256.0f) == ENI_ERR_INVALID, "NULL cal accepted");
    CHECK(eni_calibration_init(&cal, 0, 256.0f) == ENI_ERR_INVALID, "0 channels accepted");
    CHECK(eni_calibration_init(&cal, -1, 256.0f) == ENI_ERR_INVALID, "negative channels accepted");
    CHECK(eni_calibration_init(&cal, ENI_CAL_MAX_CHANNELS + 1, 256.0f) == ENI_ERR_INVALID,
          "more than ENI_CAL_MAX_CHANNELS accepted");

    CHECK(eni_calibration_init(&cal, ENI_CAL_MAX_CHANNELS, 256.0f) == ENI_OK, "max channels rejected");
    CHECK_CAL(eni_calibration_get_stage(&cal) == ENI_CAL_IDLE, "initial stage not IDLE");
    CHECK_CAL(eni_calibration_get_accuracy(&cal) == 0.0f, "initial accuracy not 0");
    CHECK_CAL(cal.impedance_threshold == 50.0f, "default impedance threshold not 50 kOhm");
    CHECK_CAL(cal.percentile == 0.95f, "default percentile not 0.95");
    eni_calibration_destroy(&cal);

    /* NULL getters */
    CHECK(eni_calibration_get_stage(NULL) == ENI_CAL_IDLE, "get_stage(NULL) not IDLE");
    CHECK(eni_calibration_get_accuracy(NULL) == 0.0f, "get_accuracy(NULL) not 0");
    PASS();
}

static void test_uninitialized_and_destroyed(void)
{
    TEST(cal_uninitialized_and_destroyed);
    eni_calibration_t cal;
    memset(&cal, 0, sizeof(cal));
    float imp[1] = {1.0f};

    /* Never initialized */
    CHECK(eni_calibration_set_callback(&cal, record_progress, NULL) == ENI_ERR_INVALID, "set_callback on uninit");
    CHECK(eni_calibration_start_impedance(&cal) == ENI_ERR_INVALID, "start_impedance on uninit");
    CHECK(eni_calibration_start_baseline(&cal) == ENI_ERR_INVALID, "start_baseline on uninit");
    CHECK(eni_calibration_compute_thresholds(&cal, 0.95f) == ENI_ERR_INVALID, "compute_thresholds on uninit");
    CHECK(eni_calibration_start_validation(&cal) == ENI_ERR_INVALID, "start_validation on uninit");
    CHECK(eni_calibration_finalize(&cal, NULL) == ENI_ERR_INVALID, "finalize on uninit");

    /* NULL handle */
    CHECK(eni_calibration_set_callback(NULL, record_progress, NULL) == ENI_ERR_INVALID, "set_callback(NULL)");
    CHECK(eni_calibration_submit_impedance(NULL, imp, 1) == ENI_ERR_INVALID, "submit_impedance(NULL)");
    CHECK(eni_calibration_push_baseline_sample(NULL, imp, 1) == ENI_ERR_INVALID, "push_baseline(NULL)");
    CHECK(eni_calibration_finalize_baseline(NULL) == ENI_ERR_INVALID, "finalize_baseline(NULL)");
    CHECK(eni_calibration_submit_trial(NULL, true) != ENI_OK, "submit_trial(NULL) succeeded");
    eni_calibration_destroy(NULL);

    /* Destroyed: every stage call refused, second destroy is a no-op */
    CHECK(eni_calibration_init(&cal, 1, 256.0f) == ENI_OK, "init failed");
    eni_calibration_destroy(&cal);
    CHECK(eni_calibration_start_impedance(&cal) == ENI_ERR_INVALID, "start_impedance after destroy");
    CHECK(eni_calibration_start_baseline(&cal) == ENI_ERR_INVALID, "start_baseline after destroy");
    CHECK(eni_calibration_finalize(&cal, NULL) == ENI_ERR_INVALID, "finalize after destroy");
    eni_calibration_destroy(&cal);
    PASS();
}

static void test_stage_gating(void)
{
    TEST(cal_stage_gating);
    eni_calibration_t cal;
    CHECK(eni_calibration_init(&cal, 2, 256.0f) == ENI_OK, "init failed");
    const float two[2] = {1.0f, 2.0f};

    /* Each submit/push is refused outside its own stage */
    CHECK_CAL(eni_calibration_submit_impedance(&cal, two, 2) == ENI_ERR_RUNTIME, "impedance accepted while IDLE");
    CHECK_CAL(eni_calibration_push_baseline_sample(&cal, two, 2) == ENI_ERR_RUNTIME, "baseline sample accepted while IDLE");
    CHECK_CAL(eni_calibration_finalize_baseline(&cal) == ENI_ERR_RUNTIME, "baseline finalized while IDLE");
    CHECK_CAL(eni_calibration_submit_trial(&cal, true) == ENI_ERR_RUNTIME, "trial accepted while IDLE");

    CHECK_CAL(eni_calibration_start_impedance(&cal) == ENI_OK, "start_impedance failed");
    CHECK_CAL(eni_calibration_get_stage(&cal) == ENI_CAL_IMPEDANCE_CHECK, "stage not IMPEDANCE_CHECK");
    CHECK_CAL(eni_calibration_submit_impedance(&cal, NULL, 2) == ENI_ERR_INVALID, "NULL impedances accepted");
    CHECK_CAL(eni_calibration_push_baseline_sample(&cal, two, 2) == ENI_ERR_RUNTIME, "baseline sample accepted in impedance stage");
    CHECK_CAL(eni_calibration_submit_trial(&cal, true) == ENI_ERR_RUNTIME, "trial accepted in impedance stage");

    CHECK_CAL(eni_calibration_start_baseline(&cal) == ENI_OK, "start_baseline failed");
    CHECK_CAL(eni_calibration_get_stage(&cal) == ENI_CAL_BASELINE, "stage not BASELINE");
    /* No samples yet: nothing to finalize */
    CHECK_CAL(eni_calibration_finalize_baseline(&cal) == ENI_ERR_RUNTIME, "baseline finalized with 0 samples");
    CHECK_CAL(eni_calibration_push_baseline_sample(&cal, NULL, 2) == ENI_ERR_INVALID, "NULL samples accepted");
    CHECK_CAL(eni_calibration_submit_impedance(&cal, two, 2) == ENI_ERR_RUNTIME, "impedance accepted in baseline stage");
    CHECK_CAL(eni_calibration_push_baseline_sample(&cal, two, 2) == ENI_OK, "baseline sample refused in baseline stage");
    CHECK_CAL(eni_calibration_finalize_baseline(&cal) == ENI_OK, "finalize_baseline failed");

    CHECK_CAL(eni_calibration_compute_thresholds(&cal, 0.95f) == ENI_OK, "compute_thresholds failed");
    CHECK_CAL(eni_calibration_get_stage(&cal) == ENI_CAL_THRESHOLD, "stage not THRESHOLD");
    CHECK_CAL(eni_calibration_push_baseline_sample(&cal, two, 2) == ENI_ERR_RUNTIME, "baseline sample accepted after baseline");
    CHECK_CAL(eni_calibration_finalize_baseline(&cal) == ENI_ERR_RUNTIME, "baseline finalized after baseline");

    CHECK_CAL(eni_calibration_start_validation(&cal) == ENI_OK, "start_validation failed");
    CHECK_CAL(eni_calibration_get_stage(&cal) == ENI_CAL_VALIDATION, "stage not VALIDATION");
    CHECK_CAL(eni_calibration_submit_trial(&cal, true) == ENI_OK, "trial refused in validation stage");
    eni_calibration_destroy(&cal);
    PASS();
}

static void test_progress_callback(void)
{
    TEST(cal_progress_callback);
    eni_calibration_t cal;
    /* 1 Hz: the 30 s baseline target is 30 samples */
    CHECK(eni_calibration_init(&cal, 1, 1.0f) == ENI_OK, "init failed");
    int tag = 0;
    memset(&g_log, 0, sizeof(g_log));
    CHECK_CAL(eni_calibration_set_callback(&cal, record_progress, &tag) == ENI_OK, "set_callback failed");

    CHECK_CAL(eni_calibration_start_impedance(&cal) == ENI_OK, "start_impedance failed");
    CHECK_CAL(g_log.calls == 1 && g_log.last_stage == ENI_CAL_IMPEDANCE_CHECK && g_log.last_progress == 0.0f,
              "start_impedance did not report (IMPEDANCE_CHECK, 0)");
    CHECK_CAL(g_log.last_data == &tag, "user data not passed to callback");
    const float imp = 10.0f;
    CHECK_CAL(eni_calibration_submit_impedance(&cal, &imp, 1) == ENI_OK, "submit_impedance failed");
    CHECK_CAL(g_log.calls == 2 && g_log.last_progress == 1.0f, "submit_impedance did not report 1.0");

    CHECK_CAL(eni_calibration_start_baseline(&cal) == ENI_OK, "start_baseline failed");
    const float s = 0.0f;
    for (int i = 0; i < 15; i++)
        CHECK_CAL(eni_calibration_push_baseline_sample(&cal, &s, 1) == ENI_OK, "push failed");
    CHECK_CAL(g_log.last_stage == ENI_CAL_BASELINE && approx(g_log.last_progress, 0.5f),
              "baseline progress after 15 of 30 samples not 0.5");
    for (int i = 0; i < 25; i++)
        CHECK_CAL(eni_calibration_push_baseline_sample(&cal, &s, 1) == ENI_OK, "push failed");
    CHECK_CAL(g_log.last_progress == 1.0f, "baseline progress past the target not clamped to 1.0");

    CHECK_CAL(eni_calibration_start_validation(&cal) == ENI_OK, "start_validation failed");
    CHECK_CAL(eni_calibration_submit_trial(&cal, true) == ENI_OK, "trial failed");
    CHECK_CAL(eni_calibration_submit_trial(&cal, false) == ENI_OK, "trial failed");
    CHECK_CAL(g_log.last_stage == ENI_CAL_VALIDATION && approx(g_log.last_progress, 0.5f),
              "validation progress is not the running accuracy");

    /* Clearing the callback stops notifications */
    int before = g_log.calls;
    CHECK_CAL(eni_calibration_set_callback(&cal, NULL, NULL) == ENI_OK, "clear callback failed");
    CHECK_CAL(eni_calibration_submit_trial(&cal, true) == ENI_OK, "trial failed");
    CHECK_CAL(g_log.calls == before, "callback called after being cleared");
    eni_calibration_destroy(&cal);
    PASS();
}

static void test_zero_sample_rate_progress(void)
{
    TEST(cal_zero_sample_rate_progress);
    eni_calibration_t cal;
    CHECK(eni_calibration_init(&cal, 1, 0.0f) == ENI_OK, "init failed");
    memset(&g_log, 0, sizeof(g_log));
    CHECK_CAL(eni_calibration_set_callback(&cal, record_progress, NULL) == ENI_OK, "set_callback failed");
    CHECK_CAL(eni_calibration_start_baseline(&cal) == ENI_OK, "start_baseline failed");
    const float s = 1.0f;
    CHECK_CAL(eni_calibration_push_baseline_sample(&cal, &s, 1) == ENI_OK, "push failed");
    /* No target to divide by: reported as done, not NaN or inf */
    CHECK_CAL(g_log.last_progress == 1.0f, "progress with a zero target not 1.0");
    eni_calibration_destroy(&cal);
    PASS();
}

static void test_baseline_statistics(void)
{
    TEST(cal_baseline_statistics);
    eni_calibration_t cal;
    CHECK(eni_calibration_init(&cal, 3, 256.0f) == ENI_OK, "init failed");
    /* Channel 2 is never supplied (samples carry 2 channels) */
    CHECK_CAL(run_baseline(&cal, 50) == ENI_OK, "baseline failed");
    CHECK_CAL(cal.baseline_samples == 100, "sample count wrong");
    CHECK_CAL(approx(cal.baseline_mean[0], 2.0f) && approx(cal.baseline_std[0], 1.0f), "ch0 mean/std not 2/1");
    CHECK_CAL(approx(cal.baseline_mean[1], 5.0f) && cal.baseline_std[1] == 0.0f, "ch1 mean/std not 5/0");
    CHECK_CAL(cal.baseline_mean[2] == 0.0f && cal.baseline_std[2] == 0.0f, "unsupplied channel not 0");

    /* Samples with more channels than configured: extra ones are ignored */
    const float wide[4] = {7.0f, 7.0f, 7.0f, 99.0f};
    CHECK_CAL(eni_calibration_start_baseline(&cal) == ENI_OK, "restart baseline failed");
    CHECK_CAL(eni_calibration_push_baseline_sample(&cal, wide, 4) == ENI_OK, "push failed");
    CHECK_CAL(eni_calibration_finalize_baseline(&cal) == ENI_OK, "finalize failed");
    /* Restarting the baseline discarded the earlier sums */
    CHECK_CAL(cal.baseline_samples == 1, "restart did not reset the sample count");
    CHECK_CAL(approx(cal.baseline_mean[0], 7.0f) && approx(cal.baseline_mean[2], 7.0f), "restart kept old sums");
    eni_calibration_destroy(&cal);
    PASS();
}

static void test_threshold_percentiles(void)
{
    TEST(cal_threshold_percentiles);
    static const struct { float pct; float z; } cases[] = {
        { 0.999f, 2.326f }, { 0.99f, 2.326f }, { 0.97f, 1.645f }, { 0.95f, 1.645f },
        { 0.92f, 1.282f },  { 0.90f, 1.282f }, { 0.89f, 1.0f },   { 0.0f, 1.0f },
    };
    eni_calibration_t cal;
    CHECK(eni_calibration_init(&cal, 2, 256.0f) == ENI_OK, "init failed");
    CHECK_CAL(run_baseline(&cal, 10) == ENI_OK, "baseline failed");
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        CHECK_CAL(eni_calibration_compute_thresholds(&cal, cases[i].pct) == ENI_OK, "compute_thresholds failed");
        /* ch0: mean 2, std 1 -> 2 + z; ch1: std 0 -> mean */
        if (!approx(cal.thresholds[0], 2.0f + cases[i].z) || !approx(cal.thresholds[1], 5.0f)) {
            char msg[96];
            snprintf(msg, sizeof(msg), "percentile %.3f: threshold %.4f, want %.4f",
                     (double)cases[i].pct, (double)cal.thresholds[0], (double)(2.0f + cases[i].z));
            eni_calibration_destroy(&cal);
            FAIL(msg);
            return;
        }
        CHECK_CAL(cal.percentile == cases[i].pct, "percentile not stored");
    }
    eni_calibration_destroy(&cal);
    PASS();
}

static void test_finalize_accuracy_gate(void)
{
    TEST(cal_finalize_accuracy_gate);
    eni_calibration_t cal;

    /* 2/5 = 40%: below the 60% gate -> failed */
    CHECK(eni_calibration_init(&cal, 1, 256.0f) == ENI_OK, "init failed");
    CHECK_CAL(eni_calibration_start_validation(&cal) == ENI_OK, "start_validation failed");
    for (int t = 0; t < 5; t++) CHECK_CAL(eni_calibration_submit_trial(&cal, t < 2) == ENI_OK, "trial failed");
    CHECK_CAL(approx(eni_calibration_get_accuracy(&cal), 0.4f), "accuracy not 0.4");
    CHECK_CAL(eni_calibration_finalize(&cal, NULL) == ENI_ERR_RUNTIME, "40% accuracy accepted");
    CHECK_CAL(eni_calibration_get_stage(&cal) == ENI_CAL_FAILED, "stage not FAILED");
    eni_calibration_destroy(&cal);

    /* 3/5 = 60%: exactly at the gate -> accepted */
    CHECK(eni_calibration_init(&cal, 1, 256.0f) == ENI_OK, "init failed");
    CHECK_CAL(eni_calibration_start_validation(&cal) == ENI_OK, "start_validation failed");
    for (int t = 0; t < 5; t++) CHECK_CAL(eni_calibration_submit_trial(&cal, t < 3) == ENI_OK, "trial failed");
    CHECK_CAL(eni_calibration_finalize(&cal, NULL) == ENI_OK, "60% accuracy rejected");
    CHECK_CAL(eni_calibration_get_stage(&cal) == ENI_CAL_COMPLETE, "stage not COMPLETE");
    eni_calibration_destroy(&cal);

    /* Validation started but no trials submitted: the gate applies only
     * when there are trials (validation_trials > 0) -> accepted */
    CHECK(eni_calibration_init(&cal, 1, 256.0f) == ENI_OK, "init failed");
    CHECK_CAL(eni_calibration_start_validation(&cal) == ENI_OK, "start_validation failed");
    CHECK_CAL(eni_calibration_finalize(&cal, NULL) == ENI_OK, "finalize without trials rejected");
    CHECK_CAL(eni_calibration_get_stage(&cal) == ENI_CAL_COMPLETE, "stage not COMPLETE");
    eni_calibration_destroy(&cal);

    /* Restarting validation clears the earlier trials */
    CHECK(eni_calibration_init(&cal, 1, 256.0f) == ENI_OK, "init failed");
    CHECK_CAL(eni_calibration_start_validation(&cal) == ENI_OK, "start_validation failed");
    for (int t = 0; t < 4; t++) CHECK_CAL(eni_calibration_submit_trial(&cal, false) == ENI_OK, "trial failed");
    CHECK_CAL(eni_calibration_start_validation(&cal) == ENI_OK, "restart validation failed");
    CHECK_CAL(eni_calibration_submit_trial(&cal, true) == ENI_OK, "trial failed");
    CHECK_CAL(eni_calibration_get_accuracy(&cal) == 1.0f, "restart kept earlier trials");
    CHECK_CAL(eni_calibration_finalize(&cal, NULL) == ENI_OK, "finalize after restart rejected");
    eni_calibration_destroy(&cal);
    PASS();
}

static void test_finalize_writes_profile(void)
{
    TEST(cal_finalize_writes_profile);
    eni_calibration_t cal;
    eni_profile_t profile;
    CHECK(eni_profile_init(&profile, "cal-test") == ENI_OK, "profile init failed");
    CHECK(eni_calibration_init(&cal, 3, 256.0f) == ENI_OK, "init failed");

    /* 4 impedances for 3 channels: the extra one is ignored; one over threshold
     * is reported, not refused. */
    const float imp[4] = {12.0f, 80.0f, 7.0f, 999.0f};
    CHECK_CAL(eni_calibration_start_impedance(&cal) == ENI_OK, "start_impedance failed");
    CHECK_CAL(eni_calibration_submit_impedance(&cal, imp, 4) == ENI_OK, "over-threshold impedance refused");

    CHECK_CAL(run_baseline(&cal, 10) == ENI_OK, "baseline failed");
    CHECK_CAL(eni_calibration_compute_thresholds(&cal, 0.95f) == ENI_OK, "thresholds failed");
    CHECK_CAL(eni_calibration_start_validation(&cal) == ENI_OK, "start_validation failed");
    for (int t = 0; t < 10; t++) CHECK_CAL(eni_calibration_submit_trial(&cal, t < 9) == ENI_OK, "trial failed");
    CHECK_CAL(eni_calibration_finalize(&cal, &profile) == ENI_OK, "finalize failed");

    /* gain = 1/std (1 when std is 0), offset = -mean, impedance carried over */
    CHECK_CAL(profile.num_channels == 3, "profile channel count not 3");
    CHECK_CAL(approx(profile.channel_gains[0], 1.0f) && approx(profile.channel_offsets[0], -2.0f), "ch0 gain/offset wrong");
    CHECK_CAL(profile.channel_gains[1] == 1.0f && approx(profile.channel_offsets[1], -5.0f), "ch1 (std 0) gain/offset wrong");
    CHECK_CAL(profile.channel_gains[2] == 1.0f && profile.channel_offsets[2] == 0.0f, "ch2 (no data) gain/offset wrong");
    CHECK_CAL(profile.impedance_baseline[0] == 12.0f && profile.impedance_baseline[1] == 80.0f &&
              profile.impedance_baseline[2] == 7.0f, "impedances not transferred");
    CHECK_CAL(profile.impedance_baseline[3] == 0.0f, "impedance beyond num_channels written");
    eni_calibration_destroy(&cal);

    /* A failed calibration leaves the profile untouched */
    eni_profile_t untouched;
    CHECK(eni_profile_init(&untouched, "cal-test") == ENI_OK, "profile init failed");
    CHECK(eni_calibration_init(&cal, 1, 256.0f) == ENI_OK, "init failed");
    CHECK_CAL(run_baseline(&cal, 2) == ENI_OK, "baseline failed");
    CHECK_CAL(eni_calibration_start_validation(&cal) == ENI_OK, "start_validation failed");
    CHECK_CAL(eni_calibration_submit_trial(&cal, false) == ENI_OK, "trial failed");
    CHECK_CAL(eni_calibration_finalize(&cal, &untouched) == ENI_ERR_RUNTIME, "0% accuracy accepted");
    CHECK_CAL(untouched.num_channels == 0, "failed calibration wrote the profile");
    eni_calibration_destroy(&cal);
    PASS();
}

int main(void)
{
    printf("=== Calibration Pipeline Tests ===\n");
    test_init_args_and_defaults();
    test_uninitialized_and_destroyed();
    test_stage_gating();
    test_progress_callback();
    test_zero_sample_rate_progress();
    test_baseline_statistics();
    test_threshold_percentiles();
    test_finalize_accuracy_gate();
    test_finalize_writes_profile();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
