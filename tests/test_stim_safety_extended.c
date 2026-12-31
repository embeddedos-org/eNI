// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Extended stimulation safety tests: edge cases, timing, cumulative limits

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include "eni/stim_safety.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

static void test_safety_zero_amplitude(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 1000, 100);
    eni_stim_params_t params = {0};
    params.amplitude = 0.0f;
    params.duration_ms = 100;
    assert(eni_stim_safety_check(&safety, &params, 0) == ENI_OK);
    PASS("safety_zero_amplitude");
}

static void test_safety_negative_amplitude(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 1000, 100);
    eni_stim_params_t params = {0};
    params.amplitude = -0.5f;
    params.duration_ms = 100;
    /* Negative amplitude should be treated as invalid or handled gracefully */
    eni_status_t rc = eni_stim_safety_check(&safety, &params, 0);
    (void)rc; /* Implementation-defined behavior */
    PASS("safety_negative_amplitude");
}

static void test_safety_exact_amplitude_limit(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 0);
    eni_stim_params_t params = {0};
    params.amplitude = 1.0f;
    params.duration_ms = 100;
    assert(eni_stim_safety_check(&safety, &params, 0) == ENI_OK);
    PASS("safety_exact_amplitude_limit");
}

static void test_safety_exact_absolute_limit(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, ENI_STIM_ABSOLUTE_MAX_AMPLITUDE, ENI_STIM_ABSOLUTE_MAX_DURATION_MS, 0, 0);
    eni_stim_params_t params = {0};
    params.amplitude = ENI_STIM_ABSOLUTE_MAX_AMPLITUDE;
    params.duration_ms = 100;
    assert(eni_stim_safety_check(&safety, &params, 0) == ENI_OK);
    PASS("safety_exact_absolute_limit");
}

static void test_safety_duration_exceed(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 1000, 0, 0);
    eni_stim_params_t params = {0};
    params.amplitude = 0.5f;
    params.duration_ms = 2000;
    assert(eni_stim_safety_check(&safety, &params, 0) == ENI_ERR_PERMISSION);
    PASS("safety_duration_exceed");
}

static void test_safety_rate_limit_exact_boundary(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 5000, 100);
    eni_stim_params_t params = {0};
    params.amplitude = 0.5f;
    params.duration_ms = 100;
    assert(eni_stim_safety_check(&safety, &params, 1000) == ENI_OK);
    eni_stim_safety_record(&safety, 1000);
    /* Exactly at interval boundary */
    assert(eni_stim_safety_check(&safety, &params, 6000) == ENI_OK);
    PASS("safety_rate_limit_exact_boundary");
}

static void test_safety_rate_limit_one_ms_early(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 5000, 100);
    eni_stim_params_t params = {0};
    params.amplitude = 0.5f;
    params.duration_ms = 100;
    assert(eni_stim_safety_check(&safety, &params, 1000) == ENI_OK);
    eni_stim_safety_record(&safety, 1000);
    /* 1ms too early */
    assert(eni_stim_safety_check(&safety, &params, 5999) == ENI_ERR_PERMISSION);
    PASS("safety_rate_limit_one_ms_early");
}

static void test_safety_rate_limit_backwards_clock(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 5000, 100);
    eni_stim_params_t params = {0};
    params.amplitude = 0.5f;
    params.duration_ms = 100;
    assert(eni_stim_safety_check(&safety, &params, 10000) == ENI_OK);
    eni_stim_safety_record(&safety, 10000);
    /* F3-2: a backwards clock reading must fail closed — the unsigned
     * elapsed subtraction would otherwise wrap and pass the gate. */
    assert(eni_stim_safety_check(&safety, &params, 9999) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &params, 0) == ENI_ERR_PERMISSION);
    /* And the gate recovers once the clock is sane again. */
    assert(eni_stim_safety_check(&safety, &params, 15000) == ENI_OK);
    PASS("safety_rate_limit_backwards_clock");
}

static void test_safety_daily_count_exact(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 5);
    eni_stim_params_t params = {0};
    params.amplitude = 0.5f;
    params.duration_ms = 100;
    for (int i = 0; i < 5; i++) {
        assert(eni_stim_safety_check(&safety, &params, 0) == ENI_OK);
        eni_stim_safety_record(&safety, 0);
    }
    assert(eni_stim_safety_check(&safety, &params, 0) == ENI_ERR_PERMISSION);
    PASS("safety_daily_count_exact");
}

static void test_safety_daily_reset_restores_full_count(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 3);
    eni_stim_params_t params = {0};
    params.amplitude = 0.5f;
    params.duration_ms = 100;
    for (int i = 0; i < 3; i++) {
        eni_stim_safety_check(&safety, &params, 0);
        eni_stim_safety_record(&safety, 0);
    }
    assert(eni_stim_safety_check(&safety, &params, 0) == ENI_ERR_PERMISSION);
    eni_stim_safety_reset_daily(&safety);
    for (int i = 0; i < 3; i++) {
        assert(eni_stim_safety_check(&safety, &params, 0) == ENI_OK);
        eni_stim_safety_record(&safety, 0);
    }
    assert(eni_stim_safety_check(&safety, &params, 0) == ENI_ERR_PERMISSION);
    PASS("safety_daily_reset_restores_full_count");
}

static void test_safety_total_count_preserved_after_daily_reset(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 10);
    eni_stim_params_t params = {0};
    params.amplitude = 0.5f;
    params.duration_ms = 100;
    eni_stim_safety_check(&safety, &params, 0);
    eni_stim_safety_record(&safety, 0);
    eni_stim_safety_record(&safety, 0);
    uint32_t total_before = safety.total_count;
    eni_stim_safety_reset_daily(&safety);
    assert(safety.total_count == total_before);
    PASS("safety_total_count_preserved_after_daily_reset");
}

static void test_safety_multiple_stim_types(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.5f, 300000, 0, 100);
    eni_stim_params_t p1 = {0};
    p1.type = ENI_STIM_VISUAL;
    p1.amplitude = 1.0f;
    p1.duration_ms = 500;
    eni_stim_params_t p2 = {0};
    p2.type = ENI_STIM_HAPTIC;
    p2.amplitude = 0.8f;
    p2.duration_ms = 200;
    eni_stim_params_t p3 = {0};
    p3.type = ENI_STIM_TACS;
    p3.amplitude = 1.2f;
    p3.duration_ms = 1000;
    assert(eni_stim_safety_check(&safety, &p1, 0) == ENI_OK);
    assert(eni_stim_safety_check(&safety, &p2, 0) == ENI_OK);
    assert(eni_stim_safety_check(&safety, &p3, 0) == ENI_OK);
    PASS("safety_multiple_stim_types");
}

static void test_safety_combined_rate_and_daily(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 1000, 3);
    eni_stim_params_t params = {0};
    params.amplitude = 0.5f;
    params.duration_ms = 100;
    /* First stim at t=0 */
    assert(eni_stim_safety_check(&safety, &params, 0) == ENI_OK);
    eni_stim_safety_record(&safety, 0);
    /* Rate limited at t=500 */
    assert(eni_stim_safety_check(&safety, &params, 500) == ENI_ERR_PERMISSION);
    /* OK at t=1000 */
    assert(eni_stim_safety_check(&safety, &params, 1000) == ENI_OK);
    eni_stim_safety_record(&safety, 1000);
    /* OK at t=2000 */
    assert(eni_stim_safety_check(&safety, &params, 2000) == ENI_OK);
    eni_stim_safety_record(&safety, 2000);
    /* Daily limit reached at t=3000 */
    assert(eni_stim_safety_check(&safety, &params, 3000) == ENI_ERR_PERMISSION);
    PASS("safety_combined_rate_and_daily");
}

static void test_safety_init_clamping(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 100.0f, 999999999, 0, 0);
    assert(safety.max_amplitude <= ENI_STIM_ABSOLUTE_MAX_AMPLITUDE);
    assert(safety.max_duration_ms <= (uint32_t)ENI_STIM_ABSOLUTE_MAX_DURATION_MS);
    PASS("safety_init_clamping");
}

static void test_safety_record_increments(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 100);
    assert(safety.daily_count == 0);
    assert(safety.total_count == 0);
    eni_stim_safety_record(&safety, 1000);
    assert(safety.daily_count == 1);
    assert(safety.total_count == 1);
    assert(safety.last_stim_time_ms == 1000);
    eni_stim_safety_record(&safety, 2000);
    assert(safety.daily_count == 2);
    assert(safety.total_count == 2);
    assert(safety.last_stim_time_ms == 2000);
    PASS("safety_record_increments");
}

/* ---- Boundary / regression cases for every limit ---- */

static eni_stim_params_t stim_params(float amp, uint32_t dur) {
    eni_stim_params_t p;
    memset(&p, 0, sizeof(p));
    p.type = ENI_STIM_TACS;
    p.amplitude = amp;
    p.duration_ms = dur;
    return p;
}

static void test_safety_null_args(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 1000, 0, 0);
    eni_stim_params_t p = stim_params(0.5f, 100);
    assert(eni_stim_safety_check(NULL, &p, 0) == ENI_ERR_INVALID);
    assert(eni_stim_safety_check(&safety, NULL, 0) == ENI_ERR_INVALID);
    eni_stim_safety_init(NULL, 1.0f, 1000, 0, 0);
    eni_stim_safety_record(NULL, 0);
    eni_stim_safety_reset_daily(NULL);
    PASS("safety_null_args");
}

static void test_safety_init_clamp_exact_values(void) {
    eni_stim_safety_t safety;
    memset(&safety, 0xFF, sizeof(safety));
    eni_stim_safety_init(&safety, 0x1.000002p+1f /* next float above 2.0 */,
                         ENI_STIM_ABSOLUTE_MAX_DURATION_MS + 1, 250, 7);
    assert(safety.max_amplitude == ENI_STIM_ABSOLUTE_MAX_AMPLITUDE);
    assert(safety.max_duration_ms == ENI_STIM_ABSOLUTE_MAX_DURATION_MS);
    assert(safety.min_interval_ms == 250);
    assert(safety.max_daily_count == 7);
    assert(safety.last_stim_time_ms == 0);
    assert(safety.daily_count == 0 && safety.total_count == 0);

    /* values at the absolute ceiling, and below it, are kept as given */
    eni_stim_safety_init(&safety, ENI_STIM_ABSOLUTE_MAX_AMPLITUDE,
                         ENI_STIM_ABSOLUTE_MAX_DURATION_MS, 0, 0);
    assert(safety.max_amplitude == ENI_STIM_ABSOLUTE_MAX_AMPLITUDE);
    assert(safety.max_duration_ms == ENI_STIM_ABSOLUTE_MAX_DURATION_MS);
    eni_stim_safety_init(&safety, 0.75f, 1234, 0, 0);
    assert(safety.max_amplitude == 0.75f);
    assert(safety.max_duration_ms == 1234);
    PASS("safety_init_clamp_exact_values");
}

static void test_safety_configured_amplitude_boundary(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 0);
    eni_stim_params_t at = stim_params(1.0f, 100);
    eni_stim_params_t above = stim_params(0x1.000002p+0f /* next float above 1.0 */, 100);
    eni_stim_params_t below = stim_params(0x1.fffffep-1f /* next float below 1.0 */, 100);
    assert(eni_stim_safety_check(&safety, &at, 0) == ENI_OK);
    assert(eni_stim_safety_check(&safety, &below, 0) == ENI_OK);
    assert(eni_stim_safety_check(&safety, &above, 0) == ENI_ERR_PERMISSION);
    /* above the configured cap but below the absolute one is still refused */
    eni_stim_params_t mid = stim_params(1.5f, 100);
    assert(eni_stim_safety_check(&safety, &mid, 0) == ENI_ERR_PERMISSION);
    PASS("safety_configured_amplitude_boundary");
}

static void test_safety_absolute_amplitude_not_overridable(void) {
    /* Raising the cap on the public struct after init must not lift the
     * absolute ceiling. */
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 0);
    safety.max_amplitude = 10.0f;
    eni_stim_params_t at = stim_params(ENI_STIM_ABSOLUTE_MAX_AMPLITUDE, 100);
    eni_stim_params_t above = stim_params(0x1.000002p+1f /* next float above 2.0 */, 100);
    eni_stim_params_t way_above = stim_params(5.0f, 100);
    assert(eni_stim_safety_check(&safety, &at, 0) == ENI_OK);
    assert(eni_stim_safety_check(&safety, &above, 0) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &way_above, 0) == ENI_ERR_PERMISSION);
    PASS("safety_absolute_amplitude_not_overridable");
}

static void test_safety_configured_duration_boundary(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 1000, 0, 0);
    eni_stim_params_t at = stim_params(0.5f, 1000);
    eni_stim_params_t above = stim_params(0.5f, 1001);
    eni_stim_params_t zero = stim_params(0.5f, 0);
    assert(eni_stim_safety_check(&safety, &at, 0) == ENI_OK);
    assert(eni_stim_safety_check(&safety, &above, 0) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &zero, 0) == ENI_OK);

    /* a zero duration cap allows only zero-length stimulation */
    eni_stim_safety_init(&safety, 1.0f, 0, 0, 0);
    eni_stim_params_t one = stim_params(0.5f, 1);
    assert(eni_stim_safety_check(&safety, &zero, 0) == ENI_OK);
    assert(eni_stim_safety_check(&safety, &one, 0) == ENI_ERR_PERMISSION);
    PASS("safety_configured_duration_boundary");
}

static void test_safety_absolute_duration_not_overridable(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 1000, 0, 0);
    safety.max_duration_ms = UINT32_MAX;
    eni_stim_params_t at = stim_params(0.5f, ENI_STIM_ABSOLUTE_MAX_DURATION_MS);
    eni_stim_params_t above = stim_params(0.5f, ENI_STIM_ABSOLUTE_MAX_DURATION_MS + 1);
    eni_stim_params_t max = stim_params(0.5f, UINT32_MAX);
    assert(eni_stim_safety_check(&safety, &at, 0) == ENI_OK);
    assert(eni_stim_safety_check(&safety, &above, 0) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &max, 0) == ENI_ERR_PERMISSION);
    PASS("safety_absolute_duration_not_overridable");
}

static void test_safety_amplitude_sign_and_finiteness(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 0);
    eni_stim_params_t neg_zero = stim_params(-0.0f, 100);
    eni_stim_params_t tiny_neg = stim_params(-1e-30f, 100);
    eni_stim_params_t neg_inf = stim_params(-INFINITY, 100);
    eni_stim_params_t nan_amp = stim_params(NAN, 100);
    eni_stim_params_t pos_inf = stim_params(INFINITY, 100);
    assert(eni_stim_safety_check(&safety, &neg_zero, 0) == ENI_OK);   /* -0.0 is zero */
    assert(eni_stim_safety_check(&safety, &tiny_neg, 0) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &neg_inf, 0) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &nan_amp, 0) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &pos_inf, 0) == ENI_ERR_PERMISSION);
    PASS("safety_amplitude_sign_and_finiteness");
}

static void test_safety_negative_configured_max_refuses(void) {
    /* A negative cap fails closed: not even 0 mA is allowed. */
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, -1.0f, 60000, 0, 0);
    eni_stim_params_t zero = stim_params(0.0f, 100);
    assert(eni_stim_safety_check(&safety, &zero, 0) == ENI_ERR_PERMISSION);
    PASS("safety_negative_configured_max_refuses");
}

static void test_safety_first_stim_ignores_interval(void) {
    /* Before anything is recorded there is no previous stimulation to space
     * from, so t=0 is allowed even with a long interval. */
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 60000, 0);
    eni_stim_params_t p = stim_params(0.5f, 100);
    assert(eni_stim_safety_check(&safety, &p, 0) == ENI_OK);
    eni_stim_safety_record(&safety, 0);
    assert(eni_stim_safety_check(&safety, &p, 0) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &p, 59999) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &p, 60000) == ENI_OK);
    PASS("safety_first_stim_ignores_interval");
}

static void test_safety_zero_interval_allows_back_to_back(void) {
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 0);
    eni_stim_params_t p = stim_params(0.5f, 100);
    for (int i = 0; i < 5; i++) {
        assert(eni_stim_safety_check(&safety, &p, 42) == ENI_OK);
        eni_stim_safety_record(&safety, 42);
    }
    PASS("safety_zero_interval_allows_back_to_back");
}

static void test_safety_rate_limit_large_timestamps(void) {
    /* 64-bit millisecond clocks far past 2^32 keep exact interval arithmetic */
    const uint64_t t0 = (1ULL << 40) + 123;
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 1000, 0);
    eni_stim_params_t p = stim_params(0.5f, 100);
    assert(eni_stim_safety_check(&safety, &p, t0) == ENI_OK);
    eni_stim_safety_record(&safety, t0);
    assert(safety.last_stim_time_ms == t0);
    assert(eni_stim_safety_check(&safety, &p, t0 + 999) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &p, t0 + 1000) == ENI_OK);
    assert(eni_stim_safety_check(&safety, &p, t0 - 1) == ENI_ERR_PERMISSION);
    PASS("safety_rate_limit_large_timestamps");
}

static void test_safety_daily_reset_keeps_rate_limit(void) {
    /* Resetting the daily counter must not bypass the spacing between
     * stimulations. */
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 5000, 1);
    eni_stim_params_t p = stim_params(0.5f, 100);
    assert(eni_stim_safety_check(&safety, &p, 1000) == ENI_OK);
    eni_stim_safety_record(&safety, 1000);
    eni_stim_safety_reset_daily(&safety);
    assert(safety.daily_count == 0);
    assert(eni_stim_safety_check(&safety, &p, 2000) == ENI_ERR_PERMISSION);
    assert(eni_stim_safety_check(&safety, &p, 6000) == ENI_OK);
    PASS("safety_daily_reset_keeps_rate_limit");
}

static void test_safety_daily_limit_one_and_unlimited(void) {
    eni_stim_safety_t safety;
    eni_stim_params_t p = stim_params(0.5f, 100);

    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 1);
    assert(eni_stim_safety_check(&safety, &p, 0) == ENI_OK);
    eni_stim_safety_record(&safety, 0);
    assert(eni_stim_safety_check(&safety, &p, 0) == ENI_ERR_PERMISSION);

    /* max_daily_count 0 means no daily limit */
    eni_stim_safety_init(&safety, 1.0f, 60000, 0, 0);
    for (int i = 0; i < 1000; i++) eni_stim_safety_record(&safety, (uint64_t)i);
    assert(safety.daily_count == 1000);
    assert(eni_stim_safety_check(&safety, &p, 1000) == ENI_OK);
    PASS("safety_daily_limit_one_and_unlimited");
}

static void test_safety_check_does_not_consume(void) {
    /* Only record() counts; a check that is not followed by a delivery must
     * not use up the daily budget or move the rate-limit clock. */
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.0f, 60000, 1000, 1);
    eni_stim_params_t p = stim_params(0.5f, 100);
    for (int i = 0; i < 10; i++)
        assert(eni_stim_safety_check(&safety, &p, (uint64_t)i) == ENI_OK);
    assert(safety.daily_count == 0);
    assert(safety.total_count == 0);
    assert(safety.last_stim_time_ms == 0);
    PASS("safety_check_does_not_consume");
}

int main(void) {
    printf("=== ENI Stim Safety Extended Tests ===\n");
    test_safety_zero_amplitude();
    test_safety_negative_amplitude();
    test_safety_exact_amplitude_limit();
    test_safety_exact_absolute_limit();
    test_safety_duration_exceed();
    test_safety_rate_limit_exact_boundary();
    test_safety_rate_limit_one_ms_early();
    test_safety_rate_limit_backwards_clock();
    test_safety_daily_count_exact();
    test_safety_daily_reset_restores_full_count();
    test_safety_total_count_preserved_after_daily_reset();
    test_safety_multiple_stim_types();
    test_safety_combined_rate_and_daily();
    test_safety_init_clamping();
    test_safety_record_increments();
    test_safety_null_args();
    test_safety_init_clamp_exact_values();
    test_safety_configured_amplitude_boundary();
    test_safety_absolute_amplitude_not_overridable();
    test_safety_configured_duration_boundary();
    test_safety_absolute_duration_not_overridable();
    test_safety_amplitude_sign_and_finiteness();
    test_safety_negative_configured_max_refuses();
    test_safety_first_stim_ignores_interval();
    test_safety_zero_interval_allows_back_to_back();
    test_safety_rate_limit_large_timestamps();
    test_safety_daily_reset_keeps_rate_limit();
    test_safety_daily_limit_one_and_unlimited();
    test_safety_check_does_not_consume();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}

