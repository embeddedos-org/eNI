// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for multi-channel feature fusion (common/dsp/src/feature_fusion.c):
 * init, cross-coherence, the spatial (CSP) transform, z-score normalisation
 * and coherence-based channel selection.
 *
 * Inputs are whole periods of sines and cosines with unit amplitude, so the
 * expected coherences (1, 1/sqrt(2), 0) follow from the definition, and the
 * selection tests set the coherence matrix to dyadic values so every score is
 * exact.
 *
 * Left out on purpose (open fix PRs change them): coherence of flat or
 * offset channels and its dependence on the unit of the samples (#342), and
 * normalising constant or very small features (#344).
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "eni/feature_fusion.h"

#ifndef M_SQRT1_2
#define M_SQRT1_2 0.70710678118654752440
#endif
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

#define NS 64

/* The engine holds two 32x32 matrices and a 2048-float buffer. */
static eni_fusion_engine_t eng;

static int init_engine(uint32_t nc, float threshold)
{
    eni_fusion_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_channels = nc;
    cfg.feature_size = 8;
    cfg.num_csp_pairs = 1;
    cfg.coherence_threshold = threshold;
    cfg.auto_select = true;
    return eni_fusion_init(&eng, &cfg);
}

/* Two full periods over NS samples: sin and cos are orthogonal. */
static float sin2(int n) { return (float)sin(2.0 * M_PI * 2.0 * n / NS); }
static float cos2(int n) { return (float)cos(2.0 * M_PI * 2.0 * n / NS); }

/* -------------------------------------------------------------- init */

static void test_init(void)
{
    eni_fusion_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_channels = 4;
    cfg.feature_size = 8;

    CHECK(eni_fusion_init(NULL, &cfg) == -1);
    CHECK(eni_fusion_init(&eng, NULL) == -1);
    cfg.num_channels = 0;
    CHECK(eni_fusion_init(&eng, &cfg) == -2);
    cfg.num_channels = ENI_FUSION_MAX_CHANNELS + 1;
    CHECK(eni_fusion_init(&eng, &cfg) == -2);
    cfg.num_channels = 4;
    cfg.feature_size = 0;
    CHECK(eni_fusion_init(&eng, &cfg) == -2);
    cfg.feature_size = ENI_FUSION_MAX_FEATURES + 1;
    CHECK(eni_fusion_init(&eng, &cfg) == -2);

    /* Maximum sizes accepted; config copied; W = I; all channels selected */
    memset(&eng, 0x5a, sizeof(eng));
    cfg.num_channels = ENI_FUSION_MAX_CHANNELS;
    cfg.feature_size = ENI_FUSION_MAX_FEATURES;
    cfg.num_csp_pairs = 3;
    cfg.coherence_threshold = 0.25f;
    cfg.auto_select = true;
    CHECK(eni_fusion_init(&eng, &cfg) == 0);
    CHECK(memcmp(&eng.config, &cfg, sizeof(cfg)) == 0);
    CHECK(eng.initialised);
    CHECK(eng.num_selected == ENI_FUSION_MAX_CHANNELS);
    CHECK(eng.sample_count == 0);
    for (uint32_t i = 0; i < ENI_FUSION_MAX_CHANNELS; i++) {
        CHECK(eng.selected[i]);
        CHECK(eng.mean[i] == 0.0f && eng.std_dev[i] == 0.0f);
        for (uint32_t j = 0; j < ENI_FUSION_MAX_CHANNELS; j++) {
            CHECK(eng.W[i][j] == (i == j ? 1.0f : 0.0f));
            CHECK(eng.coherence[i][j] == 0.0f);
        }
    }

    /* Fewer channels: W and the selection mask cover only those */
    CHECK(init_engine(3, 0.0f) == 0);
    CHECK(eng.W[2][2] == 1.0f && eng.W[3][3] == 0.0f);
    CHECK(eng.selected[2] && !eng.selected[3]);
    CHECK(eng.num_selected == 3);
    PASS("init");
}

static void test_uninitialised_and_bad_args(void)
{
    float data[2 * NS], out[2 * NS], feat[4] = { 1, 2, 3, 4 };
    memset(data, 0, sizeof(data));

    memset(&eng, 0, sizeof(eng));
    eng.config.num_channels = 2;
    CHECK(eni_fusion_cross_coherence(&eng, data, NS) == -3);
    CHECK(eni_fusion_csp_transform(&eng, data, out, NS) == -3);
    CHECK(eni_fusion_normalize(&eng, feat, 4) == -3);
    CHECK(eni_fusion_select_channels(&eng, 1) == -3);
    CHECK(feat[0] == 1.0f && eng.sample_count == 0);

    CHECK(eni_fusion_cross_coherence(NULL, data, NS) == -1);
    CHECK(eni_fusion_csp_transform(NULL, data, out, NS) == -1);
    CHECK(eni_fusion_normalize(NULL, feat, 4) == -1);
    CHECK(eni_fusion_select_channels(NULL, 1) == -1);

    CHECK(init_engine(2, 0.0f) == 0);
    CHECK(eni_fusion_cross_coherence(&eng, NULL, NS) == -1);
    CHECK(eni_fusion_csp_transform(&eng, NULL, out, NS) == -1);
    CHECK(eni_fusion_csp_transform(&eng, data, NULL, NS) == -1);
    CHECK(eni_fusion_normalize(&eng, NULL, 4) == -1);

    CHECK(eni_fusion_cross_coherence(&eng, data, 0) == -2);
    CHECK(eni_fusion_cross_coherence(&eng, data, ENI_FUSION_MAX_SAMPLES + 1) == -2);
    CHECK(eni_fusion_csp_transform(&eng, data, out, 0) == -2);
    CHECK(eni_fusion_csp_transform(&eng, data, out, ENI_FUSION_MAX_SAMPLES + 1) == -2);
    CHECK(eni_fusion_normalize(&eng, feat, 0) == -2);
    CHECK(feat[0] == 1.0f && eng.sample_count == 0);
    PASS("uninitialised_and_bad_args");
}

/* ------------------------------------------------------- coherence */

static void test_cross_coherence_values(void)
{
    /* ch0 = sin, ch1 = cos, ch2 = sin, ch3 = -2 sin, ch4 = sin + cos, ch5 = 0 */
    static float data[6 * NS];
    for (int n = 0; n < NS; n++) {
        data[0 * NS + n] = sin2(n);
        data[1 * NS + n] = cos2(n);
        data[2 * NS + n] = sin2(n);
        data[3 * NS + n] = -2.0f * sin2(n);
        data[4 * NS + n] = sin2(n) + cos2(n);
        data[5 * NS + n] = 0.0f;
    }
    CHECK(init_engine(6, 0.0f) == 0);
    CHECK(eni_fusion_cross_coherence(&eng, data, NS) == 0);

    for (int i = 0; i < 6; i++) {
        CHECK(eng.coherence[i][i] == 1.0f);
        for (int j = 0; j < 6; j++) {
            CHECK(eng.coherence[i][j] == eng.coherence[j][i]);
            CHECK(eng.coherence[i][j] >= 0.0f && eng.coherence[i][j] <= 1.0f);
        }
    }
    CHECK(NEAR(eng.coherence[0][1], 0.0, 1e-5));          /* orthogonal */
    CHECK(NEAR(eng.coherence[0][2], 1.0, 1e-5));          /* identical */
    CHECK(NEAR(eng.coherence[0][3], 1.0, 1e-5));          /* negated, scaled */
    CHECK(NEAR(eng.coherence[0][4], M_SQRT1_2, 1e-5));    /* half shared power */
    CHECK(NEAR(eng.coherence[1][4], M_SQRT1_2, 1e-5));
    CHECK(eng.coherence[0][5] == 0.0f);                   /* zero channel */
    CHECK(eng.coherence[4][5] == 0.0f);
    PASS("cross_coherence_values");
}

/* Only the configured channels and samples are read; the largest sample
 * count is accepted. */
static void test_cross_coherence_bounds(void)
{
    static float data[3 * ENI_FUSION_MAX_SAMPLES];
    const int ns = ENI_FUSION_MAX_SAMPLES;
    for (int n = 0; n < ns; n++) {
        float s = (float)sin(2.0 * M_PI * 5.0 * n / ns);
        data[n] = s;
        data[ns + n] = s;
        data[2 * ns + n] = (float)cos(2.0 * M_PI * 5.0 * n / ns);
    }
    CHECK(init_engine(2, 0.0f) == 0);
    eng.coherence[0][2] = 0.5f;
    CHECK(eni_fusion_cross_coherence(&eng, data, (uint32_t)ns) == 0);
    CHECK(NEAR(eng.coherence[0][1], 1.0, 1e-5));
    CHECK(eng.coherence[0][2] == 0.5f);  /* channel 2 is not configured */
    CHECK(eng.coherence[2][2] == 0.0f);

    /* Rows are num_samples long: the same buffer read as 2 x 32 samples
     * pairs data[0..31] with data[32..63], a different quarter of the sine */
    CHECK(eni_fusion_cross_coherence(&eng, data, 32) == 0);
    CHECK(!NEAR(eng.coherence[0][1], 1.0, 1e-3));
    PASS("cross_coherence_bounds");
}

/* ------------------------------------------------------------- CSP */

static void test_csp_transform(void)
{
    static float in[3 * NS], out[3 * NS];
    for (int n = 0; n < NS; n++) {
        in[n] = sin2(n);
        in[NS + n] = cos2(n);
        in[2 * NS + n] = 0.25f * (float)n;
    }

    /* Default W = I: output equals input */
    CHECK(init_engine(3, 0.0f) == 0);
    memset(out, 0, sizeof(out));
    CHECK(eni_fusion_csp_transform(&eng, in, out, NS) == 0);
    CHECK(memcmp(in, out, sizeof(in)) == 0);

    /* output[i][s] = sum_j W[i][j] * input[j][s] */
    eng.W[0][0] = 1.0f;  eng.W[0][1] = 1.0f;  eng.W[0][2] = 0.0f;
    eng.W[1][0] = 0.5f;  eng.W[1][1] = -1.0f; eng.W[1][2] = 0.0f;
    eng.W[2][0] = 0.0f;  eng.W[2][1] = 0.0f;  eng.W[2][2] = 2.0f;
    eng.W[0][3] = 100.0f;  /* outside num_channels: unused */
    CHECK(eni_fusion_csp_transform(&eng, in, out, NS) == 0);
    for (int n = 0; n < NS; n++) {
        CHECK(out[n] == in[n] + in[NS + n]);
        CHECK(out[NS + n] == 0.5f * in[n] - in[NS + n]);
        CHECK(out[2 * NS + n] == 2.0f * in[2 * NS + n]);
    }
    PASS("csp_transform");
}

/* A spatial mix feeds the coherence: sin and cos are not coherent, but after
 * W = [[1, 0], [1, 1]] the outputs sin and sin + cos share half their power. */
static void test_csp_then_coherence(void)
{
    static float in[2 * NS], out[2 * NS];
    for (int n = 0; n < NS; n++) {
        in[n] = sin2(n);
        in[NS + n] = cos2(n);
    }
    CHECK(init_engine(2, 0.0f) == 0);
    CHECK(eni_fusion_cross_coherence(&eng, in, NS) == 0);
    CHECK(NEAR(eng.coherence[0][1], 0.0, 1e-5));
    eng.W[1][0] = 1.0f;
    CHECK(eni_fusion_csp_transform(&eng, in, out, NS) == 0);
    CHECK(eni_fusion_cross_coherence(&eng, out, NS) == 0);
    CHECK(NEAR(eng.coherence[0][1], M_SQRT1_2, 1e-5));
    PASS("csp_then_coherence");
}

/* ------------------------------------------------------- normalise */

static void test_normalize_values(void)
{
    float f[5] = { 1, 2, 3, 4, 5 };
    const double sd = sqrt(2.0);  /* population std of 1..5 */
    CHECK(init_engine(4, 0.0f) == 0);
    CHECK(eni_fusion_normalize(&eng, f, 5) == 0);
    for (int i = 0; i < 5; i++)
        CHECK(NEAR(f[i], (i + 1 - 3) / sd, 1e-6));

    /* The first call sets the running statistics of the first len entries */
    CHECK(eng.sample_count == 1);
    for (int i = 0; i < 5; i++)
        CHECK(NEAR(eng.mean[i], 3.0, 1e-6) && NEAR(eng.std_dev[i], sd, 1e-6));
    CHECK(eng.mean[5] == 0.0f && eng.std_dev[5] == 0.0f);

    /* Later calls move them by 1%: mean 3 -> 3*0.99 + 6*0.01 */
    float g[5] = { 2, 4, 6, 8, 10 };
    CHECK(eni_fusion_normalize(&eng, g, 5) == 0);
    for (int i = 0; i < 5; i++)
        CHECK(NEAR(g[i], (2.0 * (i + 1) - 6.0) / (2.0 * sd), 1e-6));
    CHECK(eng.sample_count == 2);
    CHECK(NEAR(eng.mean[0], 3.03, 1e-5));
    CHECK(NEAR(eng.std_dev[0], sd * 1.01, 1e-5));
    CHECK(eng.mean[5] == 0.0f);
    PASS("normalize_values");
}

/* Any vector with a spread comes out with mean 0 and standard deviation 1;
 * the running statistics cover at most ENI_FUSION_MAX_CHANNELS entries. */
static void test_normalize_any_vector(void)
{
    float f[ENI_FUSION_MAX_FEATURES];
    uint32_t st = 31337u;
    double raw_sum = 0.0;
    for (int i = 0; i < ENI_FUSION_MAX_FEATURES; i++) {
        st = st * 1664525u + 1013904223u;
        f[i] = 10.0f + 5.0f * ((float)(st >> 8) / 8388608.0f - 1.0f);
        raw_sum += (double)f[i];
    }
    CHECK(init_engine(2, 0.0f) == 0);
    CHECK(eni_fusion_normalize(&eng, f, ENI_FUSION_MAX_FEATURES) == 0);
    double m = 0.0, v = 0.0;
    for (int i = 0; i < ENI_FUSION_MAX_FEATURES; i++) m += (double)f[i];
    m /= ENI_FUSION_MAX_FEATURES;
    for (int i = 0; i < ENI_FUSION_MAX_FEATURES; i++) v += ((double)f[i] - m) * ((double)f[i] - m);
    v /= ENI_FUSION_MAX_FEATURES;
    CHECK(NEAR(m, 0.0, 1e-5));
    CHECK(NEAR(v, 1.0, 1e-4));
    CHECK(NEAR(eng.mean[ENI_FUSION_MAX_CHANNELS - 1], raw_sum / ENI_FUSION_MAX_FEATURES, 1e-4));

    /* Two features: -1 and +1 whatever their values */
    float two[2] = { 7.0f, 9.0f };
    CHECK(eni_fusion_normalize(&eng, two, 2) == 0);
    CHECK(NEAR(two[0], -1.0, 1e-6) && NEAR(two[1], 1.0, 1e-6));
    PASS("normalize_any_vector");
}

/* --------------------------------------------------------- selection */

/* Three channels with exact scores (mean coherence with the other two):
 * c01 = 0.75, c02 = 0.25, c12 = 0.5 -> scores 0.5, 0.625, 0.375. */
static void set_coherence3(void)
{
    for (int i = 0; i < 3; i++) eng.coherence[i][i] = 1.0f;
    eng.coherence[0][1] = eng.coherence[1][0] = 0.75f;
    eng.coherence[0][2] = eng.coherence[2][0] = 0.25f;
    eng.coherence[1][2] = eng.coherence[2][1] = 0.5f;
}

static void test_select_top_k(void)
{
    CHECK(init_engine(3, 0.0f) == 0);
    set_coherence3();

    CHECK(eni_fusion_select_channels(&eng, 1) == 0);
    CHECK(eng.num_selected == 1);
    CHECK(!eng.selected[0] && eng.selected[1] && !eng.selected[2]);

    CHECK(eni_fusion_select_channels(&eng, 2) == 0);
    CHECK(eng.num_selected == 2);
    CHECK(eng.selected[0] && eng.selected[1] && !eng.selected[2]);

    /* 0 or more than configured means all */
    CHECK(eni_fusion_select_channels(&eng, 0) == 0);
    CHECK(eng.num_selected == 3 && eng.selected[0] && eng.selected[1] && eng.selected[2]);
    CHECK(eni_fusion_select_channels(&eng, 7) == 0);
    CHECK(eng.num_selected == 3 && eng.selected[2]);
    CHECK(!eng.selected[3]);
    PASS("select_top_k");
}

static void test_select_threshold(void)
{
    /* Threshold 0.5: 0.625 and 0.5 (equal, so kept) in, 0.375 out */
    CHECK(init_engine(3, 0.5f) == 0);
    set_coherence3();
    CHECK(eni_fusion_select_channels(&eng, 0) == 0);
    CHECK(eng.num_selected == 2);
    CHECK(eng.selected[0] && eng.selected[1] && !eng.selected[2]);

    /* Threshold above every score: the best channel is still kept */
    CHECK(init_engine(3, 0.9f) == 0);
    set_coherence3();
    CHECK(eni_fusion_select_channels(&eng, 0) == 0);
    CHECK(eng.num_selected == 1);
    CHECK(!eng.selected[0] && eng.selected[1] && !eng.selected[2]);
    PASS("select_threshold");
}

static void test_select_ties_and_single_channel(void)
{
    /* Equal scores: the lowest index wins */
    CHECK(init_engine(3, 0.0f) == 0);
    eng.coherence[0][1] = eng.coherence[1][0] = 0.5f;
    eng.coherence[0][2] = eng.coherence[2][0] = 0.5f;
    eng.coherence[1][2] = eng.coherence[2][1] = 0.5f;
    CHECK(eni_fusion_select_channels(&eng, 1) == 0);
    CHECK(eng.num_selected == 1 && eng.selected[0] && !eng.selected[1]);

    /* One channel has no partner: score 0, and it is still selected */
    CHECK(init_engine(1, 0.5f) == 0);
    CHECK(eni_fusion_select_channels(&eng, 0) == 0);
    CHECK(eng.num_selected == 1 && eng.selected[0]);
    PASS("select_ties_and_single_channel");
}

/* Coherence from real data drives the selection: the channel that is
 * coherent with none of the others is the one dropped. */
static void test_coherence_then_select(void)
{
    /* ch0 = sin, ch1 = sin + cos, ch2 = cos, ch3 = sin
     * scores: (0.71 + 0 + 1)/3, 0.71, (0.71 + 0 + 0)/3, (1 + 0.71 + 0)/3 */
    static float data[4 * NS];
    for (int n = 0; n < NS; n++) {
        data[n] = sin2(n);
        data[NS + n] = sin2(n) + cos2(n);
        data[2 * NS + n] = cos2(n);
        data[3 * NS + n] = sin2(n);
    }
    CHECK(init_engine(4, 0.0f) == 0);
    CHECK(eni_fusion_cross_coherence(&eng, data, NS) == 0);
    CHECK(eni_fusion_select_channels(&eng, 3) == 0);
    CHECK(eng.num_selected == 3);
    CHECK(eng.selected[0] && eng.selected[1] && !eng.selected[2] && eng.selected[3]);

    /* The same with a threshold of 0.5 instead of a count */
    CHECK(init_engine(4, 0.5f) == 0);
    CHECK(eni_fusion_cross_coherence(&eng, data, NS) == 0);
    CHECK(eni_fusion_select_channels(&eng, 0) == 0);
    CHECK(eng.num_selected == 3 && !eng.selected[2]);
    PASS("coherence_then_select");
}

int main(void)
{
    printf("=== feature fusion tests ===\n");
    test_init();
    test_uninitialised_and_bad_args();
    test_cross_coherence_values();
    test_cross_coherence_bounds();
    test_csp_transform();
    test_csp_then_coherence();
    test_normalize_values();
    test_normalize_any_vector();
    test_select_top_k();
    test_select_threshold();
    test_select_ties_and_single_channel();
    test_coherence_then_select();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
