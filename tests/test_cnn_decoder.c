// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the CNN intent decoder (common/nn/src/cnn_decoder.c).
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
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

/* The decoder holds about 40 KiB of buffers, so keep it off the stack. */
static eni_cnn_decoder_t dec;

/* One channel of 4 samples, default layers (8 filters, kernel 3, stride 1;
 * max pool 2/2): conv gives 2 outputs per filter, pooling 1. Filter 0 sums
 * its window, the rest are zero; class 0 reads filter 0's pooled value.
 * Input [1, 2, 3, 4]: conv [6, 9], pool 9, logits [9, 0], so class 0 with
 * confidence e^9 / (e^9 + 1). */
static void test_worked_example(void)
{
    CHECK(eni_cnn_decoder_init(&dec, 1, 4, 2) == 0, "init failed");
    for (int k = 0; k < 3; k++) dec.conv.weights[0][0][k] = 1.0f;
    dec.dense.weights[0][0] = 1.0f;

    const float in[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    CHECK(eni_cnn_decoder_forward(&dec, in) == 0, "forward failed");
    eni_cnn_intent_t it;
    CHECK(eni_cnn_decoder_get_intent(&dec, &it) == 0, "get_intent failed");
    float want = expf(9.0f) / (expf(9.0f) + 1.0f);
    CHECK(it.class_id == 0 && fabsf(it.confidence - want) < 1e-5f,
          "got class %u confidence %f, want class 0 confidence %f",
          it.class_id, (double)it.confidence, (double)want);
    PASS("worked_example");
}

/* A kernel wider than the padded input leaves the convolution no output
 * position, so forward() refuses it. The output length
 * (input_length + 2 * padding - kernel) / stride + 1 used to wrap in
 * uint32_t: with 2 samples and the default kernel 3 it came to 0, pooling
 * an empty window emitted its -1e30 starting value, and the dense layer
 * turned that into class 1 with confidence 1.0 -- an intent decoded from
 * no data. With stride 2 the wrap gave 256 conv outputs for 2 samples. */
static void test_kernel_wider_than_input_refused(void)
{
    const float in[2] = { 1.0f, 2.0f };

    CHECK(eni_cnn_decoder_init(&dec, 1, 2, 2) == 0, "init failed");
    dec.dense.weights[0][0] = 1.0f;
    CHECK(eni_cnn_decoder_forward(&dec, in) == -2,
          "2 samples, kernel 3: forward not refused (softmax [%g, %g])",
          (double)dec.softmax_out[0], (double)dec.softmax_out[1]);

    CHECK(eni_cnn_decoder_init(&dec, 1, 2, 2) == 0, "init failed");
    dec.conv.stride = 2;
    CHECK(eni_cnn_decoder_forward(&dec, in) == -2,
          "2 samples, kernel 3, stride 2: forward not refused");

    /* Padding 1 makes the kernel fit (2 conv outputs): still accepted. */
    CHECK(eni_cnn_decoder_init(&dec, 1, 2, 2) == 0, "init failed");
    dec.conv.padding = 1;
    CHECK(eni_cnn_decoder_forward(&dec, in) == 0,
          "2 samples, kernel 3, padding 1: forward refused");
    PASS("kernel_wider_than_input_refused");
}

int main(void)
{
    printf("=== CNN decoder tests ===\n");
    test_worked_example();
    test_kernel_wider_than_input_refused();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
