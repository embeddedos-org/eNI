// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for eni_fusion_cross_coherence() (common/dsp/src/feature_fusion.c).
 *
 * The result is a normalised correlation, so neither a constant offset nor the
 * unit the samples are stored in may change it.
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

#define SAMPLES 250

static float data[3 * SAMPLES];

/* Channels 0 and 1 are flat (unplugged inputs resting on an offset): they
 * carry no signal, so they are coherent with nothing. Rounding in a float
 * mean left each a residual, and two residuals correlate perfectly. */
static void test_flat_channels_not_coherent(void)
{
    CHECK(init_engine(3) == 0, "init failed");
    for (int s = 0; s < SAMPLES; s++) {
        data[s] = 100000.1f;
        data[SAMPLES + s] = 4200.7f;
        data[2 * SAMPLES + s] = 10.0f * sinf(0.1f * (float)s);
    }
    CHECK(eni_fusion_cross_coherence(&eng, data, SAMPLES) == 0, "refused");
    CHECK(eng.coherence[0][1] == 0.0f, "two flat channels: coherence %f, want 0",
          (double)eng.coherence[0][1]);
    CHECK(eng.coherence[0][2] == 0.0f && eng.coherence[1][2] == 0.0f,
          "flat against sine: not 0");
    PASS("flat_channels_not_coherent");
}

/* The same microvolt-range signals stored in volts and in microvolts. */
static void test_unit_does_not_matter(void)
{
    static const float unit[] = { 1.0f, 1e-6f };
    for (int u = 0; u < 2; u++) {
        CHECK(init_engine(2) == 0, "init failed");
        for (int s = 0; s < SAMPLES; s++) {
            float v = unit[u] * sinf(0.1f * (float)s);
            data[s] = v;
            data[SAMPLES + s] = -v;
        }
        CHECK(eni_fusion_cross_coherence(&eng, data, SAMPLES) == 0, "refused");
        CHECK(fabsf(eng.coherence[0][1] - 1.0f) < 1e-4f,
              "amplitude %g: coherence of a signal and its inverse %f, want 1",
              (double)unit[u], (double)eng.coherence[0][1]);
    }
    PASS("unit_does_not_matter");
}

int main(void)
{
    printf("=== fusion cross-coherence tests ===\n");
    test_flat_channels_not_coherent();
    test_unit_does_not_matter();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
