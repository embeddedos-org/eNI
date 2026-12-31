// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the dimensionless features in common/math/include/eni/math_ops.h
 * do not depend on the unit of the samples.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/math_ops.h"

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

/* A 50 uV signal stored in microvolts and in volts. Hjorth mobility and
 * complexity are ratios, so both must give the same numbers. */
static void test_hjorth(void)
{
    static float uv[256], v[256];
    for (int i = 0; i < 256; i++) {
        uv[i] = 50.0f * sinf(0.3f * (float)i) + 20.0f * sinf(1.1f * (float)i);
        v[i] = uv[i] * 1e-6f;
    }
    float mob = eni_math_hjorth_mobility(uv, 256), mob_v = eni_math_hjorth_mobility(v, 256);
    float cplx = eni_math_hjorth_complexity(uv, 256), cplx_v = eni_math_hjorth_complexity(v, 256);
    CHECK(mob > 0.1f && fabsf(mob_v - mob) < 1e-3f, "mobility %f in uV, %f in V",
          (double)mob, (double)mob_v);
    CHECK(cplx > 0.1f && fabsf(cplx_v - cplx) < 1e-3f, "complexity %f in uV, %f in V",
          (double)cplx, (double)cplx_v);
    PASS("hjorth");
}

/* Four equal bins have an entropy of 2 bits, however small they are. */
static void test_entropy(void)
{
    const float large[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    const float small[4] = { 1e-10f, 1e-10f, 1e-10f, 1e-10f };
    CHECK(fabsf(eni_math_spectral_entropy(large, 4) - 2.0f) < 1e-4f, "entropy of large bins is not 2");
    CHECK(fabsf(eni_math_spectral_entropy(small, 4) - 2.0f) < 1e-4f,
          "entropy of four bins of 1e-10 is %f, want 2", (double)eni_math_spectral_entropy(small, 4));
    PASS("entropy");
}

/* No signal still gives 0, also where rounding leaves a residue. */
static void test_no_signal(void)
{
    static float flat[100], ramp[100], zero[100];
    for (int i = 0; i < 100; i++) {
        flat[i] = 0.1f;
        ramp[i] = 0.1f * (float)i;
    }
    CHECK(eni_math_hjorth_mobility(flat, 100) == 0.0f, "mobility of a flat signal is not 0");
    CHECK(eni_math_hjorth_complexity(flat, 100) == 0.0f, "complexity of a flat signal is not 0");
    CHECK(eni_math_hjorth_complexity(ramp, 100) == 0.0f, "complexity of a ramp is %f, want 0",
          (double)eni_math_hjorth_complexity(ramp, 100));
    CHECK(eni_math_spectral_entropy(zero, 100) == 0.0f, "entropy of an empty spectrum is not 0");
    PASS("no_signal");
}

int main(void)
{
    printf("=== scale independence tests ===\n");
    test_hjorth();
    test_entropy();
    test_no_signal();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
