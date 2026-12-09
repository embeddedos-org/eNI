// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the sliding-window artifact engine (common/dsp/src/artifact_removal.c).
 *
 * The per-channel running mean must be the mean of the samples in the window,
 * both while the window fills and after it is full. It used to add
 * sample / count while filling (as if the oldest slot held a real 0), so a
 * constant input settled at value * (1 + 1/2 + ... + 1/window) and a clean DC
 * offset was flagged and overwritten as an artifact on every sample.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/artifact_removal.h"

static int passed = 0;
static int failed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

/* CHECK, not assert.
 *
 * This suite is an add_test() target, so a Release configuration builds it
 * with -DNDEBUG, where assert expands to nothing -- including the
 * eni_artifact_init / eni_artifact_process calls that used to sit inside it.
 * The engine then stays zeroed, every comparison fails, and the assert that
 * was meant to report the failure is compiled away too, so the suite prints
 * [PASS] four times and exits 0 against a completely unfixed engine.
 * CHECK evaluates its condition in every configuration and records a failure
 * that main turns into a non-zero exit. */
#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failed++; \
            return; \
        } \
    } while (0)

static void config_one_channel(eni_artifact_config_t *cfg, uint32_t window)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->num_channels     = 1;
    cfg->window_size      = window;
    cfg->global_threshold = 50.0f;
    cfg->adaptive_rate    = 0.01f;
    cfg->channels[0].enabled         = true;
    cfg->channels[0].blink_threshold = 30.0f;
    cfg->channels[0].emg_threshold   = 30.0f;
}

/* xorshift32, so every run sees the same sequences. */
static uint32_t next_u32(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static float next_float(uint32_t *s, float lo, float hi)
{
    return lo + (hi - lo) * (float)(next_u32(s) & 0xFFFFFF) / 16777216.0f;
}

/* A constant input: the running mean equals it from the first sample on. */
static void test_constant_input_mean(void)
{
    const uint32_t windows[] = { 1, 2, 4, 16, 128 };
    for (size_t w = 0; w < sizeof(windows) / sizeof(windows[0]); w++) {
        eni_artifact_config_t cfg;
        eni_artifact_engine_t eng;
        config_one_channel(&cfg, windows[w]);
        cfg.channels[0].enabled = false; /* push only, no correction */
        CHECK(eni_artifact_init(&eng, &cfg) == 0);

        for (uint32_t i = 0; i < 3 * windows[w]; i++) {
            float x = 10.0f;
            CHECK(eni_artifact_process(&eng, &x, 1, NULL) == 0);
            float mean = eng.state[0].running_mean;
            if (!(fabsf(mean - 10.0f) <= 1e-4f)) {  /* NaN-safe: NaN fails */
                printf("window %u, sample %u: running mean %f, want 10\n",
                       windows[w], i + 1, (double)mean);
                CHECK(0);
            }
        }
    }
    PASS("constant_input_mean");
}

/* Random input over many seeds: the running mean tracks the true mean of the
 * last min(count, window) samples, while filling and after. */
static void test_random_input_mean_many_seeds(void)
{
    const uint32_t windows[] = { 1, 3, 8, 32, 128 };
    for (uint32_t seed = 1; seed <= 200; seed++) {
        for (size_t w = 0; w < sizeof(windows) / sizeof(windows[0]); w++) {
            const uint32_t ws = windows[w];
            eni_artifact_config_t cfg;
            eni_artifact_engine_t eng;
            config_one_channel(&cfg, ws);
            cfg.channels[0].enabled = false;
            CHECK(eni_artifact_init(&eng, &cfg) == 0);

            uint32_t rng = seed * 2654435761u;
            float offset = next_float(&rng, -200.0f, 200.0f);
            float hist[3 * 128];
            uint32_t n = 3 * ws;
            for (uint32_t i = 0; i < n; i++) {
                float x = offset + next_float(&rng, -20.0f, 20.0f);
                hist[i] = x;
                CHECK(eni_artifact_process(&eng, &x, 1, NULL) == 0);

                uint32_t len = (i + 1 < ws) ? i + 1 : ws;
                double sum = 0.0;
                for (uint32_t k = i + 1 - len; k <= i; k++) sum += (double)hist[k];
                double want = sum / (double)len;
                double got = (double)eng.state[0].running_mean;
                if (!(fabs(got - want) <= 1e-2 + 1e-4 * fabs(want))) {  /* NaN-safe */
                    printf("seed %u, window %u, sample %u: running mean %f, want %f\n",
                           seed, ws, i + 1, got, want);
                    CHECK(0);
                }
            }
        }
    }
    PASS("random_input_mean_many_seeds");
}

/* A clean signal on a DC offset (no blink, no EMG, no motion) is left alone. */
static void test_dc_offset_not_flagged(void)
{
    const float offsets[] = { 0.0f, 40.0f, 100.0f, -100.0f };
    for (size_t o = 0; o < sizeof(offsets) / sizeof(offsets[0]); o++) {
        eni_artifact_config_t cfg;
        eni_artifact_engine_t eng;
        config_one_channel(&cfg, 32);
        CHECK(eni_artifact_init(&eng, &cfg) == 0);

        uint32_t flagged = 0;
        for (uint32_t i = 0; i < 512; i++) {
            float in = offsets[o] + 2.0f * sinf(0.3f * (float)i);
            float x = in;
            eni_artifact_flag_t f = ENI_ARTIFACT_NONE;
            CHECK(eni_artifact_process(&eng, &x, 1, &f) == 0);
            if (f != ENI_ARTIFACT_NONE || x != in) flagged++;
        }
        if (flagged != 0) {
            printf("offset %.0f: %u of 512 clean samples flagged\n",
                   (double)offsets[o], flagged);
            CHECK(0);
        }
    }
    PASS("dc_offset_not_flagged");
}

/* A large step on top of the offset is still flagged as a blink. */
static void test_blink_still_flagged(void)
{
    eni_artifact_config_t cfg;
    eni_artifact_engine_t eng;
    config_one_channel(&cfg, 32);
    CHECK(eni_artifact_init(&eng, &cfg) == 0);

    for (uint32_t i = 0; i < 64; i++) {
        float x = 100.0f;
        CHECK(eni_artifact_process(&eng, &x, 1, NULL) == 0);
    }
    float x = 300.0f;
    eni_artifact_flag_t f = ENI_ARTIFACT_NONE;
    CHECK(eni_artifact_process(&eng, &x, 1, &f) == 0);
    CHECK(f & ENI_ARTIFACT_BLINK);
    /* Correction is lerp(cur, lerp(prev2, prev, 0.5), ratio) with the default
     * ratio 0.8. Both neighbours are 100, so the target is
     * 300 + 0.8 * (100 - 300) = 140. "x < 300" also accepted 0, or a large
     * negative value, which is not a correction toward the neighbours. */
    const float want_corrected = 140.0f;
    if (!(fabsf(x - want_corrected) <= 0.01f)) {  /* NaN-safe: NaN fails */
        printf("corrected sample %f, want %f (neighbours 100, input 300)\n",
               (double)x, (double)want_corrected);
        CHECK(0);
    }
    PASS("blink_still_flagged");
}

int main(void)
{
    printf("=== artifact removal tests ===\n");
    test_constant_input_mean();
    test_random_input_mean_many_seeds();
    test_dc_offset_not_flagged();
    test_blink_still_flagged();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
