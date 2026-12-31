// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the INT8 kernels in common/nn/src/quantized.c that
 * tests/test_quant_conv1d.c does not reach: eni_quant_linear(),
 * eni_quant_quantize(), eni_quant_dequantize(), and the argument / shape
 * checks, bias and output metadata of eni_quant_conv1d().
 *
 * Not covered here, because open fix PRs change them:
 *  - values whose scaled accumulator or input lies beyond the int32 range
 *    (PR #164); every value below stays far inside it;
 *  - shapes that need more elements than a tensor's storage (PR #168): no
 *    weight or input below has more than ENI_QUANT_MAX_SIZE elements, and
 *    the eni_quant_linear M limit is not exercised;
 *  - weights with params.per_channel set (open PR #380); it is false
 *    throughout.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/quantized.h"

static int passed = 0;
static int failed = 0;

#define ASSERT(cond)                                                    \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            failed++;                                                   \
            return;                                                     \
        }                                                               \
    } while (0)
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

/* Tensors hold 4 KiB of data each: keep them static. */
static eni_quant_tensor_t in_t, w_t, out_t;
static float fbuf[ENI_QUANT_MAX_SIZE + 1];

static void reset_tensors(void)
{
    memset(&in_t, 0, sizeof(in_t));
    memset(&w_t, 0, sizeof(w_t));
    memset(&out_t, 0, sizeof(out_t));
}

/* input: a vector of K elements; weight: [M][K]. */
static void setup_linear(uint32_t K, float s_in, int32_t zp_in,
                         uint32_t M, float s_w, int32_t zp_w)
{
    reset_tensors();
    in_t.num_dims = 1;
    in_t.shape[0] = K;
    in_t.size = K;
    in_t.params.scale = s_in;
    in_t.params.zero_point = zp_in;
    w_t.num_dims = 2;
    w_t.shape[0] = M;
    w_t.shape[1] = K;
    w_t.size = M * K;
    w_t.params.scale = s_w;
    w_t.params.zero_point = zp_w;
}

/* input: [C_in][W_in]; weight: [C_out][C_in][K]. */
static void setup_conv(uint32_t C_in, uint32_t W_in, uint32_t C_out, uint32_t K)
{
    reset_tensors();
    in_t.num_dims = 2;
    in_t.shape[0] = C_in;
    in_t.shape[1] = W_in;
    in_t.size = C_in * W_in;
    in_t.params.scale = 1.0f;
    w_t.num_dims = 3;
    w_t.shape[0] = C_out;
    w_t.shape[1] = C_in;
    w_t.shape[2] = K;
    w_t.size = C_out * C_in * K;
    w_t.params.scale = 1.0f;
}

/* ---- eni_quant_linear ---------------------------------------------------- */

static void test_linear_arguments(void)
{
    eni_quant_params_t op = { 1.0f, 0, false };

    setup_linear(3, 1.0f, 0, 2, 1.0f, 0);
    ASSERT(eni_quant_linear(NULL, &w_t, NULL, &out_t, &op) == -1);
    ASSERT(eni_quant_linear(&in_t, NULL, NULL, &out_t, &op) == -1);
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, NULL, &op) == -1);
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, NULL) == -1);

    w_t.num_dims = 1;
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == -2);
    w_t.num_dims = 2;
    w_t.shape[1] = 4; /* K mismatch */
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == -2);
    w_t.shape[1] = 2;
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == -2);
    w_t.shape[1] = 3;

    op.scale = 0.0f;
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == -2);
    op.scale = 1e-13f;
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == -2);
    op.scale = -1.0f;
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == -2);
    ASSERT(out_t.size == 0); /* nothing written on refusal */

    op.scale = 1e-6f;
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == 0);
    PASS("linear_arguments");
}

/* Input data [11, 12, 13] with zp 10 -> [1, 2, 3]; weight zp -2, data
 * [[2, -2, -6], [-1, -1, -1]] -> [[4, 0, -4], [1, 1, 1]].
 * acc = [4 - 12, 1 + 2 + 3] = [-8, 6]; bias [3, -1] -> [-5, 5].
 * Combined scale 0.5 * 0.25 / 0.125 = 1, output zp 4 -> [-1, 9]. */
static void test_linear_worked_example(void)
{
    const int32_t bias[2] = { 3, -1 };
    eni_quant_params_t op = { 0.125f, 4, false };

    setup_linear(3, 0.5f, 10, 2, 0.25f, -2);
    in_t.data[0] = 11; in_t.data[1] = 12; in_t.data[2] = 13;
    w_t.data[0] = 2;  w_t.data[1] = -2; w_t.data[2] = -6;
    w_t.data[3] = -1; w_t.data[4] = -1; w_t.data[5] = -1;

    ASSERT(eni_quant_linear(&in_t, &w_t, bias, &out_t, &op) == 0);
    ASSERT(out_t.data[0] == -1 && out_t.data[1] == 9);
    ASSERT(out_t.num_dims == 1 && out_t.shape[0] == 2 && out_t.size == 2);
    ASSERT(out_t.params.scale == 0.125f && out_t.params.zero_point == 4);

    /* without bias: [-8, 6] + 4 */
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == 0);
    ASSERT(out_t.data[0] == -4 && out_t.data[1] == 10);

    /* output scale 0.25 halves the result: [-4, 3] + 4 */
    op.scale = 0.25f;
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == 0);
    ASSERT(out_t.data[0] == 0 && out_t.data[1] == 7);
    PASS("linear_worked_example");
}

/* Halves round away from zero (roundf), then the output zero point is
 * added. One input, one output, combined scale 0.5. */
static void test_linear_rounding(void)
{
    static const struct { int8_t x; int8_t want; } cases[] = {
        { 1, 1 }, { 3, 2 }, { -1, -1 }, { -3, -2 }, { 2, 1 }, { 0, 0 },
    };
    eni_quant_params_t op = { 2.0f, 0, false };

    for (uint32_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        setup_linear(1, 1.0f, 0, 1, 1.0f, 0);
        in_t.data[0] = cases[i].x;
        w_t.data[0] = 1;
        ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == 0);
        ASSERT(out_t.data[0] == cases[i].want);
    }
    PASS("linear_rounding");
}

/* Results outside [-128, 127] clamp; the limits themselves pass. */
static void test_linear_clamps_to_int8(void)
{
    static const struct { int8_t x; int8_t w; int32_t zp; int8_t want; } cases[] = {
        { 100, 100, 0, 127 },   /* 10000 */
        { 100, -100, 0, -128 }, /* -10000 */
        { 127, 1, 0, 127 },
        { -128, 1, 0, -128 },
        { 127, 1, 1, 127 },     /* 128 */
        { -128, 1, -1, -128 },  /* -129 */
        { 126, 1, 1, 127 },
        { -127, 1, -1, -128 },
    };

    for (uint32_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        eni_quant_params_t op = { 1.0f, cases[i].zp, false };
        setup_linear(1, 1.0f, 0, 1, 1.0f, 0);
        in_t.data[0] = cases[i].x;
        w_t.data[0] = cases[i].w;
        ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == 0);
        ASSERT(out_t.data[0] == cases[i].want);
    }
    PASS("linear_clamps_to_int8");
}

/* Each output row reads its own K weights: identity-like weights pick
 * single inputs. K = 4, M = 4, weight[m][k] = (m == k). */
static void test_linear_row_layout(void)
{
    eni_quant_params_t op = { 1.0f, 0, false };

    setup_linear(4, 1.0f, 0, 4, 1.0f, 0);
    for (int k = 0; k < 4; k++) in_t.data[k] = (int8_t)(10 * (k + 1));
    for (int m = 0; m < 4; m++) w_t.data[m * 4 + (3 - m)] = 1; /* reversal */
    ASSERT(eni_quant_linear(&in_t, &w_t, NULL, &out_t, &op) == 0);
    ASSERT(out_t.data[0] == 40 && out_t.data[1] == 30);
    ASSERT(out_t.data[2] == 20 && out_t.data[3] == 10);
    PASS("linear_row_layout");
}

/* ---- eni_quant_quantize / eni_quant_dequantize --------------------------- */

static void test_quantize(void)
{
    const float x[7] = { 0.0f, 1.0f, -1.0f, 0.25f, -0.25f, 100.0f, -100.0f };
    /* q = round(x / 0.5) + 3, clamped */
    const int8_t want[7] = { 3, 5, 1, 4, 2, 127, -128 };
    eni_quant_params_t p = { 0.5f, 3, false };

    reset_tensors();
    ASSERT(eni_quant_quantize(NULL, 1, &out_t, &p) == -1);
    ASSERT(eni_quant_quantize(x, 1, NULL, &p) == -1);
    ASSERT(eni_quant_quantize(x, 1, &out_t, NULL) == -1);

    ASSERT(eni_quant_quantize(x, 7, &out_t, &p) == 0);
    for (int i = 0; i < 7; i++) ASSERT(out_t.data[i] == want[i]);
    ASSERT(out_t.num_dims == 1 && out_t.shape[0] == 7 && out_t.size == 7);
    ASSERT(out_t.params.scale == 0.5f && out_t.params.zero_point == 3);

    ASSERT(eni_quant_quantize(x, 0, &out_t, &p) == 0);
    ASSERT(out_t.size == 0 && out_t.shape[0] == 0);
    PASS("quantize");
}

static void test_quantize_limits(void)
{
    eni_quant_params_t p = { 1.0f, 0, false };

    reset_tensors();
    for (int i = 0; i <= ENI_QUANT_MAX_SIZE; i++) fbuf[i] = (float)(i % 7) - 3.0f;
    ASSERT(eni_quant_quantize(fbuf, ENI_QUANT_MAX_SIZE + 1, &out_t, &p) == -2);
    ASSERT(out_t.size == 0);
    ASSERT(eni_quant_quantize(fbuf, ENI_QUANT_MAX_SIZE, &out_t, &p) == 0);
    ASSERT(out_t.size == ENI_QUANT_MAX_SIZE);
    ASSERT(out_t.data[ENI_QUANT_MAX_SIZE - 1] == (int8_t)((ENI_QUANT_MAX_SIZE - 1) % 7 - 3));

    p.scale = 0.0f;
    ASSERT(eni_quant_quantize(fbuf, 1, &out_t, &p) == -2);
    p.scale = 1e-13f;
    ASSERT(eni_quant_quantize(fbuf, 1, &out_t, &p) == -2);
    p.scale = -0.5f;
    ASSERT(eni_quant_quantize(fbuf, 1, &out_t, &p) == -2);
    PASS("quantize_limits");
}

static void test_dequantize(void)
{
    float out[4] = { 9, 9, 9, 9 };

    reset_tensors();
    in_t.size = 3;
    in_t.data[0] = -128; in_t.data[1] = 5; in_t.data[2] = 127;
    in_t.params.scale = 0.5f;
    in_t.params.zero_point = 5;

    ASSERT(eni_quant_dequantize(NULL, out, 4) == -1);
    ASSERT(eni_quant_dequantize(&in_t, NULL, 4) == -1);
    ASSERT(eni_quant_dequantize(&in_t, out, 2) == -2);
    ASSERT(out[0] == 9.0f);

    ASSERT(eni_quant_dequantize(&in_t, out, 3) == 0);
    ASSERT(out[0] == -66.5f && out[1] == 0.0f && out[2] == 61.0f);
    ASSERT(out[3] == 9.0f); /* only size elements written */

    in_t.size = 0;
    ASSERT(eni_quant_dequantize(&in_t, out, 0) == 0);
    PASS("dequantize");
}

/* quantize then dequantize is within half a step for in-range values. */
static void test_round_trip(void)
{
    eni_quant_params_t p = { 0.1f, -7, false };
    float x[64], y[64];

    reset_tensors();
    for (int i = 0; i < 64; i++) x[i] = -12.0f + 0.37f * (float)i;
    ASSERT(eni_quant_quantize(x, 64, &out_t, &p) == 0);
    ASSERT(eni_quant_dequantize(&out_t, y, 64) == 0);
    for (int i = 0; i < 64; i++) ASSERT(fabsf(y[i] - x[i]) <= 0.05f + 1e-5f);
    PASS("round_trip");
}

/* ---- eni_quant_conv1d checks not in test_quant_conv1d.c ------------------ */

static void test_conv1d_arguments(void)
{
    eni_quant_params_t op = { 1.0f, 0, false };

    setup_conv(1, 4, 1, 2);
    ASSERT(eni_quant_conv1d(NULL, &w_t, NULL, &out_t, 1, 0, &op) == -1);
    ASSERT(eni_quant_conv1d(&in_t, NULL, NULL, &out_t, 1, 0, &op) == -1);
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, NULL, 1, 0, &op) == -1);
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, NULL) == -1);
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 0, 0, &op) == -2);

    in_t.num_dims = 1;
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == -2);
    in_t.num_dims = 2;
    w_t.num_dims = 2;
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == -2);
    w_t.num_dims = 3;
    w_t.shape[1] = 2; /* C_in mismatch */
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == -2);
    w_t.shape[1] = 1;

    op.scale = 1e-13f;
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == -2);
    op.scale = 0.0f;
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == -2);
    ASSERT(out_t.size == 0);
    op.scale = 1.0f;
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == 0);
    ASSERT(out_t.size == 3);
    PASS("conv1d_arguments");
}

/* Kernel, channel and output-size limits, each at and one past it. */
static void test_conv1d_shape_limits(void)
{
    eni_quant_params_t op = { 1.0f, 0, false };

    setup_conv(1, 20, 1, ENI_QUANT_MAX_KERNEL);
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == 0);
    ASSERT(out_t.size == 20 - ENI_QUANT_MAX_KERNEL + 1);
    setup_conv(1, 20, 1, ENI_QUANT_MAX_KERNEL + 1);
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == -2);

    setup_conv(1, 8, ENI_QUANT_MAX_CHANNELS, 1);
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == 0);
    ASSERT(out_t.size == ENI_QUANT_MAX_CHANNELS * 8);
    setup_conv(1, 8, ENI_QUANT_MAX_CHANNELS + 1, 1);
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == -2);

    /* C_out * W_out: 64 * 64 = 4096 fits, 64 * 65 does not */
    setup_conv(1, 64, 64, 1);
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == 0);
    ASSERT(out_t.size == ENI_QUANT_MAX_SIZE);
    setup_conv(1, 65, 64, 1);
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 1, 0, &op) == -2);
    /* the same input fits with stride 2: W_out = 33 */
    ASSERT(eni_quant_conv1d(&in_t, &w_t, NULL, &out_t, 2, 0, &op) == 0);
    ASSERT(out_t.shape[1] == 33);
    PASS("conv1d_shape_limits");
}

/* Bias is added per output channel before scaling; output metadata is
 * [C_out, W_out] with the caller's parameters. Two channels of kernel 1,
 * weights 1 and 2, input [1, 2, 3], bias [10, -10], output scale 0.5 /
 * zp 1: channel 0 = (x + 10) * 2 + 1 = [23, 25, 27],
 * channel 1 = (2x - 10) * 2 + 1 = [-15, -11, -7]. */
static void test_conv1d_bias_and_metadata(void)
{
    const int32_t bias[2] = { 10, -10 };
    eni_quant_params_t op = { 0.5f, 1, false };
    const int8_t want[6] = { 23, 25, 27, -15, -11, -7 };

    setup_conv(1, 3, 2, 1);
    in_t.data[0] = 1; in_t.data[1] = 2; in_t.data[2] = 3;
    w_t.data[0] = 1; w_t.data[1] = 2;
    ASSERT(eni_quant_conv1d(&in_t, &w_t, bias, &out_t, 1, 0, &op) == 0);
    for (int i = 0; i < 6; i++) ASSERT(out_t.data[i] == want[i]);
    ASSERT(out_t.num_dims == 2);
    ASSERT(out_t.shape[0] == 2 && out_t.shape[1] == 3 && out_t.size == 6);
    ASSERT(out_t.params.scale == 0.5f && out_t.params.zero_point == 1);
    PASS("conv1d_bias_and_metadata");
}

/* ---- integration --------------------------------------------------------- */

/* Float vector -> quantize -> linear -> dequantize, against the float
 * product. x = [0.5, -1, 2], W = [[1, 0.5, -0.25], [-2, 1, 1]],
 * y = [-0.5, 0]. Steps of 1/16 represent every value exactly. */
static void test_float_pipeline(void)
{
    const float x[3] = { 0.5f, -1.0f, 2.0f };
    const float w[6] = { 1.0f, 0.5f, -0.25f, -2.0f, 1.0f, 1.0f };
    const float want[2] = { -0.5f, 0.0f };
    eni_quant_params_t pin = { 1.0f / 16.0f, 0, false };
    eni_quant_params_t pw = { 1.0f / 16.0f, 0, false };
    eni_quant_params_t pout = { 1.0f / 16.0f, -3, false };
    static eni_quant_tensor_t qw;
    float y[2];

    reset_tensors();
    ASSERT(eni_quant_quantize(x, 3, &in_t, &pin) == 0);
    ASSERT(eni_quant_quantize(w, 6, &qw, &pw) == 0);
    qw.num_dims = 2;
    qw.shape[0] = 2;
    qw.shape[1] = 3;
    ASSERT(eni_quant_linear(&in_t, &qw, NULL, &out_t, &pout) == 0);
    ASSERT(eni_quant_dequantize(&out_t, y, 2) == 0);
    ASSERT(y[0] == want[0] && y[1] == want[1]);
    PASS("float_pipeline");
}

int main(void)
{
    printf("=== quantised kernel tests ===\n");
    test_linear_arguments();
    test_linear_worked_example();
    test_linear_rounding();
    test_linear_clamps_to_int8();
    test_linear_row_layout();
    test_quantize();
    test_quantize_limits();
    test_dequantize();
    test_round_trip();
    test_conv1d_arguments();
    test_conv1d_shape_limits();
    test_conv1d_bias_and_metadata();
    test_float_pipeline();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
