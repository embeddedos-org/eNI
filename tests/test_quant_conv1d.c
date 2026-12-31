// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for eni_quant_conv1d() padding (common/nn/src/quantized.c).
 *
 * Padding is zero padding: a padded position holds the real value 0, which
 * quantises to the input's zero point, so it must add nothing to the
 * accumulator. It used to add (0 - zp_in) * w instead, i.e. it padded with the
 * real value -zp_in * scale, so every output whose window reached into the
 * padding was wrong whenever the input zero point was not 0.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/quantized.h"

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

/* Tensors are large (4 KiB of data each), so keep them off the stack. */
static eni_quant_tensor_t in_t, w_t, out_t;

static int8_t clamp8(int32_t v)
{
    return (int8_t)(v > 127 ? 127 : (v < -128 ? -128 : v));
}

/* Straightforward reference: only positions inside the input contribute. */
static int8_t ref_output(uint32_t co, uint32_t ow, uint32_t C_in, uint32_t W_in,
                         uint32_t K, uint32_t stride, uint32_t padding,
                         const eni_quant_params_t *op)
{
    int32_t acc = 0;
    for (uint32_t ci = 0; ci < C_in; ci++) {
        for (uint32_t k = 0; k < K; k++) {
            int32_t iw = (int32_t)(ow * stride + k) - (int32_t)padding;
            if (iw < 0 || (uint32_t)iw >= W_in) continue;
            int32_t a = (int32_t)in_t.data[ci * W_in + (uint32_t)iw] - in_t.params.zero_point;
            int32_t b = (int32_t)w_t.data[co * C_in * K + ci * K + k] - w_t.params.zero_point;
            acc += a * b;
        }
    }
    float combined = (in_t.params.scale * w_t.params.scale) / op->scale;
    float rounded = roundf((float)acc * combined);
    return clamp8((int32_t)rounded + op->zero_point);
}

static void setup(uint32_t C_in, uint32_t W_in, uint32_t C_out, uint32_t K,
                  float s_in, int32_t zp_in, float s_w, int32_t zp_w)
{
    memset(&in_t, 0, sizeof(in_t));
    memset(&w_t, 0, sizeof(w_t));
    memset(&out_t, 0, sizeof(out_t));
    in_t.num_dims = 2;
    in_t.shape[0] = C_in;
    in_t.shape[1] = W_in;
    in_t.size = C_in * W_in;
    in_t.params.scale = s_in;
    in_t.params.zero_point = zp_in;
    w_t.num_dims = 3;
    w_t.shape[0] = C_out;
    w_t.shape[1] = C_in;
    w_t.shape[2] = K;
    w_t.size = C_out * C_in * K;
    w_t.params.scale = s_w;
    w_t.params.zero_point = zp_w;
}

/* Real input [1, 2, 3] at scale 0.5 / zero point 20, kernel [1, 1, 1],
 * padding 1: a zero-padded moving sum is [3, 6, 5], i.e. [6, 12, 10] at an
 * output scale of 0.5. */
static void test_worked_example(void)
{
    setup(1, 3, 1, 3, 0.5f, 20, 1.0f, 0);
    in_t.data[0] = 22; in_t.data[1] = 24; in_t.data[2] = 26;
    w_t.data[0] = 1; w_t.data[1] = 1; w_t.data[2] = 1;
    eni_quant_params_t op = { 0.5f, 0, false };

    CHECK(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 1, &op) == 0, "conv1d refused a valid call");
    CHECK(out_t.size == 3, "size %u, want 3", out_t.size);
    CHECK(out_t.data[0] == 6 && out_t.data[1] == 12 && out_t.data[2] == 10,
          "worked example: got [%d, %d, %d], want [6, 12, 10]",
          out_t.data[0], out_t.data[1], out_t.data[2]);
    PASS("worked_example_padding_is_zero");
}

/* With no padding nothing changes, whatever the zero point. */
static void test_no_padding_unchanged(void)
{
    setup(1, 3, 1, 3, 0.5f, 20, 1.0f, 0);
    in_t.data[0] = 22; in_t.data[1] = 24; in_t.data[2] = 26;
    w_t.data[0] = 1; w_t.data[1] = 1; w_t.data[2] = 1;
    eni_quant_params_t op = { 0.5f, 0, false };

    CHECK(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == 0, "conv1d refused a valid call");
    CHECK(out_t.size == 1 && out_t.data[0] == 12, "no padding: got %d, want 12", out_t.data[0]);
    PASS("no_padding_unchanged");
}

/* A kernel wider than the padded input has no valid output position, so the
 * call is refused. W_out = (W_in + 2 * padding - K) / stride + 1 used to
 * wrap in uint32_t: W_in 2, K 3, stride 1 gave W_out 0 and success with an
 * empty output; W_in 1, K 3, stride 2 gave W_out 2^31, and with 2 output
 * channels C_out * W_out wrapped to 0, passed the size check and the loop
 * wrote far past output->data. */
static void test_kernel_wider_than_input_refused(void)
{
    eni_quant_params_t op = { 1.0f, 0, false };

    setup(1, 2, 1, 3, 1.0f, 0, 1.0f, 0);
    CHECK(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == -2,
          "W_in 2, K 3, stride 1: not refused (size %u)", out_t.size);

    setup(1, 1, 2, 3, 1.0f, 0, 1.0f, 0);
    CHECK(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 2, 0, &op) == -2,
          "W_in 1, K 3, stride 2, C_out 2: not refused");

    /* Padding that makes the kernel fit is still accepted. */
    setup(1, 1, 1, 3, 1.0f, 0, 1.0f, 0);
    CHECK(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 1, &op) == 0 && out_t.size == 1,
          "W_in 1, K 3, padding 1: refused or size %u, want 1", out_t.size);
    PASS("kernel_wider_than_input_refused");
}

/* Neither operator takes the per-channel scale table, so a weight that needs
 * one is refused. It used to be computed with the single params.scale. */
static void test_per_channel_weight_refused(void)
{
    eni_quant_params_t op = { 1.0f, 0, false };

    setup(1, 1, 2, 1, 1.0f, 0, 1.0f, 0);
    w_t.params.per_channel = true;
    int rc = eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op);
    CHECK(rc == -2, "conv1d with a per-channel weight returned %d, want -2", rc);

    in_t.num_dims = 1;
    in_t.shape[0] = 1;
    in_t.size = 1;
    w_t.num_dims = 2;
    w_t.shape[0] = 2;
    w_t.shape[1] = 1;
    rc = eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op);
    CHECK(rc == -2, "linear with a per-channel weight returned %d, want -2", rc);
    w_t.params.per_channel = false;
    CHECK(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == 0, "per-tensor weight refused");
    PASS("per_channel_weight_refused");
}

/* xorshift32, so every run sees the same cases. */
static uint32_t next_u32(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static int32_t rand_range(uint32_t *s, int32_t lo, int32_t hi)
{
    return lo + (int32_t)(next_u32(s) % (uint32_t)(hi - lo + 1));
}

/* Random shapes, strides, paddings and zero points (zero included), compared
 * output by output with the reference. */
static void test_random_against_reference(void)
{
    for (uint32_t seed = 1; seed <= 500; seed++) {
        uint32_t s = seed * 2654435761u;
        uint32_t C_in = (uint32_t)rand_range(&s, 1, 4);
        uint32_t C_out = (uint32_t)rand_range(&s, 1, 4);
        uint32_t W_in = (uint32_t)rand_range(&s, 5, 24);
        uint32_t padding = (uint32_t)rand_range(&s, 0, 3);
        uint32_t K = (uint32_t)rand_range(&s, 1, 5);
        uint32_t stride = (uint32_t)rand_range(&s, 1, 3);
        int32_t zp_in = (seed % 5 == 0) ? 0 : rand_range(&s, -60, 60);
        int32_t zp_w = rand_range(&s, -3, 3);
        setup(C_in, W_in, C_out, K, 0.05f, zp_in, 0.02f, zp_w);
        for (uint32_t i = 0; i < in_t.size; i++) in_t.data[i] = (int8_t)rand_range(&s, -128, 127);
        for (uint32_t i = 0; i < w_t.size; i++) w_t.data[i] = (int8_t)rand_range(&s, -20, 20);
        eni_quant_params_t op = { 0.1f, rand_range(&s, -10, 10), false };

        CHECK(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, stride, padding, &op) == 0,
              "seed %u: conv1d refused a valid call", seed);
        uint32_t W_out = (W_in + 2 * padding - K) / stride + 1;
        CHECK(out_t.size == C_out * W_out, "seed %u: size %u, want %u", seed, out_t.size, C_out * W_out);
        for (uint32_t co = 0; co < C_out; co++) {
            for (uint32_t ow = 0; ow < W_out; ow++) {
                int8_t want = ref_output(co, ow, C_in, W_in, K, stride, padding, &op);
                int8_t got = out_t.data[co * W_out + ow];
                CHECK(got == want,
                      "seed %u (C_in %u W_in %u K %u stride %u padding %u zp_in %d): out[%u][%u] = %d, want %d",
                      seed, C_in, W_in, K, stride, padding, zp_in, co, ow, got, want);
            }
        }
    }
    PASS("random_against_reference_500_seeds");
}

int main(void)
{
    printf("=== quantised conv1d padding tests ===\n");
    test_worked_example();
    test_no_padding_unchanged();
    test_kernel_wider_than_input_refused();
    test_per_channel_weight_refused();
    test_random_against_reference();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
