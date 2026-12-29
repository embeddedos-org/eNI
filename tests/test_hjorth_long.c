// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the Hjorth parameters in common/math/include/eni/math_ops.h use the
 * whole signal.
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

#define LEN 1024

static float sig[LEN], d1[LEN], d2[LEN];

/* The definition, with buffers of full length:
 * mobility(x) = sqrt(var(x') / var(x)), complexity(x) = mobility(x') / mobility(x) */
static float ref_mobility(void)
{
    return sqrtf(eni_math_vec_variance(d1, LEN - 1) / eni_math_vec_variance(sig, LEN));
}

static float ref_complexity(void)
{
    return sqrtf(eni_math_vec_variance(d2, LEN - 2) / eni_math_vec_variance(d1, LEN - 1)) /
           ref_mobility();
}

/* Slow for the first half, fast for the second. Only the first 512
 * differences were used, but the variance of all 1024 samples. */
static void test_second_half_counts(void)
{
    for (int i = 0; i < LEN; i++) {
        sig[i] = sinf((i < LEN / 2 ? 0.3f : 2.5f) * (float)i);
    }
    for (int i = 0; i < LEN - 1; i++) d1[i] = sig[i + 1] - sig[i];
    for (int i = 0; i < LEN - 2; i++) d2[i] = d1[i + 1] - d1[i];

    float mob = eni_math_hjorth_mobility(sig, LEN);
    CHECK(fabsf(mob - ref_mobility()) < 1e-3f, "mobility %f, want %f", (double)mob,
          (double)ref_mobility());
    float cplx = eni_math_hjorth_complexity(sig, LEN);
    CHECK(fabsf(cplx - ref_complexity()) < 1e-3f, "complexity %f, want %f", (double)cplx,
          (double)ref_complexity());
    PASS("second_half_counts");
}

/* Short signals: a constant, a ramp, and too few samples. */
static void test_degenerate(void)
{
    for (int i = 0; i < 64; i++) sig[i] = 3.0f;
    CHECK(eni_math_hjorth_mobility(sig, 64) == 0.0f, "mobility of a constant is not 0");
    CHECK(eni_math_hjorth_complexity(sig, 64) == 0.0f, "complexity of a constant is not 0");
    for (int i = 0; i < 64; i++) sig[i] = (float)i;
    CHECK(eni_math_hjorth_complexity(sig, 64) == 0.0f, "complexity of a ramp is not 0");
    CHECK(eni_math_hjorth_mobility(sig, 2) == 0.0f, "mobility of 2 samples is not 0");
    CHECK(eni_math_hjorth_complexity(sig, 3) == 0.0f, "complexity of 3 samples is not 0");
    PASS("degenerate");
}

int main(void)
{
    printf("=== Hjorth long-signal tests ===\n");
    test_second_half_counts();
    test_degenerate();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
