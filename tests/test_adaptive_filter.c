// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the adaptive filters (common/dsp/src/adaptive_filter.c):
 * LMS, NLMS and RLS.
 *
 * Each filter must reject an invalid configuration, return the a priori
 * error d - w.x for each sample, line its taps up with the newest input
 * first (w[0] * x[n], w[1] * x[n-1], ...), and identify an unknown FIR
 * system from its input and output. The values in the hand-worked tests
 * follow from the update rule of each filter.
 *
 * Left out on purpose (open fix PRs change them): calling
 * eni_lms_filter_block with error == desired (in place, #346), RLS runs long
 * enough for the asymmetry of P to grow (#382), and RLS on silent or constant
 * input (#384). RLS runs here are at most 300 samples of exciting input.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "eni/adaptive_filter.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int passed = 0;
static int failed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

/* CHECK, not assert: it is evaluated in every build type, Release included. */
#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failed++; \
            return; \
        } \
    } while (0)

#define NEAR(a, b, tol) (fabs((double)(a) - (double)(b)) <= (tol))

/* Fixed-seed LCG: uniform in [-1, 1). */
static uint32_t rng_state;
static void rng_seed(uint32_t s) { rng_state = s; }
static float rng_uniform(void)
{
    rng_state = rng_state * 1664525u + 1013904223u;
    return (float)(rng_state >> 8) / 8388608.0f - 1.0f;
}

/* The unknown system the filters identify. */
static const float H[4] = { 0.5f, -0.3f, 0.2f, 0.1f };

/* Output of H for input x, keeping its own delay line hist[4]. */
static float plant(float hist[4], float x)
{
    hist[3] = hist[2];
    hist[2] = hist[1];
    hist[1] = hist[0];
    hist[0] = x;
    return H[0] * hist[0] + H[1] * hist[1] + H[2] * hist[2] + H[3] * hist[3];
}

/* The filters are large (RLS holds a 64x64 matrix): keep them static. */
static eni_lms_filter_t  lms, lms2;
static eni_nlms_filter_t nlms;
static eni_rls_filter_t  rls;

/* ------------------------------------------------------------------ LMS */

static void test_lms_init_rejects_invalid(void)
{
    CHECK(eni_lms_init(NULL, 4, 0.1f) == -1);
    CHECK(eni_lms_init(&lms, 0, 0.1f) == -2);
    CHECK(eni_lms_init(&lms, ENI_FILTER_MAX_ORDER + 1, 0.1f) == -2);
    CHECK(eni_lms_init(&lms, 4, 0.0f) == -2);
    CHECK(eni_lms_init(&lms, 4, -0.1f) == -2);

    /* Boundaries accepted; init clears whatever was in the struct before */
    memset(&lms, 0x5a, sizeof(lms));
    CHECK(eni_lms_init(&lms, ENI_FILTER_MAX_ORDER, 0.25f) == 0);
    CHECK(lms.order == ENI_FILTER_MAX_ORDER);
    CHECK(lms.step_size == 0.25f);
    CHECK(lms.idx == 0);
    CHECK(lms.initialised);
    for (uint32_t i = 0; i < ENI_FILTER_MAX_ORDER; i++) {
        CHECK(lms.w[i] == 0.0f);
        CHECK(lms.x[i] == 0.0f);
    }
    CHECK(eni_lms_init(&lms, 1, 1e-6f) == 0);
    PASS("lms_init_rejects_invalid");
}

static void test_lms_uninitialised(void)
{
    float in[2] = { 1.0f, 2.0f }, d[2] = { 1.0f, 1.0f }, out[2], err[2];

    CHECK(eni_lms_update(NULL, 1.0f, 1.0f) == 0.0f);
    memset(&lms, 0, sizeof(lms));
    lms.order = 4;
    lms.step_size = 0.5f;
    CHECK(eni_lms_update(&lms, 1.0f, 1.0f) == 0.0f);
    CHECK(lms.w[0] == 0.0f && lms.idx == 0);

    CHECK(eni_lms_filter_block(NULL, in, d, out, err, 2) == -1);
    CHECK(eni_lms_filter_block(&lms, in, d, out, err, 2) == -3);
    CHECK(eni_lms_init(&lms, 4, 0.5f) == 0);
    CHECK(eni_lms_filter_block(&lms, NULL, d, out, err, 2) == -1);
    CHECK(eni_lms_filter_block(&lms, in, NULL, out, err, 2) == -1);
    CHECK(lms.idx == 0);
    PASS("lms_uninitialised");
}

/* order 2, mu 0.5, worked by hand:
 *   n=0  x=[1,0] d=1  y=0          e=1   w=[0.5, 0]
 *   n=1  x=[2,1] d=0  y=1          e=-1  w=[-0.5, -0.5]
 *   n=2  x=[0,2] d=0  y=-1         e=1   w=[-0.5, 0.5] */
static void test_lms_hand_worked(void)
{
    CHECK(eni_lms_init(&lms, 2, 0.5f) == 0);
    CHECK(eni_lms_update(&lms, 1.0f, 1.0f) == 1.0f);
    CHECK(lms.w[0] == 0.5f && lms.w[1] == 0.0f);
    CHECK(eni_lms_update(&lms, 2.0f, 0.0f) == -1.0f);
    CHECK(lms.w[0] == -0.5f && lms.w[1] == -0.5f);
    CHECK(eni_lms_update(&lms, 0.0f, 0.0f) == 1.0f);
    CHECK(lms.w[0] == -0.5f && lms.w[1] == 0.5f);
    CHECK(lms.idx == 3);
    PASS("lms_hand_worked");
}

/* Order 256: an impulse at n=0 reaches the last tap at n=255, and only that
 * tap adapts. The circular index then wraps to 0. */
static void test_lms_max_order_last_tap(void)
{
    CHECK(eni_lms_init(&lms, ENI_FILTER_MAX_ORDER, 0.125f) == 0);
    for (uint32_t n = 0; n < ENI_FILTER_MAX_ORDER; n++) {
        float x = (n == 0) ? 1.0f : 0.0f;
        float d = (n == ENI_FILTER_MAX_ORDER - 1) ? 1.0f : 0.0f;
        float e = eni_lms_update(&lms, x, d);
        CHECK(e == d);
    }
    CHECK(lms.idx == 0);
    for (uint32_t i = 0; i < ENI_FILTER_MAX_ORDER - 1; i++)
        CHECK(lms.w[i] == 0.0f);
    CHECK(lms.w[ENI_FILTER_MAX_ORDER - 1] == 0.125f);
    PASS("lms_max_order_last_tap");
}

/* Identify H with more taps than it has: the first four converge to H, the
 * rest to 0. 3000 samples cross the 256-sample circular index many times. */
static void test_lms_identifies_fir(void)
{
    float hist[4] = { 0 };
    float last_e = 1.0f;
    CHECK(eni_lms_init(&lms, 8, 0.05f) == 0);
    rng_seed(12345u);
    for (int n = 0; n < 3000; n++) {
        float x = rng_uniform();
        last_e = eni_lms_update(&lms, x, plant(hist, x));
    }
    for (int i = 0; i < 4; i++)
        CHECK(NEAR(lms.w[i], H[i], 1e-3));
    for (int i = 4; i < 8; i++)
        CHECK(NEAR(lms.w[i], 0.0f, 1e-3));
    CHECK(fabsf(last_e) < 1e-3f);
    PASS("lms_identifies_fir");
}

/* The block call is the same as calling update per sample; output is d - e,
 * and output and error may each be NULL. */
static void test_lms_block_matches_update(void)
{
    enum { LEN = 64 };
    float in[LEN], d[LEN], out[LEN], err[LEN];
    float hist[4] = { 0 };
    rng_seed(777u);
    for (int n = 0; n < LEN; n++) {
        in[n] = rng_uniform();
        d[n] = plant(hist, in[n]);
    }

    CHECK(eni_lms_init(&lms, 4, 0.1f) == 0);
    CHECK(eni_lms_init(&lms2, 4, 0.1f) == 0);
    CHECK(eni_lms_filter_block(&lms, in, d, out, err, LEN) == 0);
    for (int n = 0; n < LEN; n++) {
        float e = eni_lms_update(&lms2, in[n], d[n]);
        CHECK(err[n] == e);
        CHECK(out[n] == d[n] - e);
    }
    CHECK(memcmp(lms.w, lms2.w, sizeof(lms.w)) == 0);
    CHECK(lms.idx == LEN);

    /* No output buffers: still adapts the same way */
    CHECK(eni_lms_init(&lms, 4, 0.1f) == 0);
    CHECK(eni_lms_filter_block(&lms, in, d, NULL, NULL, LEN) == 0);
    CHECK(memcmp(lms.w, lms2.w, sizeof(lms.w)) == 0);

    /* Zero length: nothing happens */
    CHECK(eni_lms_filter_block(&lms, in, d, out, err, 0) == 0);
    CHECK(lms.idx == LEN);
    PASS("lms_block_matches_update");
}

/* Adaptive noise cancelling: the primary input is a 10 Hz signal plus 50 Hz
 * mains with an unknown gain and phase, the reference is the mains alone.
 * The error output converges to the 10 Hz signal. */
static void test_lms_noise_cancelling(void)
{
    const double fs = 250.0;
    double worst = 0.0;
    CHECK(eni_lms_init(&lms, 4, 0.01f) == 0);
    for (int n = 0; n < 4000; n++) {
        float s = (float)(0.5 * sin(2.0 * M_PI * 10.0 * n / fs));
        float ref = (float)sin(2.0 * M_PI * 50.0 * n / fs);
        float mains = (float)(0.8 * sin(2.0 * M_PI * 50.0 * n / fs + 0.7));
        float e = eni_lms_update(&lms, ref, s + mains);
        if (n >= 3750 && fabs((double)e - (double)s) > worst) worst = fabs((double)e - (double)s);
    }
    CHECK(worst < 0.05);
    PASS("lms_noise_cancelling");
}

/* ----------------------------------------------------------------- NLMS */

static void test_nlms_init(void)
{
    CHECK(eni_nlms_init(NULL, 4, 0.5f, 0.1f) == -1);
    CHECK(eni_nlms_init(&nlms, 0, 0.5f, 0.1f) == -2);
    CHECK(eni_nlms_init(&nlms, ENI_FILTER_MAX_ORDER + 1, 0.5f, 0.1f) == -2);
    CHECK(eni_nlms_init(&nlms, 4, 0.0f, 0.1f) == -2);
    CHECK(eni_nlms_init(&nlms, 4, -1.0f, 0.1f) == -2);

    memset(&nlms, 0x5a, sizeof(nlms));
    CHECK(eni_nlms_init(&nlms, ENI_FILTER_MAX_ORDER, 0.5f, 0.25f) == 0);
    CHECK(nlms.order == ENI_FILTER_MAX_ORDER && nlms.step_size == 0.5f);
    CHECK(nlms.eps == 0.25f && nlms.idx == 0 && nlms.initialised);
    for (uint32_t i = 0; i < ENI_FILTER_MAX_ORDER; i++)
        CHECK(nlms.w[i] == 0.0f && nlms.x[i] == 0.0f);

    /* eps <= 0 falls back to 1e-6 */
    CHECK(eni_nlms_init(&nlms, 4, 0.5f, 0.0f) == 0);
    CHECK(nlms.eps == 1e-6f);
    CHECK(eni_nlms_init(&nlms, 4, 0.5f, -3.0f) == 0);
    CHECK(nlms.eps == 1e-6f);

    CHECK(eni_nlms_update(NULL, 1.0f, 1.0f) == 0.0f);
    memset(&nlms, 0, sizeof(nlms));
    nlms.order = 4;
    nlms.step_size = 0.5f;
    CHECK(eni_nlms_update(&nlms, 1.0f, 1.0f) == 0.0f);
    CHECK(nlms.w[0] == 0.0f && nlms.idx == 0);
    PASS("nlms_init");
}

/* order 1, mu 1: the step is divided by |x|^2 + eps.
 *   eps 4:    x=2 d=4  e=4  w = 1/(4+4) * 4 * 2 = 1
 *   eps 1e-6: x=2 d=4  e=4  w ~ 2, then x=3 d=6 gives e ~ 0 */
static void test_nlms_hand_worked(void)
{
    CHECK(eni_nlms_init(&nlms, 1, 1.0f, 4.0f) == 0);
    CHECK(eni_nlms_update(&nlms, 2.0f, 4.0f) == 4.0f);
    CHECK(NEAR(nlms.w[0], 1.0, 1e-6));

    CHECK(eni_nlms_init(&nlms, 1, 1.0f, 1e-6f) == 0);
    CHECK(eni_nlms_update(&nlms, 2.0f, 4.0f) == 4.0f);
    CHECK(NEAR(nlms.w[0], 2.0, 1e-5));
    CHECK(fabsf(eni_nlms_update(&nlms, 3.0f, 6.0f)) < 1e-4f);

    /* order 2: the norm covers both taps. x=[1,0] then [2,1], d=[1,0]:
     * n=0 e=1, |x|^2=1, w=[1,0]; n=1 y=2, e=-2, |x|^2=5, w=[1-0.8, -0.4] */
    CHECK(eni_nlms_init(&nlms, 2, 1.0f, 1e-6f) == 0);
    CHECK(eni_nlms_update(&nlms, 1.0f, 1.0f) == 1.0f);
    CHECK(NEAR(eni_nlms_update(&nlms, 2.0f, 0.0f), -2.0, 1e-5));
    CHECK(NEAR(nlms.w[0], 0.2, 1e-5) && NEAR(nlms.w[1], -0.4, 1e-5));
    PASS("nlms_hand_worked");
}

/* NLMS identifies H at an input scale where the plain LMS step would be far
 * outside its stable range (input amplitude 1000). */
static void test_nlms_identifies_fir_any_scale(void)
{
    const float scales[3] = { 0.001f, 1.0f, 1000.0f };
    for (int s = 0; s < 3; s++) {
        float hist[4] = { 0 };
        CHECK(eni_nlms_init(&nlms, 6, 0.5f, 1e-9f) == 0);
        rng_seed(4242u);
        for (int n = 0; n < 1000; n++) {
            float x = scales[s] * rng_uniform();
            eni_nlms_update(&nlms, x, plant(hist, x));
        }
        for (int i = 0; i < 4; i++)
            CHECK(NEAR(nlms.w[i], H[i], 1e-3));
        CHECK(NEAR(nlms.w[4], 0.0, 1e-3) && NEAR(nlms.w[5], 0.0, 1e-3));
    }
    PASS("nlms_identifies_fir_any_scale");
}

/* ------------------------------------------------------------------ RLS */

static void test_rls_init(void)
{
    CHECK(eni_rls_init(NULL, 4, 0.99f, 0.01f) == -1);
    CHECK(eni_rls_init(&rls, 0, 0.99f, 0.01f) == -2);
    CHECK(eni_rls_init(&rls, ENI_RLS_MAX_ORDER + 1, 0.99f, 0.01f) == -2);
    CHECK(eni_rls_init(&rls, 4, 0.0f, 0.01f) == -2);
    CHECK(eni_rls_init(&rls, 4, -0.5f, 0.01f) == -2);
    CHECK(eni_rls_init(&rls, 4, 1.0001f, 0.01f) == -2);
    CHECK(eni_rls_init(&rls, 4, 0.99f, 0.0f) == -2);
    CHECK(eni_rls_init(&rls, 4, 0.99f, -1.0f) == -2);

    /* Boundaries accepted; P = I / delta, everything else cleared */
    memset(&rls, 0x5a, sizeof(rls));
    CHECK(eni_rls_init(&rls, ENI_RLS_MAX_ORDER, 1.0f, 0.5f) == 0);
    CHECK(rls.order == ENI_RLS_MAX_ORDER && rls.lambda == 1.0f && rls.delta == 0.5f);
    CHECK(rls.idx == 0 && rls.initialised);
    for (uint32_t i = 0; i < ENI_RLS_MAX_ORDER; i++) {
        CHECK(rls.w[i] == 0.0f && rls.x[i] == 0.0f);
        for (uint32_t j = 0; j < ENI_RLS_MAX_ORDER; j++)
            CHECK(rls.P[i][j] == (i == j ? 2.0f : 0.0f));
    }
    /* P outside the order stays 0 */
    CHECK(eni_rls_init(&rls, 2, 0.9f, 0.25f) == 0);
    CHECK(rls.P[0][0] == 4.0f && rls.P[1][1] == 4.0f && rls.P[2][2] == 0.0f);

    CHECK(eni_rls_update(NULL, 1.0f, 1.0f) == 0.0f);
    memset(&rls, 0, sizeof(rls));
    rls.order = 2;
    rls.lambda = 1.0f;
    CHECK(eni_rls_update(&rls, 1.0f, 1.0f) == 0.0f);
    CHECK(rls.w[0] == 0.0f && rls.idx == 0);
    PASS("rls_init");
}

/* order 1, lambda 1, delta 0.01 (P = 100), x=1 d=2:
 *   k = 100 / (1 + 100), e = 2, w = 200/101, P = 100 - k * 100 = 100/101
 * then lambda 0.5 divides the updated P by lambda. */
static void test_rls_hand_worked(void)
{
    CHECK(eni_rls_init(&rls, 1, 1.0f, 0.01f) == 0);
    CHECK(eni_rls_update(&rls, 1.0f, 2.0f) == 2.0f);
    CHECK(NEAR(rls.w[0], 200.0 / 101.0, 1e-5));
    CHECK(NEAR(rls.P[0][0], 100.0 / 101.0, 1e-5));
    /* Second sample, a priori error from the new weight */
    CHECK(NEAR(eni_rls_update(&rls, 1.0f, 2.0f), 2.0 - 200.0 / 101.0, 1e-5));

    CHECK(eni_rls_init(&rls, 1, 0.5f, 1.0f) == 0);
    /* P=1: k = 1/(0.5+1) = 2/3, w = 2/3 * 3 = 2, P = (1 - 2/3) / 0.5 = 2/3 */
    CHECK(eni_rls_update(&rls, 1.0f, 3.0f) == 3.0f);
    CHECK(NEAR(rls.w[0], 2.0, 1e-5));
    CHECK(NEAR(rls.P[0][0], 2.0 / 3.0, 1e-5));
    PASS("rls_hand_worked");
}

/* RLS identifies H within a few dozen samples, far sooner than LMS. */
static void test_rls_identifies_fir_quickly(void)
{
    float hist[4] = { 0 };
    float hist2[4] = { 0 };
    CHECK(eni_rls_init(&rls, 6, 0.99f, 0.01f) == 0);
    CHECK(eni_lms_init(&lms, 6, 0.05f) == 0);
    rng_seed(99u);
    for (int n = 0; n < 50; n++) {
        float x = rng_uniform();
        eni_rls_update(&rls, x, plant(hist, x));
        eni_lms_update(&lms, x, plant(hist2, x));
    }
    for (int i = 0; i < 4; i++)
        CHECK(NEAR(rls.w[i], H[i], 1e-3));
    CHECK(NEAR(rls.w[4], 0.0, 1e-3) && NEAR(rls.w[5], 0.0, 1e-3));
    CHECK(!NEAR(lms.w[0], H[0], 1e-2));

    /* Still on target after 300 samples */
    for (int n = 50; n < 300; n++) {
        float x = rng_uniform();
        float e = eni_rls_update(&rls, x, plant(hist, x));
        CHECK(fabsf(e) < 1e-3f);
    }
    PASS("rls_identifies_fir_quickly");
}

/* With lambda 0.95 RLS forgets: after the plant's sign flips it tracks the
 * new system within 120 samples (old data then weighs 0.95^120 ~ 0.002).
 * The run is short: P's asymmetry grows by 1/lambda per sample (#382). */
static void test_rls_tracks_change(void)
{
    float hist[4] = { 0 };
    CHECK(eni_rls_init(&rls, 4, 0.95f, 0.01f) == 0);
    rng_seed(2024u);
    for (int n = 0; n < 30; n++) {
        float x = rng_uniform();
        eni_rls_update(&rls, x, plant(hist, x));
    }
    for (int i = 0; i < 4; i++)
        CHECK(NEAR(rls.w[i], H[i], 1e-2));
    for (int n = 0; n < 120; n++) {
        float x = rng_uniform();
        eni_rls_update(&rls, x, -plant(hist, x));
    }
    for (int i = 0; i < 4; i++)
        CHECK(NEAR(rls.w[i], -H[i], 1e-2));
    PASS("rls_tracks_change");
}

int main(void)
{
    printf("=== adaptive filter tests ===\n");
    test_lms_init_rejects_invalid();
    test_lms_uninitialised();
    test_lms_hand_worked();
    test_lms_max_order_last_tap();
    test_lms_identifies_fir();
    test_lms_block_matches_update();
    test_lms_noise_cancelling();
    test_nlms_init();
    test_nlms_hand_worked();
    test_nlms_identifies_fir_any_scale();
    test_rls_init();
    test_rls_hand_worked();
    test_rls_identifies_fir_quickly();
    test_rls_tracks_change();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
