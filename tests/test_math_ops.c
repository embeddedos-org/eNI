// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for the header-only DSP helpers in common/math/include/eni/math_ops.h

#include <stdio.h>
#include <assert.h>
#include <math.h>
#include "eni/math_ops.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

static void test_window_endpoints(void) {
    float w[8];
    eni_math_window_hann(w, 8);
    assert(fabsf(w[0]) < 1e-6f && fabsf(w[7]) < 1e-6f);
    eni_math_window_hamming(w, 8);
    assert(fabsf(w[0] - 0.08f) < 1e-6f && fabsf(w[7] - 0.08f) < 1e-6f);
    eni_math_window_blackman(w, 8);
    assert(fabsf(w[0]) < 1e-6f && fabsf(w[7]) < 1e-6f);
    PASS("window_endpoints");
}

static void test_window_length_one(void) {
    /* A one-point window is the single coefficient 1.0 (as in NumPy and
     * SciPy); the n - 1 denominator must not turn it into 0/0 = NaN. */
    float w[1];
    w[0] = 0.0f;
    eni_math_window_hann(w, 1);
    assert(w[0] == 1.0f);
    w[0] = 0.0f;
    eni_math_window_hamming(w, 1);
    assert(w[0] == 1.0f);
    w[0] = 0.0f;
    eni_math_window_blackman(w, 1);
    assert(w[0] == 1.0f);
    PASS("window_length_one");
}

int main(void) {
    printf("=== ENI Math Ops Tests ===\n");
    test_window_endpoints();
    test_window_length_one();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
