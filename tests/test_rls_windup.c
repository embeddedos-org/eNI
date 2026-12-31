// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the RLS filter (common/dsp/src/adaptive_filter.c) when the input
 * carries no new information: silence, or a constant.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/adaptive_filter.h"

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

/* xorshift32, so every run sees the same input. Returns a value in [-1, 1). */
static float next_noise(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return (float)(x & 0xFFFFFF) / 8388608.0f - 1.0f;
}

static eni_rls_filter_t f;

/* Run n samples of value (or of noise, when noise is set) through a system
 * with d = 0.5 x. Returns the largest |error| over the last half, or -1 if
 * any error was not finite. */
static float feed(int n, float value, uint32_t *noise)
{
    float worst = 0.0f;
    for (int i = 0; i < n; i++) {
        float x = noise ? next_noise(noise) : value;
        float e = eni_rls_update(&f, x, 0.5f * x);
        if (!isfinite(e)) return -1.0f;
        if (i >= n / 2 && fabsf(e) > worst) worst = fabsf(e);
    }
    return worst;
}

/* With no input, P was divided by lambda on every sample until it was
 * infinite; the next update computed 0 * inf and every weight became NaN for
 * good. 20000 samples is 80 s at 250 Hz. */
static void test_silence_then_signal(void)
{
    uint32_t rng = 1;
    CHECK(eni_rls_init(&f, 8, 0.99f, 0.01f) == 0, "init failed");
    CHECK(feed(500, 0.0f, &rng) >= 0.0f, "noise: error not finite");
    CHECK(feed(20000, 0.0f, NULL) >= 0.0f, "silence: error not finite");
    CHECK(isfinite(f.w[0]), "weight 0 is %f after 20000 silent samples", (double)f.w[0]);
    float worst = feed(500, 0.0f, &rng);
    CHECK(worst >= 0.0f && worst < 1e-2f, "after silence: worst error %f, want < 0.01",
          (double)worst);
    PASS("silence_then_signal");
}

/* A constant excites one direction only; P grew without bound in the rest. */
static void test_constant_input(void)
{
    CHECK(eni_rls_init(&f, 4, 0.99f, 0.01f) == 0, "init failed");
    float worst = feed(20000, 1.0f, NULL);
    CHECK(worst >= 0.0f && worst < 1e-2f, "constant input: worst error %f, want < 0.01",
          (double)worst);
    PASS("constant_input");
}

int main(void)
{
    printf("=== RLS wind-up tests ===\n");
    test_silence_then_signal();
    test_constant_input();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
