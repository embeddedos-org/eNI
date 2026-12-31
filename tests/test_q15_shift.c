// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for eni_q15_shift_left() (common/math/include/eni/fixed_point.h).
 */
#include <stdio.h>
#include <string.h>
#include "eni/fixed_point.h"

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

/* Every value and every shift against the exact result, saturated. */
static void test_saturates_for_every_shift(void)
{
    static const q15_t values[] = { 0, 1, -1, 2, 3, -3, 100, 0x4000, -0x4000, Q15_MAX, Q15_MIN };
    for (size_t v = 0; v < sizeof(values) / sizeof(values[0]); v++) {
        for (int shift = 0; shift < 32; shift++) {
            int64_t want = (int64_t)values[v] * ((int64_t)1 << shift);
            if (want > Q15_MAX) want = Q15_MAX;
            if (want < Q15_MIN) want = Q15_MIN;
            q15_t got = eni_q15_shift_left(values[v], shift);
            CHECK(got == want, "%d << %d = %d, want %d", values[v], shift, got, (int)want);
        }
    }
    PASS("saturates_for_every_shift");
}

int main(void)
{
    printf("=== Q15 shift tests ===\n");
    test_saturates_for_every_shift();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
