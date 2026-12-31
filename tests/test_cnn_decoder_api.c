// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the CNN intent decoder (common/nn/src/cnn_decoder.c):
 * argument checks, default layers, the conv / ReLU / pool / flatten /
 * dense / softmax stages checked against hand-worked values, and intent
 * selection.
 *
 * Not covered here, because open fix PRs change them:
 *  - a kernel wider than the padded input (PR #178);
 *  - a pooled output of more than ENI_CNN_MAX_DENSE features (PR #340).
 * Every forward pass below keeps filters x pooled length <= 128 and the
 * kernel no wider than the padded input.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/cnn_decoder.h"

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

static int near(float a, float b) { return fabsf(a - b) < 1e-5f; }

/* The decoder holds about 70 KiB of weights and buffers: keep it static. */
static eni_cnn_decoder_t dec;
static eni_cnn_decoder_t zeroed; /* never initialised */

static void test_init_rejects_bad_arguments(void)
{
    ASSERT(eni_cnn_decoder_init(NULL, 1, 4, 2) == -1);
    ASSERT(eni_cnn_decoder_init(&dec, 0, 4, 2) == -2);
    ASSERT(eni_cnn_decoder_init(&dec, ENI_CNN_MAX_CHANNELS + 1, 4, 2) == -2);
    ASSERT(eni_cnn_decoder_init(&dec, 1, 0, 2) == -2);
    ASSERT(eni_cnn_decoder_init(&dec, 1, ENI_CNN_MAX_SAMPLES + 1, 2) == -2);
    ASSERT(eni_cnn_decoder_init(&dec, 1, 4, 0) == -2);
    ASSERT(eni_cnn_decoder_init(&dec, 1, 4, ENI_CNN_MAX_CLASSES + 1) == -2);
    PASS("init_rejects_bad_arguments");
}

static void test_init_limits_and_defaults(void)
{
    ASSERT(eni_cnn_decoder_init(&dec, ENI_CNN_MAX_CHANNELS, 4, 2) == 0);
    ASSERT(eni_cnn_decoder_init(&dec, 1, ENI_CNN_MAX_SAMPLES, 2) == 0);
    ASSERT(eni_cnn_decoder_init(&dec, 1, 4, ENI_CNN_MAX_CLASSES) == 0);

    /* Leftovers from an earlier use are cleared. */
    dec.dense.bias[0] = 5.0f;
    dec.conv.weights[0][0][0] = 5.0f;
    ASSERT(eni_cnn_decoder_init(&dec, 3, 20, 4) == 0);
    ASSERT(dec.dense.bias[0] == 0.0f);
    ASSERT(dec.conv.weights[0][0][0] == 0.0f);

    ASSERT(dec.initialised);
    ASSERT(dec.input_channels == 3);
    ASSERT(dec.input_length == 20);
    ASSERT(dec.num_classes == 4);
    ASSERT(dec.conv.num_filters == 8);
    ASSERT(dec.conv.in_channels == 3);
    ASSERT(dec.conv.kernel_size == 3);
    ASSERT(dec.conv.stride == 1);
    ASSERT(dec.conv.padding == 0);
    ASSERT(dec.pool.type == ENI_CNN_POOL_MAX);
    ASSERT(dec.pool.kernel_size == 2);
    ASSERT(dec.pool.stride == 2);
    ASSERT(dec.dense.out_features == 4);
    PASS("init_limits_and_defaults");
}

static void test_forward_and_intent_errors(void)
{
    const float in[4] = { 0 };
    eni_cnn_intent_t it;

    ASSERT(eni_cnn_decoder_forward(NULL, in) == -1);
    ASSERT(eni_cnn_decoder_init(&dec, 1, 4, 2) == 0);
    ASSERT(eni_cnn_decoder_forward(&dec, NULL) == -1);
    ASSERT(eni_cnn_decoder_forward(&zeroed, in) == -3);

    ASSERT(eni_cnn_decoder_get_intent(NULL, &it) == -1);
    ASSERT(eni_cnn_decoder_get_intent(&dec, NULL) == -1);
    ASSERT(eni_cnn_decoder_get_intent(&zeroed, &it) == -3);
    PASS("forward_and_intent_errors");
}

/* All weights zero: every logit is its bias. Zero biases give a uniform
 * softmax and the tie goes to class 0. */
static void test_zero_weights_uniform(void)
{
    const float in[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    eni_cnn_intent_t it;

    ASSERT(eni_cnn_decoder_init(&dec, 1, 8, 4) == 0);
    ASSERT(eni_cnn_decoder_forward(&dec, in) == 0);
    for (int c = 0; c < 4; c++) ASSERT(near(dec.softmax_out[c], 0.25f));
    ASSERT(eni_cnn_decoder_get_intent(&dec, &it) == 0);
    ASSERT(it.class_id == 0);
    ASSERT(near(it.confidence, 0.25f));
    /* conv 6 outputs, pool 3 per filter, 8 filters */
    ASSERT(dec.dense.in_features == 24);
    PASS("zero_weights_uniform");
}

/* Bias-only logits [0, ln 3]: softmax [1/4, 3/4], class 1. */
static void test_bias_only_softmax(void)
{
    const float in[4] = { 0 };
    eni_cnn_intent_t it;

    ASSERT(eni_cnn_decoder_init(&dec, 1, 4, 2) == 0);
    dec.dense.bias[1] = logf(3.0f);
    ASSERT(eni_cnn_decoder_forward(&dec, in) == 0);
    ASSERT(near(dec.softmax_out[0], 0.25f));
    ASSERT(near(dec.softmax_out[1], 0.75f));
    ASSERT(eni_cnn_decoder_get_intent(&dec, &it) == 0);
    ASSERT(it.class_id == 1);
    ASSERT(near(it.confidence, 0.75f));
    PASS("bias_only_softmax");
}

/* One channel [1..6]; two filters, kernel 2, stride 2, padding 1:
 * conv length (6 + 2 - 2) / 2 + 1 = 4.
 *  filter 0, w [1, 1], b 0:  [x(-1)+1, 2+3, 4+5, 6+x(6)] = [1, 5, 9, 6]
 *  filter 1, w [-1, 0], b 2: [2, -2+2, -4+2, -6+2] -> ReLU [2, 0, 0, 0]
 * Max pool 2/2: [5, 9] and [2, 0]; flattened filter by filter [5, 9, 2, 0].
 * Dense: class 0 = 1*5 + 1*2 = 7, class 1 = 9 - 0.5 = 8.5. */
static void setup_worked_example(void)
{
    eni_cnn_decoder_init(&dec, 1, 6, 2);
    dec.conv.num_filters = 2;
    dec.conv.kernel_size = 2;
    dec.conv.stride = 2;
    dec.conv.padding = 1;
    dec.conv.weights[0][0][0] = 1.0f;
    dec.conv.weights[0][0][1] = 1.0f;
    dec.conv.weights[1][0][0] = -1.0f;
    dec.conv.weights[1][0][1] = 0.0f;
    dec.conv.bias[1] = 2.0f;
    dec.dense.weights[0][0] = 1.0f;
    dec.dense.weights[0][2] = 1.0f;
    dec.dense.weights[1][1] = 1.0f;
    dec.dense.bias[1] = -0.5f;
}

static void test_worked_example_max_pool(void)
{
    const float in[6] = { 1, 2, 3, 4, 5, 6 };
    const float conv0[4] = { 1, 5, 9, 6 };
    const float conv1[4] = { 2, 0, 0, 0 };
    const float flat[4] = { 5, 9, 2, 0 };
    eni_cnn_intent_t it;

    setup_worked_example();
    ASSERT(eni_cnn_decoder_forward(&dec, in) == 0);
    for (int i = 0; i < 4; i++) {
        ASSERT(near(dec.conv_out[0][i], conv0[i]));
        ASSERT(near(dec.conv_out[1][i], conv1[i]));
        ASSERT(near(dec.flat_buf[i], flat[i]));
    }
    ASSERT(dec.dense.in_features == 4);

    float e0 = expf(7.0f - 8.5f);
    ASSERT(near(dec.softmax_out[0], e0 / (e0 + 1.0f)));
    ASSERT(near(dec.softmax_out[1], 1.0f / (e0 + 1.0f)));
    ASSERT(eni_cnn_decoder_get_intent(&dec, &it) == 0);
    ASSERT(it.class_id == 1);
    ASSERT(near(it.confidence, 1.0f / (e0 + 1.0f)));
    PASS("worked_example_max_pool");
}

/* Same network, average pooling: [3, 7.5] and [1, 0]. Dense: class 0 =
 * 3 + 1 = 4, class 1 = 7.5 - 0.5 = 7. */
static void test_worked_example_avg_pool(void)
{
    const float in[6] = { 1, 2, 3, 4, 5, 6 };
    const float flat[4] = { 3, 7.5f, 1, 0 };

    setup_worked_example();
    dec.pool.type = ENI_CNN_POOL_AVG;
    ASSERT(eni_cnn_decoder_forward(&dec, in) == 0);
    for (int i = 0; i < 4; i++) ASSERT(near(dec.flat_buf[i], flat[i]));
    float e0 = expf(4.0f - 7.0f);
    ASSERT(near(dec.softmax_out[1], 1.0f / (e0 + 1.0f)));
    PASS("worked_example_avg_pool");
}

/* Two channels, row-major [channel][sample]: [1, 2, 3, 4] and
 * [10, 20, 30, 40]. One filter of kernel 1, weights 1 and 0.5:
 * [6, 12, 18, 24]. Pool kernel 4 with stride 0 uses stride = kernel: one
 * output, max 24 or mean 15. */
static void test_channels_and_pool_stride_default(void)
{
    const float in[8] = { 1, 2, 3, 4, 10, 20, 30, 40 };
    const float conv0[4] = { 6, 12, 18, 24 };

    ASSERT(eni_cnn_decoder_init(&dec, 2, 4, 2) == 0);
    dec.conv.num_filters = 1;
    dec.conv.kernel_size = 1;
    dec.conv.weights[0][0][0] = 1.0f;
    dec.conv.weights[0][1][0] = 0.5f;
    dec.pool.kernel_size = 4;
    dec.pool.stride = 0;
    ASSERT(eni_cnn_decoder_forward(&dec, in) == 0);
    for (int i = 0; i < 4; i++) ASSERT(near(dec.conv_out[0][i], conv0[i]));
    ASSERT(dec.dense.in_features == 1);
    ASSERT(near(dec.flat_buf[0], 24.0f));

    dec.pool.type = ENI_CNN_POOL_AVG;
    ASSERT(eni_cnn_decoder_forward(&dec, in) == 0);
    ASSERT(dec.dense.in_features == 1);
    ASSERT(near(dec.flat_buf[0], 15.0f));
    PASS("channels_and_pool_stride_default");
}

/* Conv stride 0 is treated as 1; pool kernel 0 as 2 (stride 0 -> 2). One
 * filter, kernel 1, weight 1: conv = input [3, 1, 4, 1, 5, 9], max pool
 * 2/2 -> [3, 4, 9]. */
static void test_zero_strides_use_defaults(void)
{
    const float in[6] = { 3, 1, 4, 1, 5, 9 };
    const float flat[3] = { 3, 4, 9 };

    ASSERT(eni_cnn_decoder_init(&dec, 1, 6, 2) == 0);
    dec.conv.num_filters = 1;
    dec.conv.kernel_size = 1;
    dec.conv.stride = 0;
    dec.conv.weights[0][0][0] = 1.0f;
    dec.pool.kernel_size = 0;
    dec.pool.stride = 0;
    ASSERT(eni_cnn_decoder_forward(&dec, in) == 0);
    ASSERT(dec.dense.in_features == 3);
    for (int i = 0; i < 3; i++) ASSERT(near(dec.flat_buf[i], flat[i]));
    PASS("zero_strides_use_defaults");
}

/* A conv output shorter than the pool kernel still gives one pooled value,
 * over the samples there are. Input 3 with kernel 3 -> conv length 1. */
static void test_pool_window_longer_than_input(void)
{
    const float in[3] = { 1, 2, 4 };

    ASSERT(eni_cnn_decoder_init(&dec, 1, 3, 2) == 0);
    dec.conv.num_filters = 1;
    for (int k = 0; k < 3; k++) dec.conv.weights[0][0][k] = 1.0f;
    ASSERT(eni_cnn_decoder_forward(&dec, in) == 0);
    ASSERT(near(dec.conv_out[0][0], 7.0f));
    ASSERT(dec.dense.in_features == 1);
    ASSERT(near(dec.flat_buf[0], 7.0f));

    dec.pool.type = ENI_CNN_POOL_AVG;
    ASSERT(eni_cnn_decoder_forward(&dec, in) == 0);
    ASSERT(near(dec.flat_buf[0], 7.0f));
    PASS("pool_window_longer_than_input");
}

/* Logits 1000 apart: no overflow, confidence 1 for the large one. */
static void test_softmax_large_logits(void)
{
    const float in[4] = { 0 };
    eni_cnn_intent_t it;

    ASSERT(eni_cnn_decoder_init(&dec, 1, 4, 3) == 0);
    dec.dense.bias[0] = -500.0f;
    dec.dense.bias[2] = 500.0f;
    ASSERT(eni_cnn_decoder_forward(&dec, in) == 0);
    for (int c = 0; c < 3; c++) ASSERT(!isnan(dec.softmax_out[c]));
    ASSERT(near(dec.softmax_out[2], 1.0f));
    ASSERT(dec.softmax_out[0] == 0.0f);
    ASSERT(eni_cnn_decoder_get_intent(&dec, &it) == 0);
    ASSERT(it.class_id == 2);
    ASSERT(near(it.confidence, 1.0f));
    PASS("softmax_large_logits");
}

/* Ties go to the lowest class; a later strictly larger class wins. */
static void test_intent_ties_and_last_class(void)
{
    eni_cnn_intent_t it;

    ASSERT(eni_cnn_decoder_init(&dec, 1, 4, 4) == 0);
    dec.softmax_out[0] = 0.1f;
    dec.softmax_out[1] = 0.4f;
    dec.softmax_out[2] = 0.4f;
    dec.softmax_out[3] = 0.1f;
    ASSERT(eni_cnn_decoder_get_intent(&dec, &it) == 0);
    ASSERT(it.class_id == 1);
    ASSERT(near(it.confidence, 0.4f));

    dec.softmax_out[3] = 0.5f;
    ASSERT(eni_cnn_decoder_get_intent(&dec, &it) == 0);
    ASSERT(it.class_id == 3);

    /* softmax_out beyond num_classes is not read. */
    ASSERT(eni_cnn_decoder_init(&dec, 1, 4, 2) == 0);
    dec.softmax_out[0] = 0.6f;
    dec.softmax_out[1] = 0.4f;
    dec.softmax_out[2] = 0.9f;
    ASSERT(eni_cnn_decoder_get_intent(&dec, &it) == 0);
    ASSERT(it.class_id == 0);
    PASS("intent_ties_and_last_class");
}

/* A second forward pass recomputes everything from the new input. */
static void test_forward_is_repeatable(void)
{
    const float a[6] = { 1, 2, 3, 4, 5, 6 };
    const float b[6] = { 6, 5, 4, 3, 2, 1 };
    float first[2];

    setup_worked_example();
    ASSERT(eni_cnn_decoder_forward(&dec, a) == 0);
    first[0] = dec.softmax_out[0];
    first[1] = dec.softmax_out[1];
    ASSERT(eni_cnn_decoder_forward(&dec, b) == 0);
    /* b: filter 0 conv [6, 9, 5, 1] -> pool [9, 5]; filter 1 [2, 0, 0, 0]
     * -> [2, 0]; class 0 = 9 + 2 = 11, class 1 = 5 - 0.5 = 4.5 */
    ASSERT(near(dec.flat_buf[0], 9.0f));
    ASSERT(near(dec.flat_buf[1], 5.0f));
    ASSERT(dec.softmax_out[0] > 0.99f);
    ASSERT(eni_cnn_decoder_forward(&dec, a) == 0);
    ASSERT(dec.softmax_out[0] == first[0]);
    ASSERT(dec.softmax_out[1] == first[1]);
    PASS("forward_is_repeatable");
}

int main(void)
{
    printf("=== CNN decoder API tests ===\n");
    test_init_rejects_bad_arguments();
    test_init_limits_and_defaults();
    test_forward_and_intent_errors();
    test_zero_weights_uniform();
    test_bias_only_softmax();
    test_worked_example_max_pool();
    test_worked_example_avg_pool();
    test_channels_and_pool_stride_default();
    test_zero_strides_use_defaults();
    test_pool_window_longer_than_input();
    test_softmax_large_logits();
    test_intent_ties_and_last_class();
    test_forward_is_repeatable();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
