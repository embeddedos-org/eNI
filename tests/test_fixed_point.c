// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for the header-only Q15/Q31 helpers in common/math/include/eni/fixed_point.h

#include <stdio.h>
#include <assert.h>
#include "eni/fixed_point.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

static void test_int16_to_q15_in_range(void) {
    /* 100 in Q8 is 100/256; in Q15 that is 100 << 7 */
    assert(eni_int16_to_q15(100, 8) == 12800);
    /* -1 in Q0 is exactly -1.0, which Q15 represents */
    assert(eni_int16_to_q15(-1, 0) == Q15_MIN);
    /* More fractional bits than Q15: shift right */
    assert(eni_int16_to_q15(0x4000, 16) == 0x2000);
    PASS("int16_to_q15_in_range");
}

static void test_int16_to_q15_saturates(void) {
    /* +1.0 in Q0 is above Q15's range: it must saturate to Q15_MAX, not
     * wrap to Q15_MIN (-1.0). */
    assert(eni_int16_to_q15(1, 0) == Q15_MAX);
    /* 0x4000 in Q14 is +1.0 */
    assert(eni_int16_to_q15(0x4000, 14) == Q15_MAX);
    /* 2.0 in Q0 used to wrap to 0 */
    assert(eni_int16_to_q15(2, 0) == Q15_MAX);
    /* -2.0 in Q0 saturates at -1.0 */
    assert(eni_int16_to_q15(-2, 0) == Q15_MIN);
    PASS("int16_to_q15_saturates");
}

int main(void) {
    printf("=== ENI Fixed-Point Tests ===\n");
    test_int16_to_q15_in_range();
    test_int16_to_q15_saturates();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
