// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include "eni/dsp.h"

static int passed = 0;
static int failed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

/* The tests below the original ones use CHECK, not assert: it is evaluated in
 * every build type (assert vanishes under NDEBUG) and records a failure that
 * main turns into a non-zero exit. */
#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failed++; \
            return; \
        } \
    } while (0)

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static void test_fft_init(void) {
    eni_dsp_fft_ctx_t ctx;
    assert(eni_dsp_fft_init(&ctx, 256) == ENI_OK);
    assert(ctx.size == 256);
    assert(ctx.initialized == 1);
    assert(eni_dsp_fft_init(&ctx, 100) == ENI_ERR_INVALID); /* not power of 2 */
    PASS("fft_init");
}

static void test_fft_known_sine(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float re[256], im[256];
    memset(im, 0, sizeof(im));
    /* 10 Hz sine at 256 Hz sample rate → bin 10 */
    for (int i = 0; i < 256; i++)
        re[i] = sinf(2.0f * 3.14159f * 10.0f * (float)i / 256.0f);
    assert(eni_dsp_fft(&ctx, re, im, 256) == ENI_OK);
    /* Bin 10 should have the highest magnitude */
    float mag10 = sqrtf(re[10]*re[10] + im[10]*im[10]);
    for (int i = 0; i < 128; i++) {
        if (i == 10) continue;
        float mag = sqrtf(re[i]*re[i] + im[i]*im[i]);
        assert(mag10 > mag);
    }
    PASS("fft_known_sine");
}

static void test_psd(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float signal[256];
    for (int i = 0; i < 256; i++)
        signal[i] = sinf(2.0f * 3.14159f * 10.0f * (float)i / 256.0f);
    eni_dsp_psd_result_t psd;
    assert(eni_dsp_psd(&ctx, signal, 256, 256.0f, &psd) == ENI_OK);
    assert(psd.bin_count == 128);
    assert(psd.freq_resolution > 0.0f);
    PASS("psd");
}

static void test_band_power(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float signal[256];
    /* Generate alpha (10 Hz) dominant signal */
    for (int i = 0; i < 256; i++)
        signal[i] = 40.0f * sinf(2.0f * 3.14159f * 10.0f * (float)i / 256.0f);
    eni_dsp_psd_result_t psd;
    eni_dsp_psd(&ctx, signal, 256, 256.0f, &psd);
    float alpha = eni_dsp_alpha_power(&psd);
    float delta = eni_dsp_delta_power(&psd);
    assert(alpha > delta);
    PASS("band_power");
}

static void test_band_edges_counted_once(void) {
    /* Flat PSD at 1 Hz resolution: one unit of power in every bin 0..127 Hz. */
    eni_dsp_psd_result_t psd;
    memset(&psd, 0, sizeof(psd));
    psd.bin_count = 128;
    psd.freq_resolution = 1.0f;
    for (int i = 0; i < psd.bin_count; i++) psd.bins[i] = 1.0f;

    /* Bands are half-open [low, high): a bin on a shared edge belongs to the upper band only. */
    assert(eni_dsp_delta_power(&psd) == 3.0f);  /* 1, 2, 3 Hz */
    assert(eni_dsp_theta_power(&psd) == 4.0f);  /* 4..7 Hz */
    assert(eni_dsp_alpha_power(&psd) == 5.0f);  /* 8..12 Hz */
    assert(eni_dsp_beta_power(&psd) == 17.0f);  /* 13..29 Hz */
    assert(eni_dsp_gamma_power(&psd) == 70.0f); /* 30..99 Hz */

    /* The five bands tile 0.5-100 Hz, so together they hold bins 1..99 exactly once. */
    float sum = eni_dsp_delta_power(&psd) + eni_dsp_theta_power(&psd) +
                eni_dsp_alpha_power(&psd) + eni_dsp_beta_power(&psd) +
                eni_dsp_gamma_power(&psd);
    assert(sum == 99.0f);

    /* A single tone exactly on the 8 Hz theta/alpha edge is alpha, not theta as well. */
    memset(psd.bins, 0, sizeof(psd.bins));
    psd.bins[8] = 2.0f;
    assert(eni_dsp_alpha_power(&psd) == 2.0f);
    assert(eni_dsp_theta_power(&psd) == 0.0f);
    PASS("band_edges_counted_once");
}

static void test_artifact_detection(void) {
    float signal[64];
    memset(signal, 0, sizeof(signal));
    signal[10] = 500.0f; /* large spike */
    eni_dsp_artifact_t art = eni_dsp_artifact_detect(signal, 64, 50.0f);
    assert(art.eye_blink == true);
    assert(art.severity > 0.0f);
    PASS("artifact_detection");
}

static void test_epoch_buffer(void) {
    eni_dsp_epoch_t epoch;
    eni_dsp_epoch_init(&epoch, 4, 256.0f);
    assert(!eni_dsp_epoch_ready(&epoch));
    eni_dsp_epoch_push(&epoch, 1.0f);
    eni_dsp_epoch_push(&epoch, 2.0f);
    eni_dsp_epoch_push(&epoch, 3.0f);
    assert(!eni_dsp_epoch_ready(&epoch));
    eni_dsp_epoch_push(&epoch, 4.0f);
    assert(eni_dsp_epoch_ready(&epoch));
    eni_dsp_epoch_reset(&epoch);
    assert(!eni_dsp_epoch_ready(&epoch));
    PASS("epoch_buffer");
}

static void test_feature_extraction(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float signal[256];
    for (int i = 0; i < 256; i++)
        signal[i] = 40.0f * sinf(2.0f * 3.14159f * 10.0f * (float)i / 256.0f) +
                    20.0f * sinf(2.0f * 3.14159f * 20.0f * (float)i / 256.0f);
    eni_dsp_features_t feat;
    assert(eni_dsp_extract_features(&ctx, signal, 256, 256.0f, &feat) == ENI_OK);
    assert(feat.total_power > 0.0f);
    assert(feat.hjorth_activity > 0.0f);
    assert(feat.spectral_entropy > 0.0f);
    PASS("feature_extraction");
}

/* ---- FFT: arguments, twiddles, exact values, comparison with a DFT ---- */

static void test_fft_init_args_and_twiddles(void) {
    eni_dsp_fft_ctx_t ctx;
    CHECK(eni_dsp_fft_init(NULL, 8) == ENI_ERR_INVALID);
    CHECK(eni_dsp_fft_init(&ctx, ENI_DSP_MAX_FFT_SIZE) == ENI_OK);
    CHECK(eni_dsp_fft_init(&ctx, ENI_DSP_MAX_FFT_SIZE * 2) == ENI_ERR_INVALID);
    /* A refused size leaves the context as it was */
    CHECK(ctx.size == ENI_DSP_MAX_FFT_SIZE && ctx.initialized == 1);

    /* twiddle[k] = exp(-2 pi j k / N) */
    CHECK(eni_dsp_fft_init(&ctx, 8) == ENI_OK);
    CHECK(ctx.twiddle_re[0] == 1.0f && ctx.twiddle_im[0] == 0.0f);
    CHECK(fabsf(ctx.twiddle_re[1] - 0.70710678f) < 1e-6f);
    CHECK(fabsf(ctx.twiddle_im[1] + 0.70710678f) < 1e-6f);
    CHECK(fabsf(ctx.twiddle_re[2]) < 1e-6f && fabsf(ctx.twiddle_im[2] + 1.0f) < 1e-6f);
    CHECK(fabsf(ctx.twiddle_re[3] + 0.70710678f) < 1e-6f);
    CHECK(fabsf(ctx.twiddle_im[3] + 0.70710678f) < 1e-6f);

    /* Size 1 is a power of two: the transform leaves the sample alone */
    float re1 = 3.5f, im1 = -1.0f;
    CHECK(eni_dsp_fft_init(&ctx, 1) == ENI_OK);
    CHECK(eni_dsp_fft(&ctx, &re1, &im1, 1) == ENI_OK);
    CHECK(re1 == 3.5f && im1 == -1.0f);
    PASS("fft_init_args_and_twiddles");
}

static void test_fft_args(void) {
    eni_dsp_fft_ctx_t ctx;
    float re[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, im[8] = { 0 };
    CHECK(eni_dsp_fft_init(&ctx, 8) == ENI_OK);
    CHECK(eni_dsp_fft(NULL, re, im, 8) == ENI_ERR_INVALID);
    CHECK(eni_dsp_fft(&ctx, NULL, im, 8) == ENI_ERR_INVALID);
    CHECK(eni_dsp_fft(&ctx, re, NULL, 8) == ENI_ERR_INVALID);
    CHECK(eni_dsp_fft(&ctx, re, im, 4) == ENI_ERR_INVALID);   /* n != size */
    CHECK(eni_dsp_fft(&ctx, re, im, 16) == ENI_ERR_INVALID);
    ctx.initialized = 0;
    CHECK(eni_dsp_fft(&ctx, re, im, 8) == ENI_ERR_INVALID);
    for (int i = 0; i < 8; i++)
        CHECK(re[i] == (float)(i + 1) && im[i] == 0.0f);
    PASS("fft_args");
}

/* Small transforms worked by hand. */
static void test_fft_exact_small(void) {
    eni_dsp_fft_ctx_t ctx;

    /* N=2: [a, b] -> [a + b, a - b] */
    float r2[2] = { 3.0f, 5.0f }, i2[2] = { 1.0f, -2.0f };
    CHECK(eni_dsp_fft_init(&ctx, 2) == ENI_OK);
    CHECK(eni_dsp_fft(&ctx, r2, i2, 2) == ENI_OK);
    CHECK(r2[0] == 8.0f && i2[0] == -1.0f && r2[1] == -2.0f && i2[1] == 3.0f);

    /* N=4: [1, 2, 3, 4] -> [10, -2 + 2j, -2, -2 - 2j] */
    float r4[4] = { 1, 2, 3, 4 }, i4[4] = { 0 };
    CHECK(eni_dsp_fft_init(&ctx, 4) == ENI_OK);
    CHECK(eni_dsp_fft(&ctx, r4, i4, 4) == ENI_OK);
    CHECK(fabsf(r4[0] - 10.0f) < 1e-6f && fabsf(i4[0]) < 1e-6f);
    CHECK(fabsf(r4[1] + 2.0f) < 1e-6f && fabsf(i4[1] - 2.0f) < 1e-6f);
    CHECK(fabsf(r4[2] + 2.0f) < 1e-6f && fabsf(i4[2]) < 1e-6f);
    CHECK(fabsf(r4[3] + 2.0f) < 1e-6f && fabsf(i4[3] + 2.0f) < 1e-6f);

    /* N=8 impulse at 0: flat spectrum of ones */
    float r8[8] = { 1, 0, 0, 0, 0, 0, 0, 0 }, i8[8] = { 0 };
    CHECK(eni_dsp_fft_init(&ctx, 8) == ENI_OK);
    CHECK(eni_dsp_fft(&ctx, r8, i8, 8) == ENI_OK);
    for (int k = 0; k < 8; k++)
        CHECK(fabsf(r8[k] - 1.0f) < 1e-6f && fabsf(i8[k]) < 1e-6f);

    /* N=8 impulse at 1: X[k] = exp(-2 pi j k / 8) */
    float s8[8] = { 0, 1, 0, 0, 0, 0, 0, 0 }, j8[8] = { 0 };
    CHECK(eni_dsp_fft(&ctx, s8, j8, 8) == ENI_OK);
    for (int k = 0; k < 8; k++) {
        CHECK(fabs((double)s8[k] - cos(2.0 * M_PI * k / 8.0)) < 1e-6);
        CHECK(fabs((double)j8[k] + sin(2.0 * M_PI * k / 8.0)) < 1e-6);
    }
    PASS("fft_exact_small");
}

/* Every size from 2 to the maximum against a direct DFT in double, with a
 * complex, asymmetric input so that both outputs of every butterfly and the
 * bit-reversal order are checked. */
static void test_fft_matches_dft(void) {
    static float re[ENI_DSP_MAX_FFT_SIZE], im[ENI_DSP_MAX_FFT_SIZE];
    static double xr[ENI_DSP_MAX_FFT_SIZE], xi[ENI_DSP_MAX_FFT_SIZE];
    eni_dsp_fft_ctx_t ctx;
    for (int n = 2; n <= ENI_DSP_MAX_FFT_SIZE; n <<= 1) {
        for (int i = 0; i < n; i++) {
            re[i] = (float)(0.3 * i - 0.01 * i * i / n + sin(1.7 * i));
            im[i] = (float)(cos(0.9 * i) - 0.5);
            xr[i] = re[i];
            xi[i] = im[i];
        }
        CHECK(eni_dsp_fft_init(&ctx, n) == ENI_OK);
        CHECK(eni_dsp_fft(&ctx, re, im, n) == ENI_OK);
        double tol = 1e-5 * n * 4.0;
        for (int k = 0; k < n; k++) {
            double sr = 0.0, si = 0.0;
            for (int t = 0; t < n; t++) {
                double a = -2.0 * M_PI * (double)k * (double)t / (double)n;
                sr += xr[t] * cos(a) - xi[t] * sin(a);
                si += xr[t] * sin(a) + xi[t] * cos(a);
            }
            if (fabs((double)re[k] - sr) > tol || fabs((double)im[k] - si) > tol)
                printf("  n=%d k=%d: got %g%+gj, want %g%+gj\n", n, k,
                       (double)re[k], (double)im[k], sr, si);
            CHECK(fabs((double)re[k] - sr) <= tol && fabs((double)im[k] - si) <= tol);
        }
    }
    PASS("fft_matches_dft");
}

/* ---- PSD: arguments, window, scaling, bin count ---- */

static void test_psd_args(void) {
    eni_dsp_fft_ctx_t ctx;
    static float sig[2 * ENI_DSP_MAX_FFT_SIZE];
    eni_dsp_psd_result_t psd;
    memset(sig, 0, sizeof(sig));
    CHECK(eni_dsp_fft_init(&ctx, 64) == ENI_OK);
    CHECK(eni_dsp_psd(NULL, sig, 64, 256.0f, &psd) == ENI_ERR_INVALID);
    CHECK(eni_dsp_psd(&ctx, NULL, 64, 256.0f, &psd) == ENI_ERR_INVALID);
    CHECK(eni_dsp_psd(&ctx, sig, 64, 256.0f, NULL) == ENI_ERR_INVALID);
    CHECK(eni_dsp_psd(&ctx, sig, 2 * ENI_DSP_MAX_FFT_SIZE, 256.0f, &psd) == ENI_ERR_INVALID);
    /* A length the context was not set up for is refused by the FFT */
    psd.bin_count = -7;
    CHECK(eni_dsp_psd(&ctx, sig, 32, 256.0f, &psd) == ENI_ERR_INVALID);
    CHECK(psd.bin_count == -7);
    PASS("psd_args");
}

/* Reference PSD in double: symmetric Hann window w[i] = 0.5 (1 - cos(2 pi i /
 * (n - 1))), direct DFT, |X[k]|^2 / n^2 for k < n/2. */
static void reference_psd(const float *x, int n, double *out) {
    for (int k = 0; k < n / 2; k++) {
        double sr = 0.0, si = 0.0;
        for (int t = 0; t < n; t++) {
            double w = 0.5 * (1.0 - cos(2.0 * M_PI * t / (double)(n - 1)));
            double a = -2.0 * M_PI * (double)k * (double)t / (double)n;
            sr += (double)x[t] * w * cos(a);
            si += (double)x[t] * w * sin(a);
        }
        out[k] = (sr * sr + si * si) / ((double)n * (double)n);
    }
}

static void test_psd_matches_reference(void) {
    static const int sizes[3] = { 16, 128, ENI_DSP_MAX_FFT_SIZE };
    static float sig[ENI_DSP_MAX_FFT_SIZE];
    static double ref[ENI_DSP_MAX_FFT_SIZE / 2];
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_psd_result_t psd;
    const float fs = 250.0f;
    for (int s = 0; s < 3; s++) {
        int n = sizes[s];
        for (int i = 0; i < n; i++)
            sig[i] = (float)(3.0 * sin(2.0 * M_PI * 10.0 * i / (double)fs)
                           + 1.5 * cos(2.0 * M_PI * 37.0 * i / (double)fs) + 0.25 + 0.002 * i);
        CHECK(eni_dsp_fft_init(&ctx, n) == ENI_OK);
        CHECK(eni_dsp_psd(&ctx, sig, n, fs, &psd) == ENI_OK);
        CHECK(psd.bin_count == n / 2);
        CHECK(psd.freq_resolution == fs / (float)n);
        reference_psd(sig, n, ref);
        double peak = 0.0;
        for (int k = 0; k < n / 2; k++) if (ref[k] > peak) peak = ref[k];
        for (int k = 0; k < n / 2; k++) {
            double tol = 1e-4 * ref[k] + 1e-6 * peak;
            if (fabs((double)psd.bins[k] - ref[k]) > tol)
                printf("  n=%d bin %d: got %g, want %g\n", n, k, (double)psd.bins[k], ref[k]);
            CHECK(fabs((double)psd.bins[k] - ref[k]) <= tol);
        }
    }
    PASS("psd_matches_reference");
}

/* The window by itself: a constant 1 gives bin 0 = (sum w / n)^2 and the
 * symmetric Hann sums to (n - 1) / 2; an impulse on the first or last
 * sample lands on a zero of the window and leaves no power at all. */
static void test_psd_hann_window(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_psd_result_t psd;
    float sig[64];
    CHECK(eni_dsp_fft_init(&ctx, 64) == ENI_OK);

    for (int i = 0; i < 64; i++) sig[i] = 1.0f;
    CHECK(eni_dsp_psd(&ctx, sig, 64, 64.0f, &psd) == ENI_OK);
    double want0 = (63.0 / 128.0) * (63.0 / 128.0);
    CHECK(fabs((double)psd.bins[0] - want0) < 1e-6);
    /* Hann's main lobe is 2 bins wide each side: little power beyond it */
    for (int k = 3; k < 32; k++) CHECK(psd.bins[k] < 1e-4f * psd.bins[0]);

    memset(sig, 0, sizeof(sig));
    sig[0] = 100.0f;
    CHECK(eni_dsp_psd(&ctx, sig, 64, 64.0f, &psd) == ENI_OK);
    for (int k = 0; k < 32; k++) CHECK(psd.bins[k] == 0.0f);
    sig[0] = 0.0f;
    sig[63] = 100.0f;
    CHECK(eni_dsp_psd(&ctx, sig, 64, 64.0f, &psd) == ENI_OK);
    for (int k = 0; k < 32; k++) CHECK(fabsf(psd.bins[k]) < 1e-6f);

    /* An impulse in the middle (w ~ 1) spreads evenly: every bin about
     * (100 * w[32] / 64)^2 */
    sig[63] = 0.0f;
    sig[32] = 100.0f;
    CHECK(eni_dsp_psd(&ctx, sig, 64, 64.0f, &psd) == ENI_OK);
    double w32 = 0.5 * (1.0 - cos(2.0 * M_PI * 32.0 / 63.0));
    double flat = (100.0 * w32 / 64.0) * (100.0 * w32 / 64.0);
    for (int k = 0; k < 32; k++) CHECK(fabs((double)psd.bins[k] - flat) < 1e-4 * flat);
    PASS("psd_hann_window");
}

/* Doubling the amplitude quadruples every bin; the resolution follows the
 * sample rate, not the signal. */
static void test_psd_scaling(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_psd_result_t a, b;
    float s1[128], s2[128];
    for (int i = 0; i < 128; i++) {
        s1[i] = (float)sin(2.0 * M_PI * 12.0 * i / 128.0);
        s2[i] = 2.0f * s1[i];
    }
    CHECK(eni_dsp_fft_init(&ctx, 128) == ENI_OK);
    CHECK(eni_dsp_psd(&ctx, s1, 128, 128.0f, &a) == ENI_OK);
    CHECK(eni_dsp_psd(&ctx, s2, 128, 512.0f, &b) == ENI_OK);
    CHECK(a.freq_resolution == 1.0f && b.freq_resolution == 4.0f);
    for (int k = 0; k < 64; k++)
        CHECK(fabsf(b.bins[k] - 4.0f * a.bins[k]) <= 1e-5f * (a.bins[k] + 1e-6f) * 4.0f);
    /* A sine of amplitude 1 on bin 12: the window's main lobe holds it */
    CHECK(a.bins[12] > a.bins[11] && a.bins[12] > a.bins[13]);
    CHECK(fabsf(a.bins[11] - a.bins[13]) < 0.05f * a.bins[11]);
    PASS("psd_scaling");
}

/* ---- Band power: arguments, half-open bands, fractional resolution ---- */

static void test_band_power_args_and_ranges(void) {
    eni_dsp_psd_result_t psd;
    memset(&psd, 0, sizeof(psd));
    psd.bin_count = 64;
    psd.freq_resolution = 0.5f;
    for (int i = 0; i < 64; i++) psd.bins[i] = (float)i;  /* bin i at i/2 Hz */

    CHECK(eni_dsp_band_power(NULL, 0.0f, 10.0f) == 0.0f);
    CHECK(eni_dsp_delta_power(NULL) == 0.0f);
    CHECK(eni_dsp_gamma_power(NULL) == 0.0f);

    /* [1, 2) Hz at 0.5 Hz per bin: bins 2 (1.0 Hz) and 3 (1.5 Hz), not 4 */
    CHECK(eni_dsp_band_power(&psd, 1.0f, 2.0f) == 5.0f);
    /* Edges between bins */
    CHECK(eni_dsp_band_power(&psd, 0.9f, 2.1f) == 2.0f + 3.0f + 4.0f);
    /* Empty and inverted bands */
    CHECK(eni_dsp_band_power(&psd, 2.0f, 2.0f) == 0.0f);
    CHECK(eni_dsp_band_power(&psd, 5.0f, 1.0f) == 0.0f);
    /* The whole range: 0 + 1 + ... + 63 */
    CHECK(eni_dsp_band_power(&psd, 0.0f, 1000.0f) == 2016.0f);
    /* Only the first bin_count bins count */
    psd.bins[64] = 1000.0f;
    CHECK(eni_dsp_band_power(&psd, 0.0f, 1000.0f) == 2016.0f);
    psd.bin_count = 4;
    CHECK(eni_dsp_band_power(&psd, 0.0f, 1000.0f) == 6.0f);
    psd.bin_count = 0;
    CHECK(eni_dsp_band_power(&psd, 0.0f, 1000.0f) == 0.0f);

    /* No resolution, no frequencies: 0 */
    psd.bin_count = 64;
    psd.freq_resolution = 0.0f;
    CHECK(eni_dsp_band_power(&psd, 0.0f, 1000.0f) == 0.0f);
    CHECK(eni_dsp_alpha_power(&psd) == 0.0f);
    psd.freq_resolution = -1.0f;
    CHECK(eni_dsp_band_power(&psd, -1000.0f, 1000.0f) == 0.0f);
    PASS("band_power_args_and_ranges");
}

/* The standard bands at 0.5 Hz resolution: delta starts at 0.5 Hz (the DC
 * bin is no band's), gamma stops before 100 Hz. */
static void test_standard_bands_half_hz(void) {
    eni_dsp_psd_result_t psd;
    memset(&psd, 0, sizeof(psd));
    psd.bin_count = ENI_DSP_MAX_PSD_BINS;
    psd.freq_resolution = 0.5f;
    for (int i = 0; i < psd.bin_count; i++) psd.bins[i] = 1.0f;
    CHECK(eni_dsp_delta_power(&psd) == 7.0f);   /* 0.5 .. 3.5 Hz */
    CHECK(eni_dsp_theta_power(&psd) == 8.0f);   /* 4.0 .. 7.5 */
    CHECK(eni_dsp_alpha_power(&psd) == 10.0f);  /* 8.0 .. 12.5 */
    CHECK(eni_dsp_beta_power(&psd) == 34.0f);   /* 13.0 .. 29.5 */
    CHECK(eni_dsp_gamma_power(&psd) == 140.0f); /* 30.0 .. 99.5 */
    PASS("standard_bands_half_hz");
}

/* From a real PSD: a 10 Hz sine puts nearly all its power in alpha, and the
 * band functions agree with eni_dsp_band_power over the same edges. */
static void test_band_power_from_psd(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_psd_result_t psd;
    float sig[256];
    for (int i = 0; i < 256; i++) sig[i] = (float)(20.0 * sin(2.0 * M_PI * 10.0 * i / 256.0));
    CHECK(eni_dsp_fft_init(&ctx, 256) == ENI_OK);
    CHECK(eni_dsp_psd(&ctx, sig, 256, 256.0f, &psd) == ENI_OK);
    float total = eni_dsp_band_power(&psd, 0.0f, 128.0f);
    float alpha = eni_dsp_alpha_power(&psd);
    CHECK(alpha > 0.99f * total);
    CHECK(alpha == eni_dsp_band_power(&psd, 8.0f, 13.0f));
    CHECK(eni_dsp_theta_power(&psd) == eni_dsp_band_power(&psd, 4.0f, 8.0f));
    CHECK(eni_dsp_beta_power(&psd) == eni_dsp_band_power(&psd, 13.0f, 30.0f));
    CHECK(eni_dsp_delta_power(&psd) < 1e-3f * alpha);
    CHECK(eni_dsp_gamma_power(&psd) < 1e-3f * alpha);
    PASS("band_power_from_psd");
}

int main(void) {
    printf("=== ENI DSP Tests ===\n");
    test_fft_init();
    test_fft_known_sine();
    test_psd();
    test_band_power();
    test_band_edges_counted_once();
    test_artifact_detection();
    test_epoch_buffer();
    test_feature_extraction();
    test_fft_init_args_and_twiddles();
    test_fft_args();
    test_fft_exact_small();
    test_fft_matches_dft();
    test_psd_args();
    test_psd_matches_reference();
    test_psd_hann_window();
    test_psd_scaling();
    test_band_power_args_and_ranges();
    test_standard_bands_half_hz();
    test_band_power_from_psd();
    if (failed) {
        printf("\n=== %d passed, %d failed ===\n", passed, failed);
        return 1;
    }
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
