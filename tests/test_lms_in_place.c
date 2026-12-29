// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for eni_lms_filter_block() (common/dsp/src/adaptive_filter.c) when the
 * error signal is written over the desired signal.
 */
#include <stdio.h>
#include <string.h>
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

/* An LMS noise canceller keeps the error signal, so writing it over the
 * desired signal cleans the recording in place. output[] must be the same as
 * with separate buffers. */
static void test_error_over_desired(void)
{
    static eni_lms_filter_t a, b;
    float in[32], desired[32], inplace[32];
    float out_a[32], err_a[32], out_b[32];

    for (int i = 0; i < 32; i++) {
        in[i] = (float)((i * 7) % 5) - 2.0f;
        desired[i] = 0.5f * in[i] + 1.0f;
        inplace[i] = desired[i];
    }
    CHECK(eni_lms_init(&a, 4, 0.05f) == 0 && eni_lms_init(&b, 4, 0.05f) == 0, "init failed");
    CHECK(eni_lms_filter_block(&a, in, desired, out_a, err_a, 32) == 0, "separate buffers refused");
    CHECK(eni_lms_filter_block(&b, in, inplace, out_b, inplace, 32) == 0, "in place refused");

    CHECK(out_a[31] != 0.0f, "reference output is 0, the test shows nothing");
    for (int i = 0; i < 32; i++) {
        CHECK(inplace[i] == err_a[i], "error[%d] = %f in place, want %f", i,
              (double)inplace[i], (double)err_a[i]);
        CHECK(out_b[i] == out_a[i], "output[%d] = %f in place, want %f", i,
              (double)out_b[i], (double)out_a[i]);
    }
    PASS("error_over_desired");
}

int main(void)
{
    printf("=== LMS in-place tests ===\n");
    test_error_over_desired();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
