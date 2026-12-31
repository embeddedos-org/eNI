// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for eni_fusion_normalize() (common/dsp/src/feature_fusion.c): the result
 * is documented as zero-mean and unit-variance.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/feature_fusion.h"

static int passed = 0;
static int failed = 0;

#define CHECK(cond, ...)                                   \
    do {                                                   \
        if (!(cond)) {                                     \
            printf("  FAIL: " __VA_ARGS__);                \
            printf("\n");                                  \
            failed++;                                      \
            return;                                        \
        }                                                  \
    } while (0)
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

static eni_fusion_engine_t eng;

static int init_engine(uint32_t channels)
{
    eni_fusion_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_channels = channels;
    cfg.feature_size = 4;
    cfg.coherence_threshold = 0.5f;
    return eni_fusion_init(&eng, &cfg);
}

/* Equal features have no spread, so each one normalises to 0. The float mean
 * of seven values of 0.1 is one rounding step off, and dividing that step by
 * itself gave -1 for every feature. */
static void test_constant_features(void)
{
    float v[ENI_FUSION_MAX_FEATURES];
    CHECK(init_engine(1) == 0, "init failed");
    for (uint32_t len = 1; len <= ENI_FUSION_MAX_FEATURES; len++) {
        for (uint32_t i = 0; i < len; i++) v[i] = 0.1f;
        CHECK(eni_fusion_normalize(&eng, v, len) == 0, "refused");
        for (uint32_t i = 0; i < len; i++) {
            CHECK(v[i] == 0.0f, "%u features of 0.1: feature %u became %f, want 0",
                  len, i, (double)v[i]);
        }
    }
    PASS("constant_features");
}

/* Band powers in V^2 are this small. The spread was clamped to 1e-12, so
 * they did not come out with unit variance. */
static void test_small_features(void)
{
    float v[4] = { 1e-13f, 2e-13f, 3e-13f, 4e-13f };
    CHECK(init_engine(1) == 0, "init failed");
    CHECK(eni_fusion_normalize(&eng, v, 4) == 0, "refused");
    /* (4 - 2.5) / sqrt(1.25) */
    CHECK(fabsf(v[3] - 1.341641f) < 1e-3f, "largest of 1..4 x 1e-13 became %f, want 1.341641",
          (double)v[3]);
    PASS("small_features");
}

int main(void)
{
    printf("=== fusion normalisation tests ===\n");
    test_constant_features();
    test_small_features();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
