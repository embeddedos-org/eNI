// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_transfer.c
 * @brief Unit tests for cross-session transfer alignment (init, source and
 *        target statistics, diagonal alignment, apply).
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/transfer.h"

static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) \
    do { \
        tests_run++; \
        printf("  TEST %-45s ", #name); \
    } while (0)

#define PASS() \
    do { \
        tests_passed++; \
        printf("[PASS]\n"); \
    } while (0)

#define FAIL(msg) \
    do { \
        tests_failed++; \
        printf("[FAIL] %s\n", msg); \
    } while (0)

#define CHECK(cond, msg) \
    do { if (!(cond)) { FAIL(msg); return; } } while (0)

#define NEAR(a, b, tol) (fabsf((float)(a) - (float)(b)) <= (float)(tol))

static eni_transfer_t g_xfer;

static void test_init_bounds(void)
{
    TEST(init_bounds_and_identity);
    CHECK(eni_transfer_init(NULL, 4) == ENI_ERR_INVALID, "NULL xfer");
    CHECK(eni_transfer_init(&g_xfer, 0) == ENI_ERR_INVALID, "0 features");
    CHECK(eni_transfer_init(&g_xfer, -1) == ENI_ERR_INVALID, "negative features");
    CHECK(eni_transfer_init(&g_xfer, ENI_TRANSFER_MAX_FEATURES + 1) == ENI_ERR_INVALID,
          "max+1 features");
    CHECK(eni_transfer_init(&g_xfer, 1) == ENI_OK, "1 feature");

    memset(&g_xfer, 0x7F, sizeof(g_xfer));
    CHECK(eni_transfer_init(&g_xfer, ENI_TRANSFER_MAX_FEATURES) == ENI_OK, "max features");
    CHECK(g_xfer.num_features == ENI_TRANSFER_MAX_FEATURES, "num_features");
    CHECK(!g_xfer.fitted, "fitted after init");
    const int n = ENI_TRANSFER_MAX_FEATURES;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            CHECK(g_xfer.transform[i * n + j] == (i == j ? 1.0f : 0.0f),
                  "transform is not identity");
    PASS();
}

static void test_fit_invalid(void)
{
    TEST(fit_invalid_args);
    const float data[4] = { 1, 2, 3, 4 };
    CHECK(eni_transfer_init(&g_xfer, 2) == ENI_OK, "init");
    CHECK(eni_transfer_fit_source(NULL, data, 2) == ENI_ERR_INVALID, "src NULL xfer");
    CHECK(eni_transfer_fit_source(&g_xfer, NULL, 2) == ENI_ERR_INVALID, "src NULL data");
    CHECK(eni_transfer_fit_source(&g_xfer, data, 0) == ENI_ERR_INVALID, "src 0 samples");
    CHECK(eni_transfer_fit_source(&g_xfer, data, -3) == ENI_ERR_INVALID, "src neg samples");
    CHECK(eni_transfer_fit_target(NULL, data, 2) == ENI_ERR_INVALID, "tgt NULL xfer");
    CHECK(eni_transfer_fit_target(&g_xfer, NULL, 2) == ENI_ERR_INVALID, "tgt NULL data");
    CHECK(eni_transfer_fit_target(&g_xfer, data, 0) == ENI_ERR_INVALID, "tgt 0 samples");
    CHECK(eni_transfer_compute_alignment(NULL) == ENI_ERR_INVALID, "align NULL");
    PASS();
}

/* Two features, four samples (row-major: sample0 f0 f1, sample1 f0 f1, ...).
 * f0 = {1, 3, 1, 3}: mean 2, population std 1.
 * f1 = {2, 6, 2, 6}: mean 4, population std 2, perfectly correlated with f0.
 * cov = [[1, 2], [2, 4]]. */
static const float k_src[8] = { 1, 2,  3, 6,  1, 2,  3, 6 };

static void test_fit_statistics(void)
{
    TEST(fit_source_statistics);
    CHECK(eni_transfer_init(&g_xfer, 2) == ENI_OK, "init");
    CHECK(eni_transfer_fit_source(&g_xfer, k_src, 4) == ENI_OK, "fit_source");
    CHECK(NEAR(g_xfer.src_mean[0], 2.0f, 1e-6) && NEAR(g_xfer.src_mean[1], 4.0f, 1e-6), "mean");
    CHECK(NEAR(g_xfer.src_std[0], 1.0f, 1e-6) && NEAR(g_xfer.src_std[1], 2.0f, 1e-6),
          "std (population)");
    CHECK(NEAR(g_xfer.src_cov[0], 1.0f, 1e-6) && NEAR(g_xfer.src_cov[1], 2.0f, 1e-6) &&
          NEAR(g_xfer.src_cov[2], 2.0f, 1e-6) && NEAR(g_xfer.src_cov[3], 4.0f, 1e-6),
          "covariance");
    /* Target stats are kept separately. */
    CHECK(g_xfer.tgt_mean[0] == 0.0f && g_xfer.tgt_std[0] == 0.0f, "source fit touched target");

    CHECK(eni_transfer_fit_target(&g_xfer, k_src, 4) == ENI_OK, "fit_target");
    CHECK(NEAR(g_xfer.tgt_mean[1], 4.0f, 1e-6) && NEAR(g_xfer.tgt_std[1], 2.0f, 1e-6),
          "target stats");
    CHECK(NEAR(g_xfer.tgt_cov[1], 2.0f, 1e-6), "target covariance");

    /* Refit replaces, not accumulates. */
    const float shifted[8] = { 11, 2,  13, 6,  11, 2,  13, 6 };
    CHECK(eni_transfer_fit_source(&g_xfer, shifted, 4) == ENI_OK, "refit");
    CHECK(NEAR(g_xfer.src_mean[0], 12.0f, 1e-5) && NEAR(g_xfer.src_std[0], 1.0f, 1e-5),
          "refit accumulated old stats");
    PASS();
}

static void test_constant_feature_std_floor(void)
{
    TEST(constant_feature_std_floor);
    const float constant[6] = { 5, 5, 5, 5, 5, 5 }; /* 1 feature, 6 samples */
    CHECK(eni_transfer_init(&g_xfer, 1) == ENI_OK, "init");
    CHECK(eni_transfer_fit_source(&g_xfer, constant, 6) == ENI_OK, "fit");
    CHECK(NEAR(g_xfer.src_mean[0], 5.0f, 1e-6), "mean");
    CHECK(g_xfer.src_std[0] > 0.0f && g_xfer.src_std[0] <= 1e-7f, "std not floored > 0");
    CHECK(eni_transfer_fit_target(&g_xfer, constant, 6) == ENI_OK, "fit tgt");
    CHECK(eni_transfer_compute_alignment(&g_xfer) == ENI_OK, "align");
    CHECK(isfinite(g_xfer.transform[0]), "transform not finite for constant feature");
    float in = 5.0f, out = 0.0f;
    CHECK(eni_transfer_apply(&g_xfer, &in, &out, 1) == ENI_OK, "apply");
    CHECK(NEAR(out, 5.0f, 1e-5), "constant feature not preserved");
    PASS();
}

static void test_apply_requires_alignment(void)
{
    TEST(apply_requires_alignment_and_args);
    float in[2] = { 1, 2 }, out[2] = { 0, 0 };
    CHECK(eni_transfer_init(&g_xfer, 2) == ENI_OK, "init");
    CHECK(eni_transfer_fit_source(&g_xfer, k_src, 4) == ENI_OK, "fit src");
    CHECK(eni_transfer_fit_target(&g_xfer, k_src, 4) == ENI_OK, "fit tgt");
    CHECK(eni_transfer_apply(&g_xfer, in, out, 2) == ENI_ERR_INVALID, "apply before alignment");
    CHECK(eni_transfer_compute_alignment(&g_xfer) == ENI_OK, "align");
    CHECK(g_xfer.fitted, "fitted not set");
    CHECK(eni_transfer_apply(NULL, in, out, 2) == ENI_ERR_INVALID, "NULL xfer");
    CHECK(eni_transfer_apply(&g_xfer, NULL, out, 2) == ENI_ERR_INVALID, "NULL input");
    CHECK(eni_transfer_apply(&g_xfer, in, NULL, 2) == ENI_ERR_INVALID, "NULL output");
    CHECK(eni_transfer_apply(&g_xfer, in, out, 1) == ENI_ERR_INVALID, "too few features");
    CHECK(eni_transfer_apply(&g_xfer, in, out, 3) == ENI_ERR_INVALID, "too many features");
    CHECK(out[0] == 0.0f && out[1] == 0.0f, "output written on error");
    PASS();
}

static void test_alignment_maps_source_to_target(void)
{
    TEST(alignment_maps_source_to_target);
    /* Source: f0 = {1,3,1,3} (mean 2, std 1), f1 = {2,6,2,6} (mean 4, std 2).
     * Target: f0 = {10,14,10,14} (mean 12, std 2), f1 = {0,1,0,1} (mean .5, std .5). */
    const float tgt[8] = { 10, 0,  14, 1,  10, 0,  14, 1 };
    CHECK(eni_transfer_init(&g_xfer, 2) == ENI_OK, "init");
    CHECK(eni_transfer_fit_source(&g_xfer, k_src, 4) == ENI_OK, "fit src");
    CHECK(eni_transfer_fit_target(&g_xfer, tgt, 4) == ENI_OK, "fit tgt");
    CHECK(eni_transfer_compute_alignment(&g_xfer) == ENI_OK, "align");

    /* Diagonal transform = tgt_std / src_std, off-diagonal zero. */
    CHECK(NEAR(g_xfer.transform[0], 2.0f, 1e-5), "transform[0][0]");
    CHECK(NEAR(g_xfer.transform[3], 0.25f, 1e-5), "transform[1][1]");
    CHECK(g_xfer.transform[1] == 0.0f && g_xfer.transform[2] == 0.0f, "off-diagonal not zero");

    /* Source mean -> target mean. */
    float in[2] = { 2.0f, 4.0f }, out[2];
    CHECK(eni_transfer_apply(&g_xfer, in, out, 2) == ENI_OK, "apply mean");
    CHECK(NEAR(out[0], 12.0f, 1e-5) && NEAR(out[1], 0.5f, 1e-5), "mean not mapped to target mean");

    /* One source std above the mean -> one target std above the target mean. */
    in[0] = 3.0f; in[1] = 6.0f;
    CHECK(eni_transfer_apply(&g_xfer, in, out, 2) == ENI_OK, "apply +1 std");
    CHECK(NEAR(out[0], 14.0f, 1e-5) && NEAR(out[1], 1.0f, 1e-5), "+1 std not mapped");

    /* Every transformed source sample lands on a target sample. */
    for (int s = 0; s < 4; s++) {
        CHECK(eni_transfer_apply(&g_xfer, &k_src[s * 2], out, 2) == ENI_OK, "apply sample");
        CHECK(NEAR(out[0], tgt[s * 2], 1e-5) && NEAR(out[1], tgt[s * 2 + 1], 1e-5),
              "source sample not mapped onto target sample");
    }
    PASS();
}

static void test_identical_sessions_identity(void)
{
    TEST(identical_sessions_identity);
    CHECK(eni_transfer_init(&g_xfer, 2) == ENI_OK, "init");
    CHECK(eni_transfer_fit_source(&g_xfer, k_src, 4) == ENI_OK, "fit src");
    CHECK(eni_transfer_fit_target(&g_xfer, k_src, 4) == ENI_OK, "fit tgt");
    CHECK(eni_transfer_compute_alignment(&g_xfer) == ENI_OK, "align");
    const float in[2] = { -7.5f, 100.25f };
    float out[2];
    CHECK(eni_transfer_apply(&g_xfer, in, out, 2) == ENI_OK, "apply");
    CHECK(NEAR(out[0], in[0], 1e-4) && NEAR(out[1], in[1], 1e-4), "same session not identity");
    PASS();
}

int main(void)
{
    printf("=== ENI Transfer Alignment Tests ===\n\n");

    test_init_bounds();
    test_fit_invalid();
    test_fit_statistics();
    test_constant_feature_std_floor();
    test_apply_requires_alignment();
    test_alignment_maps_source_to_target();
    test_identical_sessions_identity();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);

    return tests_failed > 0 ? 1 : 0;
}
