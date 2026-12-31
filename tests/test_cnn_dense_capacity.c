// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the CNN decoder (common/nn/src/cnn_decoder.c) does not decode from
 * part of its features.
 */
#include <stdio.h>
#include <string.h>
#include "eni/cnn_decoder.h"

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

static eni_cnn_decoder_t dec;
static float input[ENI_CNN_MAX_SAMPLES];

/* With the default layers (8 filters, kernel 3, pool 2), 34 samples pool to
 * 16 per filter: 128 features, exactly what the dense layer holds. */
static void test_full_dense_layer_accepted(void)
{
    CHECK(eni_cnn_decoder_init(&dec, 1, 34, 2) == 0, "init failed");
    int rc = eni_cnn_decoder_forward(&dec, input);
    CHECK(rc == 0, "34 samples: forward returned %d, want 0", rc);
    CHECK(dec.dense.in_features == 128, "34 samples: %u features, want 128",
          dec.dense.in_features);
    PASS("full_dense_layer_accepted");
}

/* 256 samples pool to 127 per filter: 1016 features. The dense layer took
 * the first 128 of them, so filters 2 to 7 had no influence on the class. */
static void test_too_many_features_refused(void)
{
    CHECK(eni_cnn_decoder_init(&dec, 1, 256, 2) == 0, "init failed");
    int rc = eni_cnn_decoder_forward(&dec, input);
    CHECK(rc == -2, "256 samples: forward returned %d with %u of 1016 features, want -2",
          rc, dec.dense.in_features);

    /* A wider pool makes the same input fit: (254 - 16) / 16 + 1 = 15. */
    dec.pool.kernel_size = 16;
    dec.pool.stride = 16;
    rc = eni_cnn_decoder_forward(&dec, input);
    CHECK(rc == 0 && dec.dense.in_features == 120,
          "256 samples, pool 16: forward returned %d with %u features, want 0 with 120",
          rc, dec.dense.in_features);
    PASS("too_many_features_refused");
}

int main(void)
{
    printf("=== CNN dense capacity tests ===\n");
    test_full_dense_layer_accepted();
    test_too_many_features_refused();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
