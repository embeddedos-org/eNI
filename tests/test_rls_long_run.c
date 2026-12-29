// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Long-run test for the RLS filter (common/dsp/src/adaptive_filter.c).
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

/* White noise excites every direction, so the filter must identify a fixed
 * 16-tap system and stay on it. P is symmetric in exact arithmetic; when
 * rounding was allowed to make it asymmetric, the asymmetry grew by 1/lambda
 * per sample until the weights diverged. */
static void test_white_noise_stays_converged(void)
{
    static eni_rls_filter_t f;
    float x[16] = { 0 };
    uint32_t rng = 1;

    CHECK(eni_rls_init(&f, 16, 0.95f, 0.01f) == 0, "init failed");
    for (int n = 0; n < 100000; n++) {
        memmove(x + 1, x, 15 * sizeof(x[0]));
        x[0] = next_noise(&rng);
        float d = 0.0f;
        for (int i = 0; i < 16; i++) d += ((float)(i % 3) - 1.0f) * 0.5f * x[i];
        float e = eni_rls_update(&f, x[0], d);
        /* !(<=), so NaN fails too */
        if (n >= 1000 && !(fabsf(e) <= 1e-2f)) {
            CHECK(0, "sample %d: error %g after converging, want |e| <= 0.01", n, (double)e);
        }
    }
    PASS("white_noise_stays_converged");
}

int main(void)
{
    printf("=== RLS long-run tests ===\n");
    test_white_noise_stays_converged();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
