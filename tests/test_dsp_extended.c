// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Extended DSP tests: windowing, PSD edge cases, multi-channel, Hjorth parameters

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

static void test_fft_dc_signal(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float re[256], im[256];
    memset(im, 0, sizeof(im));
    for (int i = 0; i < 256; i++) re[i] = 1.0f;
    assert(eni_dsp_fft(&ctx, re, im, 256) == ENI_OK);
    float dc_mag = sqrtf(re[0] * re[0] + im[0] * im[0]);
    for (int i = 1; i < 128; i++) {
        float mag = sqrtf(re[i] * re[i] + im[i] * im[i]);
        assert(dc_mag > mag * 10.0f);
    }
    PASS("fft_dc_signal");
}

static void test_fft_zero_signal(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 64);
    float re[64], im[64];
    memset(re, 0, sizeof(re));
    memset(im, 0, sizeof(im));
    assert(eni_dsp_fft(&ctx, re, im, 64) == ENI_OK);
    for (int i = 0; i < 64; i++) {
        assert(fabsf(re[i]) < 1e-6f);
        assert(fabsf(im[i]) < 1e-6f);
    }
    PASS("fft_zero_signal");
}

static void test_fft_multiple_sines(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float re[256], im[256];
    memset(im, 0, sizeof(im));
    for (int i = 0; i < 256; i++) {
        re[i] = sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f)
              + sinf(2.0f * (float)M_PI * 30.0f * (float)i / 256.0f);
    }
    assert(eni_dsp_fft(&ctx, re, im, 256) == ENI_OK);
    float mag10 = sqrtf(re[10] * re[10] + im[10] * im[10]);
    float mag30 = sqrtf(re[30] * re[30] + im[30] * im[30]);
    float mag20 = sqrtf(re[20] * re[20] + im[20] * im[20]);
    assert(mag10 > mag20 * 5.0f);
    assert(mag30 > mag20 * 5.0f);
    PASS("fft_multiple_sines");
}

static void test_fft_invalid_size(void) {
    eni_dsp_fft_ctx_t ctx;
    assert(eni_dsp_fft_init(&ctx, 0) == ENI_ERR_INVALID);
    assert(eni_dsp_fft_init(&ctx, 3) == ENI_ERR_INVALID);
    assert(eni_dsp_fft_init(&ctx, 7) == ENI_ERR_INVALID);
    assert(eni_dsp_fft_init(&ctx, 1024) == ENI_ERR_INVALID);
    assert(eni_dsp_fft_init(&ctx, -1) == ENI_ERR_INVALID);
    PASS("fft_invalid_size");
}

static void test_fft_all_valid_sizes(void) {
    eni_dsp_fft_ctx_t ctx;
    int sizes[] = {2, 4, 8, 16, 32, 64, 128, 256, 512};
    for (int s = 0; s < 9; s++) {
        assert(eni_dsp_fft_init(&ctx, sizes[s]) == ENI_OK);
        assert(ctx.size == sizes[s]);
    }
    PASS("fft_all_valid_sizes");
}

static void test_psd_frequency_resolution(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float signal[256];
    for (int i = 0; i < 256; i++)
        signal[i] = sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f);
    eni_dsp_psd_result_t psd;
    assert(eni_dsp_psd(&ctx, signal, 256, 256.0f, &psd) == ENI_OK);
    assert(fabsf(psd.freq_resolution - 1.0f) < 0.1f);
    PASS("psd_frequency_resolution");
}

static void test_band_power_isolation(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float signal[256];
    for (int i = 0; i < 256; i++)
        signal[i] = 50.0f * sinf(2.0f * (float)M_PI * 22.0f * (float)i / 256.0f);
    eni_dsp_psd_result_t psd;
    eni_dsp_psd(&ctx, signal, 256, 256.0f, &psd);
    float beta = eni_dsp_beta_power(&psd);
    float delta = eni_dsp_delta_power(&psd);
    float theta = eni_dsp_theta_power(&psd);
    assert(beta > delta);
    assert(beta > theta);
    PASS("band_power_isolation");
}

static void test_gamma_band_power(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float signal[256];
    for (int i = 0; i < 256; i++)
        signal[i] = 50.0f * sinf(2.0f * (float)M_PI * 45.0f * (float)i / 256.0f);
    eni_dsp_psd_result_t psd;
    eni_dsp_psd(&ctx, signal, 256, 256.0f, &psd);
    float gamma = eni_dsp_gamma_power(&psd);
    float alpha = eni_dsp_alpha_power(&psd);
    assert(gamma > alpha);
    PASS("gamma_band_power");
}

static void test_artifact_no_false_positive(void) {
    float signal[64];
    for (int i = 0; i < 64; i++)
        signal[i] = 10.0f * sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f);
    eni_dsp_artifact_t art = eni_dsp_artifact_detect(signal, 64, 50.0f);
    assert(art.eye_blink == false);
    PASS("artifact_no_false_positive");
}

static void test_artifact_muscle(void) {
    float signal[128];
    memset(signal, 0, sizeof(signal));
    for (int i = 30; i < 60; i++) signal[i] = 200.0f * ((i % 2) ? 1.0f : -1.0f);
    eni_dsp_artifact_t art = eni_dsp_artifact_detect(signal, 128, 50.0f);
    assert(art.severity > 0.0f);
    PASS("artifact_muscle");
}

static void test_artifact_nan_sample(void) {
    float signal[256];
    for (int i = 0; i < 256; i++) signal[i] = 10.0f * sinf((float)i * 0.1f);
    signal[100] = NAN;
    eni_dsp_artifact_t art = eni_dsp_artifact_detect(signal, 256, 100.0f);
    assert(art.severity == 1.0f);
    assert(art.movement);
    PASS("artifact_nan_sample");
}

static void test_epoch_overflow(void) {
    eni_dsp_epoch_t epoch;
    eni_dsp_epoch_init(&epoch, 4, 256.0f);
    for (int i = 0; i < 10; i++) eni_dsp_epoch_push(&epoch, (float)i);
    assert(eni_dsp_epoch_ready(&epoch));
    assert(epoch.count == 4);
    PASS("epoch_overflow");
}

static void test_epoch_reset_and_refill(void) {
    eni_dsp_epoch_t epoch;
    eni_dsp_epoch_init(&epoch, 8, 256.0f);
    for (int i = 0; i < 8; i++) eni_dsp_epoch_push(&epoch, (float)i);
    assert(eni_dsp_epoch_ready(&epoch));
    eni_dsp_epoch_reset(&epoch);
    assert(!eni_dsp_epoch_ready(&epoch));
    for (int i = 0; i < 8; i++) eni_dsp_epoch_push(&epoch, (float)(i + 10));
    assert(eni_dsp_epoch_ready(&epoch));
    PASS("epoch_reset_and_refill");
}

static void test_features_zero_signal(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float signal[256];
    memset(signal, 0, sizeof(signal));
    eni_dsp_features_t feat;
    assert(eni_dsp_extract_features(&ctx, signal, 256, 256.0f, &feat) == ENI_OK);
    assert(feat.total_power < 0.01f);
    PASS("features_zero_signal");
}

static void test_features_hjorth_consistency(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float signal[256];
    for (int i = 0; i < 256; i++)
        signal[i] = 40.0f * sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f);
    eni_dsp_features_t feat;
    assert(eni_dsp_extract_features(&ctx, signal, 256, 256.0f, &feat) == ENI_OK);
    assert(feat.hjorth_activity > 0.0f);
    assert(feat.hjorth_mobility > 0.0f);
    assert(feat.hjorth_complexity > 0.0f);
    PASS("features_hjorth_consistency");
}

static void test_features_spectral_entropy_range(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float signal[256];
    for (int i = 0; i < 256; i++)
        signal[i] = 30.0f * sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f)
                  + 20.0f * sinf(2.0f * (float)M_PI * 20.0f * (float)i / 256.0f)
                  + 10.0f * sinf(2.0f * (float)M_PI * 40.0f * (float)i / 256.0f);
    eni_dsp_features_t feat;
    eni_dsp_extract_features(&ctx, signal, 256, 256.0f, &feat);
    assert(feat.spectral_entropy >= 0.0f);
    PASS("features_spectral_entropy_range");
}

static void test_band_power_custom_range(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_fft_init(&ctx, 256);
    float signal[256];
    for (int i = 0; i < 256; i++)
        signal[i] = 50.0f * sinf(2.0f * (float)M_PI * 15.0f * (float)i / 256.0f);
    eni_dsp_psd_result_t psd;
    eni_dsp_psd(&ctx, signal, 256, 256.0f, &psd);
    float custom = eni_dsp_band_power(&psd, 12.0f, 18.0f);
    float outside = eni_dsp_band_power(&psd, 25.0f, 35.0f);
    assert(custom > outside);
    PASS("band_power_custom_range");
}

/* ---- Artifact detection: each flag, its threshold, the severity ---- */

static int art_is(eni_dsp_artifact_t a, bool blink, bool muscle, bool movement) {
    return a.eye_blink == blink && a.muscle == muscle && a.movement == movement;
}

static void test_artifact_args(void) {
    float s[4] = { 1000.0f, -1000.0f, 1000.0f, -1000.0f };
    eni_dsp_artifact_t a = eni_dsp_artifact_detect(NULL, 4, 10.0f);
    CHECK(art_is(a, false, false, false) && a.severity == 0.0f);
    a = eni_dsp_artifact_detect(s, 0, 10.0f);
    CHECK(art_is(a, false, false, false) && a.severity == 0.0f);
    a = eni_dsp_artifact_detect(s, -3, 10.0f);
    CHECK(art_is(a, false, false, false) && a.severity == 0.0f);
    PASS("artifact_args");
}

/* threshold 10: blink above 30 (amplitude), muscle above 20 (sample-to-sample
 * step), movement above 50 (amplitude); each comparison is strict. */
static void test_artifact_thresholds(void) {
    eni_dsp_artifact_t a;

    float at_blink[1] = { 30.0f }, over_blink[1] = { 30.5f }, neg_blink[1] = { -30.5f };
    a = eni_dsp_artifact_detect(at_blink, 1, 10.0f);
    CHECK(art_is(a, false, false, false) && a.severity == 0.0f);
    a = eni_dsp_artifact_detect(over_blink, 1, 10.0f);
    CHECK(art_is(a, true, false, false));
    CHECK(fabsf(a.severity - 0.4f) < 1e-6f);
    a = eni_dsp_artifact_detect(neg_blink, 1, 10.0f);   /* |amplitude| */
    CHECK(art_is(a, true, false, false));

    /* Muscle alone: a step of 22 with amplitude 11 */
    float at_muscle[2] = { -10.0f, 10.0f }, over_muscle[2] = { -11.0f, 11.0f };
    a = eni_dsp_artifact_detect(at_muscle, 2, 10.0f);
    CHECK(art_is(a, false, false, false));
    a = eni_dsp_artifact_detect(over_muscle, 2, 10.0f);
    CHECK(art_is(a, false, true, false));
    CHECK(fabsf(a.severity - 0.3f) < 1e-6f);

    /* Movement implies blink: 50 is blink only, 51 both */
    float at_move[1] = { 50.0f }, over_move[1] = { 51.0f };
    a = eni_dsp_artifact_detect(at_move, 1, 10.0f);
    CHECK(art_is(a, true, false, false));
    a = eni_dsp_artifact_detect(over_move, 1, 10.0f);
    CHECK(art_is(a, true, false, true));
    CHECK(fabsf(a.severity - 0.7f) < 1e-6f);

    /* All three: the severity adds up to 1 and goes no higher */
    float all[2] = { 0.0f, 60.0f };
    a = eni_dsp_artifact_detect(all, 2, 10.0f);
    CHECK(art_is(a, true, true, true));
    CHECK(fabsf(a.severity - 1.0f) < 1e-6f && a.severity <= 1.0f);
    PASS("artifact_thresholds");
}

/* Every one of the n samples is looked at, and none after them. */
static void test_artifact_sample_range(void) {
    float s[16];
    memset(s, 0, sizeof(s));
    s[15] = 31.0f;
    CHECK(eni_dsp_artifact_detect(s, 16, 10.0f).eye_blink);
    CHECK(!eni_dsp_artifact_detect(s, 15, 10.0f).eye_blink);
    /* A single sample has no step, however large it is */
    CHECK(!eni_dsp_artifact_detect(&s[15], 1, 10.0f).muscle);
    /* The step into the last sample counts */
    float r[16];
    for (int i = 0; i < 16; i++) r[i] = 1.0f;
    r[15] = -20.0f;
    eni_dsp_artifact_t a = eni_dsp_artifact_detect(r, 16, 10.0f);
    CHECK(art_is(a, false, true, false));
    /* The largest step wins, not the last one */
    float t[4] = { 0.0f, 25.0f, 24.0f, 23.0f };
    CHECK(eni_dsp_artifact_detect(t, 4, 10.0f).muscle);
    PASS("artifact_sample_range");
}

/* ---- Epoch buffer ---- */

static void test_epoch_init_and_clamp(void) {
    eni_dsp_epoch_t ep;
    eni_dsp_epoch_init(NULL, 8, 250.0f);   /* no crash */

    memset(&ep, 0x5a, sizeof(ep));
    eni_dsp_epoch_init(&ep, 8, 250.0f);
    CHECK(ep.capacity == 8 && ep.count == 0 && ep.sample_rate == 250.0f);
    CHECK(ep.samples[0] == 0.0f && ep.samples[ENI_DSP_MAX_FFT_SIZE - 1] == 0.0f);

    /* Capacity is clamped to the buffer */
    eni_dsp_epoch_init(&ep, ENI_DSP_MAX_FFT_SIZE + 100, 500.0f);
    CHECK(ep.capacity == ENI_DSP_MAX_FFT_SIZE);
    for (int i = 0; i < ENI_DSP_MAX_FFT_SIZE + 100; i++) eni_dsp_epoch_push(&ep, (float)i);
    CHECK(ep.count == ENI_DSP_MAX_FFT_SIZE);
    CHECK(ep.samples[ENI_DSP_MAX_FFT_SIZE - 1] == (float)(ENI_DSP_MAX_FFT_SIZE - 1));
    CHECK(eni_dsp_epoch_ready(&ep));

    eni_dsp_epoch_init(&ep, ENI_DSP_MAX_FFT_SIZE, 500.0f);
    CHECK(ep.capacity == ENI_DSP_MAX_FFT_SIZE);
    PASS("epoch_init_and_clamp");
}

static void test_epoch_push_ready_reset(void) {
    eni_dsp_epoch_t ep;
    eni_dsp_epoch_push(NULL, 1.0f);         /* no crash */
    eni_dsp_epoch_reset(NULL);              /* no crash */
    CHECK(!eni_dsp_epoch_ready(NULL));

    eni_dsp_epoch_init(&ep, 3, 128.0f);
    eni_dsp_epoch_push(&ep, 1.5f);
    eni_dsp_epoch_push(&ep, -2.5f);
    CHECK(ep.count == 2 && !eni_dsp_epoch_ready(&ep));
    eni_dsp_epoch_push(&ep, 4.0f);
    CHECK(eni_dsp_epoch_ready(&ep));
    /* A full epoch keeps its samples; later pushes are dropped */
    eni_dsp_epoch_push(&ep, 99.0f);
    CHECK(ep.count == 3);
    CHECK(ep.samples[0] == 1.5f && ep.samples[1] == -2.5f && ep.samples[2] == 4.0f);
    CHECK(ep.samples[3] == 0.0f);

    /* Reset empties it but keeps capacity and rate; refilling overwrites */
    eni_dsp_epoch_reset(&ep);
    CHECK(ep.count == 0 && ep.capacity == 3 && ep.sample_rate == 128.0f);
    CHECK(!eni_dsp_epoch_ready(&ep));
    eni_dsp_epoch_push(&ep, 7.0f);
    CHECK(ep.samples[0] == 7.0f && ep.count == 1);
    PASS("epoch_push_ready_reset");
}

/* ---- Feature extraction ---- */

static void test_features_args(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_features_t f;
    float s[64];
    memset(s, 0, sizeof(s));
    CHECK(eni_dsp_fft_init(&ctx, 64) == ENI_OK);
    CHECK(eni_dsp_extract_features(NULL, s, 64, 256.0f, &f) == ENI_ERR_INVALID);
    CHECK(eni_dsp_extract_features(&ctx, NULL, 64, 256.0f, &f) == ENI_ERR_INVALID);
    CHECK(eni_dsp_extract_features(&ctx, s, 64, 256.0f, NULL) == ENI_ERR_INVALID);
    CHECK(eni_dsp_extract_features(&ctx, s, 0, 256.0f, &f) == ENI_ERR_INVALID);
    CHECK(eni_dsp_extract_features(&ctx, s, -1, 256.0f, &f) == ENI_ERR_INVALID);
    /* A length the FFT context was not set up for */
    CHECK(eni_dsp_extract_features(&ctx, s, 32, 256.0f, &f) == ENI_ERR_INVALID);
    PASS("features_args");
}

/* The band powers are those of eni_dsp_psd + the band functions, the total is
 * their sum and the entropy is computed from their shares. */
static void test_features_match_psd(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_psd_result_t psd;
    eni_dsp_features_t f;
    float s[256];
    for (int i = 0; i < 256; i++)
        s[i] = (float)(10.0 * sin(2.0 * M_PI * 2.0 * i / 256.0) + 6.0 * sin(2.0 * M_PI * 6.0 * i / 256.0)
                     + 8.0 * sin(2.0 * M_PI * 10.0 * i / 256.0) + 4.0 * sin(2.0 * M_PI * 20.0 * i / 256.0)
                     + 2.0 * sin(2.0 * M_PI * 50.0 * i / 256.0));
    CHECK(eni_dsp_fft_init(&ctx, 256) == ENI_OK);
    CHECK(eni_dsp_psd(&ctx, s, 256, 256.0f, &psd) == ENI_OK);
    CHECK(eni_dsp_extract_features(&ctx, s, 256, 256.0f, &f) == ENI_OK);

    CHECK(f.band_power[0] == eni_dsp_delta_power(&psd));
    CHECK(f.band_power[1] == eni_dsp_theta_power(&psd));
    CHECK(f.band_power[2] == eni_dsp_alpha_power(&psd));
    CHECK(f.band_power[3] == eni_dsp_beta_power(&psd));
    CHECK(f.band_power[4] == eni_dsp_gamma_power(&psd));
    float total = 0.0f;
    for (int b = 0; b < ENI_DSP_NUM_BANDS; b++) {
        CHECK(f.band_power[b] > 0.0f);
        total += f.band_power[b];
    }
    CHECK(f.total_power == total);

    double h = 0.0;
    for (int b = 0; b < ENI_DSP_NUM_BANDS; b++) {
        double p = (double)f.band_power[b] / (double)total;
        h -= p * log2(p);
    }
    CHECK(fabs((double)f.spectral_entropy - h) < 1e-5);
    CHECK(f.spectral_entropy > 0.0f && f.spectral_entropy < log2f((float)ENI_DSP_NUM_BANDS));
    PASS("features_match_psd");
}

/* Entropy in bits: one band holds the power -> about 0; two bands share it
 * equally -> about 1; nothing at all -> exactly 0. */
static void test_features_entropy_values(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_features_t f;
    float s[256];
    CHECK(eni_dsp_fft_init(&ctx, 256) == ENI_OK);

    for (int i = 0; i < 256; i++) s[i] = (float)(20.0 * sin(2.0 * M_PI * 10.0 * i / 256.0));
    CHECK(eni_dsp_extract_features(&ctx, s, 256, 256.0f, &f) == ENI_OK);
    CHECK(f.spectral_entropy >= 0.0f && f.spectral_entropy < 0.05f);

    for (int i = 0; i < 256; i++)
        s[i] = (float)(20.0 * sin(2.0 * M_PI * 6.0 * i / 256.0) + 20.0 * sin(2.0 * M_PI * 20.0 * i / 256.0));
    CHECK(eni_dsp_extract_features(&ctx, s, 256, 256.0f, &f) == ENI_OK);
    CHECK(fabsf(f.band_power[1] - f.band_power[3]) < 0.01f * f.band_power[1]);
    CHECK(fabsf(f.spectral_entropy - 1.0f) < 0.05f);

    memset(s, 0, sizeof(s));
    CHECK(eni_dsp_extract_features(&ctx, s, 256, 256.0f, &f) == ENI_OK);
    CHECK(f.total_power == 0.0f && f.spectral_entropy == 0.0f);
    CHECK(f.hjorth_activity == 0.0f && f.hjorth_mobility == 0.0f && f.hjorth_complexity == 0.0f);
    PASS("features_entropy_values");
}

/* Hjorth parameters worked by hand on 8 samples:
 *   1 3 1 3 ...: activity 1 (population variance), first difference +-2 ->
 *     mobility sqrt(4 / 1) = 2, second difference +-4 -> complexity
 *     sqrt(16 / 4) / 2 = 1
 *   0 1 2 ... 7: activity 63/12, mobility sqrt(12/63), no curvature ->
 *     complexity 0
 *   constant 5: activity 0, mobility and complexity 0 */
static void test_features_hjorth_exact(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_features_t f;
    float s[8];
    CHECK(eni_dsp_fft_init(&ctx, 8) == ENI_OK);

    for (int i = 0; i < 8; i++) s[i] = (i % 2) ? 3.0f : 1.0f;
    CHECK(eni_dsp_extract_features(&ctx, s, 8, 8.0f, &f) == ENI_OK);
    CHECK(fabsf(f.hjorth_activity - 1.0f) < 1e-6f);
    CHECK(fabsf(f.hjorth_mobility - 2.0f) < 1e-6f);
    CHECK(fabsf(f.hjorth_complexity - 1.0f) < 1e-6f);

    /* An offset changes none of them */
    for (int i = 0; i < 8; i++) s[i] += 100.0f;
    CHECK(eni_dsp_extract_features(&ctx, s, 8, 8.0f, &f) == ENI_OK);
    CHECK(fabsf(f.hjorth_activity - 1.0f) < 1e-5f);
    CHECK(fabsf(f.hjorth_mobility - 2.0f) < 1e-5f);
    CHECK(fabsf(f.hjorth_complexity - 1.0f) < 1e-5f);

    for (int i = 0; i < 8; i++) s[i] = (float)i;
    CHECK(eni_dsp_extract_features(&ctx, s, 8, 8.0f, &f) == ENI_OK);
    CHECK(fabsf(f.hjorth_activity - 5.25f) < 1e-5f);
    CHECK(fabs((double)f.hjorth_mobility - sqrt(12.0 / 63.0)) < 1e-6);
    CHECK(f.hjorth_complexity == 0.0f);

    for (int i = 0; i < 8; i++) s[i] = 5.0f;
    CHECK(eni_dsp_extract_features(&ctx, s, 8, 8.0f, &f) == ENI_OK);
    CHECK(f.hjorth_activity == 0.0f && f.hjorth_mobility == 0.0f && f.hjorth_complexity == 0.0f);
    PASS("features_hjorth_exact");
}

/* A sampled sine of frequency f has mobility 2 sin(pi f / fs) and complexity
 * about 1; scaling the signal scales activity by the square and leaves the
 * other two alone. */
static void test_features_hjorth_sine(void) {
    eni_dsp_fft_ctx_t ctx;
    eni_dsp_features_t a, b;
    float s1[256], s2[256];
    for (int i = 0; i < 256; i++) {
        s1[i] = (float)sin(2.0 * M_PI * 10.0 * i / 256.0);
        s2[i] = 10.0f * s1[i];
    }
    CHECK(eni_dsp_fft_init(&ctx, 256) == ENI_OK);
    CHECK(eni_dsp_extract_features(&ctx, s1, 256, 256.0f, &a) == ENI_OK);
    CHECK(eni_dsp_extract_features(&ctx, s2, 256, 256.0f, &b) == ENI_OK);
    CHECK(fabsf(a.hjorth_activity - 0.5f) < 1e-4f);
    double mob = 2.0 * sin(M_PI * 10.0 / 256.0);
    CHECK(fabs((double)a.hjorth_mobility - mob) < 0.01 * mob);
    CHECK(fabsf(a.hjorth_complexity - 1.0f) < 0.01f);
    CHECK(fabsf(b.hjorth_activity - 100.0f * a.hjorth_activity) < 1e-4f * b.hjorth_activity);
    CHECK(fabsf(b.hjorth_mobility - a.hjorth_mobility) < 1e-5f);
    CHECK(fabsf(b.hjorth_complexity - a.hjorth_complexity) < 1e-4f);
    /* A faster sine moves more per sample */
    for (int i = 0; i < 256; i++) s2[i] = (float)sin(2.0 * M_PI * 40.0 * i / 256.0);
    CHECK(eni_dsp_extract_features(&ctx, s2, 256, 256.0f, &b) == ENI_OK);
    CHECK(b.hjorth_mobility > 3.5f * a.hjorth_mobility);
    PASS("features_hjorth_sine");
}

int main(void) {
    printf("=== ENI DSP Extended Tests ===\n");
    test_fft_dc_signal();
    test_fft_zero_signal();
    test_fft_multiple_sines();
    test_fft_invalid_size();
    test_fft_all_valid_sizes();
    test_psd_frequency_resolution();
    test_band_power_isolation();
    test_gamma_band_power();
    test_artifact_no_false_positive();
    test_artifact_muscle();
    test_artifact_nan_sample();
    test_epoch_overflow();
    test_epoch_reset_and_refill();
    test_features_zero_signal();
    test_features_hjorth_consistency();
    test_features_spectral_entropy_range();
    test_band_power_custom_range();
    test_artifact_args();
    test_artifact_thresholds();
    test_artifact_sample_range();
    test_epoch_init_and_clamp();
    test_epoch_push_ready_reset();
    test_features_args();
    test_features_match_psd();
    test_features_entropy_values();
    test_features_hjorth_exact();
    test_features_hjorth_sine();
    if (failed) {
        printf("\n=== %d passed, %d failed ===\n", passed, failed);
        return 1;
    }
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
