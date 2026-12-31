// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for eni_math_power_to_db() (common/math/include/eni/math_ops.h).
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

/* 10 log10(p) down to the floor of -120 dB, which is a power of 1e-12. */
static void test_decades(void)
{
    float power = 1.0f;
    for (int e = 0; e >= -11; e--) {
        float db = eni_math_power_to_db(power);
        CHECK(fabsf(db - 10.0f * (float)e) < 0.01f, "power 1e%d: %.2f dB, want %d", e,
              (double)db, 10 * e);
        power /= 10.0f;
    }
    PASS("decades");
}

static void test_floor(void)
{
    CHECK(eni_math_power_to_db(1e-13f) == -120.0f, "1e-13 is not at the floor");
    CHECK(eni_math_power_to_db(0.0f) == -120.0f, "0 is not at the floor");
    CHECK(eni_math_power_to_db(-1.0f) == -120.0f, "a negative power is not at the floor");
    PASS("floor");
}

int main(void)
{
    printf("=== decibel conversion tests ===\n");
    test_decades();
    test_floor();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
