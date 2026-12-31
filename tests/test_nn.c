// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdlib.h>
#include <math.h>
#include "eni/nn.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

/* Build a simple 2-input → 2-output dense network with known weights */
static void build_test_model(uint8_t *buf, size_t *len) {
    size_t off = 0;
    /* Header: magic, version, layer_count, input_size, output_size */
    uint32_t magic = ENI_NN_MAGIC;      memcpy(buf + off, &magic, 4); off += 4;
    uint32_t version = 1;                memcpy(buf + off, &version, 4); off += 4;
    uint32_t layers = 1;                 memcpy(buf + off, &layers, 4); off += 4;
    uint32_t input_sz = 2;               memcpy(buf + off, &input_sz, 4); off += 4;
    uint32_t output_sz = 2;              memcpy(buf + off, &output_sz, 4); off += 4;
    /* Layer: type=DENSE, act=SOFTMAX, in=2, out=2, kernel=0 */
    uint32_t type = ENI_NN_DENSE;        memcpy(buf + off, &type, 4); off += 4;
    uint32_t act = ENI_NN_SOFTMAX;       memcpy(buf + off, &act, 4); off += 4;
    uint32_t in2 = 2;                    memcpy(buf + off, &in2, 4); off += 4;
    uint32_t out2 = 2;                   memcpy(buf + off, &out2, 4); off += 4;
    uint32_t kern = 0;                   memcpy(buf + off, &kern, 4); off += 4;
    /* Weights: W[0][0]=1, W[0][1]=0, W[1][0]=0, W[1][1]=1 (identity) */
    float w[] = {1.0f, 0.0f, 0.0f, 1.0f};
    memcpy(buf + off, w, sizeof(w)); off += sizeof(w);
    /* Biases: b[0]=0, b[1]=0 */
    float b[] = {0.0f, 0.0f};
    memcpy(buf + off, b, sizeof(b)); off += sizeof(b);
    *len = off;
}

static void test_nn_load(void) {
    uint8_t buf[512];
    size_t len;
    build_test_model(buf, &len);
    eni_nn_model_t model;
    assert(eni_nn_load(&model, buf, len) == ENI_OK);
    assert(model.layer_count == 1);
    assert(model.input_size == 2);
    assert(model.output_size == 2);
    PASS("nn_load");
}

static void test_nn_load_bad_magic(void) {
    uint8_t buf[64] = {0};
    eni_nn_model_t model;
    assert(eni_nn_load(&model, buf, 64) == ENI_ERR_INVALID);
    PASS("nn_load_bad_magic");
}

/* Write a header plus one dense layer of in_sz -> out_sz, followed by
 * all-zero weights and biases for that layer. */
static size_t build_one_layer_model(uint8_t *buf, uint32_t in_sz, uint32_t out_sz) {
    size_t off = 0;
    uint32_t hdr[5] = { ENI_NN_MAGIC, 1, 1, 2, 2 };
    memcpy(buf + off, hdr, sizeof(hdr)); off += sizeof(hdr);
    uint32_t layer[5] = { ENI_NN_DENSE, ENI_NN_LINEAR, in_sz, out_sz, 0 };
    memcpy(buf + off, layer, sizeof(layer)); off += sizeof(layer);
    size_t nw = (size_t)in_sz * out_sz + out_sz;
    memset(buf + off, 0, nw * sizeof(float)); off += nw * sizeof(float);
    return off;
}

static void test_nn_load_rejects_oversized_layer(void) {
    /* eni_nn_forward() computes each layer into a float[ENI_NN_MAX_NEURONS]
     * stack buffer, so a layer wider than that must not load. */
    static uint8_t buf[8192];
    static eni_nn_model_t model;
    size_t len = build_one_layer_model(buf, 2, ENI_NN_MAX_NEURONS + 72);
    assert(eni_nn_load(&model, buf, len) == ENI_ERR_INVALID);

    len = build_one_layer_model(buf, ENI_NN_MAX_NEURONS + 1, 1);
    assert(eni_nn_load(&model, buf, len) == ENI_ERR_INVALID);

    /* A layer exactly ENI_NN_MAX_NEURONS wide still loads */
    len = build_one_layer_model(buf, 2, ENI_NN_MAX_NEURONS);
    assert(eni_nn_load(&model, buf, len) == ENI_OK);
    PASS("nn_load_rejects_oversized_layer");
}

static void test_nn_load_rejects_negative_sizes(void) {
    static uint8_t buf[512];
    static eni_nn_model_t model;
    /* Layer input_size -1: its weight offsets go negative */
    size_t len = build_one_layer_model(buf, 0, 2);
    uint32_t neg = 0xFFFFFFFFu;
    memcpy(buf + 20 + 8, &neg, 4);
    assert(eni_nn_load(&model, buf, len) == ENI_ERR_INVALID);

    /* Model input_size -1: forward would memcpy (size_t)-1 floats */
    build_test_model(buf, &len);
    memcpy(buf + 12, &neg, 4);
    assert(eni_nn_load(&model, buf, len) == ENI_ERR_INVALID);
    PASS("nn_load_rejects_negative_sizes");
}

static void test_nn_forward_identity(void) {
    uint8_t buf[512];
    size_t len;
    build_test_model(buf, &len);
    eni_nn_model_t model;
    eni_nn_load(&model, buf, len);
    float input[] = {2.0f, 1.0f};
    float output[2];
    assert(eni_nn_forward(&model, input, output, 2) == ENI_OK);
    /* Identity weights → softmax([2,1]) → output[0] > output[1] */
    assert(output[0] > output[1]);
    /* Softmax sums to ~1 */
    float sum = output[0] + output[1];
    assert(sum > 0.99f && sum < 1.01f);
    PASS("nn_forward_identity");
}

static void test_nn_softmax_normalization(void) {
    uint8_t buf[512];
    size_t len;
    build_test_model(buf, &len);
    eni_nn_model_t model;
    eni_nn_load(&model, buf, len);
    float input[] = {0.0f, 0.0f};
    float output[2];
    eni_nn_forward(&model, input, output, 2);
    /* Equal inputs → equal outputs ≈ 0.5 each */
    assert(fabsf(output[0] - 0.5f) < 0.01f);
    assert(fabsf(output[1] - 0.5f) < 0.01f);
    PASS("nn_softmax_normalization");
}

/* ---- Bounds, layer arithmetic and forward errors ----
 * test_nn_extended.c covers each activation once, NULL data, a truncated
 * header and softmax extremes. These pin the exact load limits, the
 * weight layout, forward numerics per layer type and forward's errors.
 * A CONV1D kernel wider than its input is left out (open PR #178 is about
 * kernel width). */

#define CHECK(cond) do { if (!(cond)) { \
    printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); exit(1); } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-5f)

typedef struct {
    uint32_t type, act, in, out, kernel;
} layer_spec_t;

/* Header + descriptors + the given weights (nw floats). Returns the length. */
static size_t build_model(uint8_t *buf, uint32_t in_sz, uint32_t out_sz,
                          const layer_spec_t *layers, uint32_t n_layers,
                          const float *w, size_t nw) {
    size_t off = 0;
    uint32_t hdr[5] = { ENI_NN_MAGIC, 1, n_layers, in_sz, out_sz };
    memcpy(buf, hdr, sizeof(hdr)); off += sizeof(hdr);
    for (uint32_t i = 0; i < n_layers; i++) {
        memcpy(buf + off, &layers[i], sizeof(layers[i])); off += sizeof(layers[i]);
    }
    if (nw) { memcpy(buf + off, w, nw * sizeof(float)); off += nw * sizeof(float); }
    return off;
}

static size_t weights_for(const layer_spec_t *layers, uint32_t n) {
    size_t nw = 0;
    for (uint32_t i = 0; i < n; i++) nw += (size_t)layers[i].in * layers[i].out + layers[i].out;
    return nw;
}

static uint8_t g_buf[ENI_NN_MAX_WEIGHTS * 4 + 4096];
static float g_w[ENI_NN_MAX_WEIGHTS + 1024];
static eni_nn_model_t g_model;

static void test_nn_load_null_model_and_short_header(void) {
    layer_spec_t l = { ENI_NN_DENSE, ENI_NN_LINEAR, 1, 1, 0 };
    float w[2] = { 1.0f, 0.0f };
    size_t len = build_model(g_buf, 1, 1, &l, 1, w, 2);
    CHECK(eni_nn_load(NULL, g_buf, len) == ENI_ERR_INVALID);
    CHECK(eni_nn_load(&g_model, g_buf, 19) == ENI_ERR_INVALID);
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_OK);
    /* The version field is not checked */
    uint32_t v = 99;
    memcpy(g_buf + 4, &v, 4);
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_OK);
    PASS("nn_load_null_model_and_short_header");
}

static void test_nn_load_layer_count_limit(void) {
    layer_spec_t l[ENI_NN_MAX_LAYERS + 1];
    for (int i = 0; i <= ENI_NN_MAX_LAYERS; i++) {
        layer_spec_t s = { ENI_NN_DENSE, ENI_NN_LINEAR, 1, 1, 0 };
        l[i] = s;
    }
    memset(g_w, 0, sizeof(g_w));
    size_t len = build_model(g_buf, 1, 1, l, ENI_NN_MAX_LAYERS, g_w,
                             weights_for(l, ENI_NN_MAX_LAYERS));
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_OK);
    CHECK(g_model.layer_count == ENI_NN_MAX_LAYERS);
    CHECK(g_model.weight_count == 2 * ENI_NN_MAX_LAYERS);

    len = build_model(g_buf, 1, 1, l, ENI_NN_MAX_LAYERS + 1, g_w,
                      weights_for(l, ENI_NN_MAX_LAYERS + 1));
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_ERR_INVALID);
    PASS("nn_load_layer_count_limit");
}

static void test_nn_load_model_size_limits(void) {
    layer_spec_t l = { ENI_NN_DENSE, ENI_NN_LINEAR, 1, 1, 0 };
    float w[2] = { 0 };
    size_t len = build_model(g_buf, ENI_NN_MAX_NEURONS, ENI_NN_MAX_NEURONS, &l, 1, w, 2);
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_OK);
    len = build_model(g_buf, ENI_NN_MAX_NEURONS + 1, 1, &l, 1, w, 2);
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_ERR_INVALID);
    len = build_model(g_buf, 1, ENI_NN_MAX_NEURONS + 1, &l, 1, w, 2);
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_ERR_INVALID);
    /* Model output_size -1 */
    len = build_model(g_buf, 1, 0xFFFFFFFFu, &l, 1, w, 2);
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_ERR_INVALID);
    /* Layer output_size -1 */
    layer_spec_t neg = { ENI_NN_DENSE, ENI_NN_LINEAR, 1, 0xFFFFFFFFu, 0 };
    len = build_model(g_buf, 1, 1, &neg, 1, w, 2);
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_ERR_INVALID);
    PASS("nn_load_model_size_limits");
}

static void test_nn_load_truncated_descriptor_and_weights(void) {
    layer_spec_t l[2] = { { ENI_NN_DENSE, ENI_NN_LINEAR, 2, 2, 0 },
                          { ENI_NN_DENSE, ENI_NN_LINEAR, 2, 1, 0 } };
    memset(g_w, 0, sizeof(g_w));
    size_t nw = weights_for(l, 2); /* 6 + 3 = 9 */
    size_t len = build_model(g_buf, 2, 1, l, 2, g_w, nw);
    CHECK(len == 20 + 2 * 20 + 9 * sizeof(float));
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_OK);
    /* Trailing bytes are ignored */
    CHECK(eni_nn_load(&g_model, g_buf, len + 7) == ENI_OK);
    /* One byte short of the weights */
    CHECK(eni_nn_load(&g_model, g_buf, len - 1) == ENI_ERR_INVALID);
    /* Second descriptor cut short */
    CHECK(eni_nn_load(&g_model, g_buf, 20 + 20 + 19) == ENI_ERR_INVALID);
    CHECK(eni_nn_load(&g_model, g_buf, 20 + 20 + 20) == ENI_ERR_INVALID);
    PASS("nn_load_truncated_descriptor_and_weights");
}

static void test_nn_load_weight_offsets(void) {
    layer_spec_t l[3] = { { ENI_NN_DENSE, ENI_NN_RELU, 2, 3, 0 },
                          { ENI_NN_DENSE, ENI_NN_LINEAR, 3, 1, 0 },
                          { ENI_NN_BATCHNORM, ENI_NN_LINEAR, 1, 1, 0 } };
    memset(g_w, 0, sizeof(g_w));
    size_t len = build_model(g_buf, 2, 1, l, 3, g_w, weights_for(l, 3));
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_OK);
    CHECK(g_model.layers[0].weight_offset == 0 && g_model.layers[0].bias_offset == 6);
    CHECK(g_model.layers[1].weight_offset == 9 && g_model.layers[1].bias_offset == 12);
    CHECK(g_model.layers[2].weight_offset == 13 && g_model.layers[2].bias_offset == 14);
    CHECK(g_model.weight_count == 15);
    CHECK(g_model.layers[0].type == ENI_NN_DENSE && g_model.layers[0].activation == ENI_NN_RELU);
    CHECK(g_model.layers[2].type == ENI_NN_BATCHNORM);
    PASS("nn_load_weight_offsets");
}

static void test_nn_load_weight_capacity(void) {
    /* 127 x 128 + 128 biases = 16384 = ENI_NN_MAX_WEIGHTS: fits exactly */
    layer_spec_t fit = { ENI_NN_DENSE, ENI_NN_LINEAR, 127, 128, 0 };
    memset(g_w, 0, sizeof(g_w));
    size_t len = build_model(g_buf, 127, 128, &fit, 1, g_w, weights_for(&fit, 1));
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_OK);
    CHECK(g_model.weight_count == ENI_NN_MAX_WEIGHTS);

    /* 128 x 128 + 128 = 16512: one layer too many weights */
    layer_spec_t big = { ENI_NN_DENSE, ENI_NN_LINEAR, 128, 128, 0 };
    len = build_model(g_buf, 128, 128, &big, 1, g_w, weights_for(&big, 1));
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_ERR_INVALID);
    PASS("nn_load_weight_capacity");
}

static void load_ok(const layer_spec_t *l, uint32_t n, uint32_t in_sz, uint32_t out_sz,
                    const float *w) {
    size_t len = build_model(g_buf, in_sz, out_sz, l, n, w, weights_for(l, n));
    CHECK(eni_nn_load(&g_model, g_buf, len) == ENI_OK);
}

static void test_nn_forward_dense_exact(void) {
    /* 2 -> 3, row-major W[o * in + i], then biases */
    layer_spec_t l = { ENI_NN_DENSE, ENI_NN_LINEAR, 2, 3, 0 };
    float w[] = { 1.0f, 2.0f,  -1.0f, 0.5f,  0.0f, 3.0f,   0.1f, 0.2f, -0.3f };
    load_ok(&l, 1, 2, 3, w);
    float in[2] = { 2.0f, -4.0f };
    float out[4] = { 0, 0, 0, 77.0f };
    CHECK(eni_nn_forward(&g_model, in, out, 4) == ENI_OK);
    CHECK(NEAR(out[0], 2.0f - 8.0f + 0.1f));
    CHECK(NEAR(out[1], -2.0f - 2.0f + 0.2f));
    CHECK(NEAR(out[2], -12.0f - 0.3f));
    CHECK(out[3] == 77.0f);                         /* past output_size: untouched */
    CHECK(in[0] == 2.0f && in[1] == -4.0f);         /* input unchanged */
    PASS("nn_forward_dense_exact");
}

static void test_nn_forward_two_layers(void) {
    /* 2 -> 2 ReLU -> 1 linear */
    layer_spec_t l[2] = { { ENI_NN_DENSE, ENI_NN_RELU, 2, 2, 0 },
                          { ENI_NN_DENSE, ENI_NN_LINEAR, 2, 1, 0 } };
    float w[] = { 1.0f, 0.0f,  0.0f, 1.0f,  0.0f, 0.0f,   /* identity, no bias */
                  2.0f, 3.0f,  1.0f };                    /* 2a + 3b + 1 */
    load_ok(l, 2, 2, 1, w);
    float in[2] = { 1.5f, -2.0f };
    float out[1];
    CHECK(eni_nn_forward(&g_model, in, out, 1) == ENI_OK);
    CHECK(NEAR(out[0], 2.0f * 1.5f + 3.0f * 0.0f + 1.0f)); /* -2 clipped by ReLU */
    PASS("nn_forward_two_layers");
}

static void test_nn_forward_activations_exact(void) {
    layer_spec_t l = { ENI_NN_DENSE, ENI_NN_SIGMOID, 1, 1, 0 };
    float w[] = { 1.0f, 0.0f };
    float in[1], out[1];

    load_ok(&l, 1, 1, 1, w);
    in[0] = 2.0f;
    CHECK(eni_nn_forward(&g_model, in, out, 1) == ENI_OK);
    CHECK(NEAR(out[0], 1.0f / (1.0f + expf(-2.0f))));

    l.act = ENI_NN_TANH;
    load_ok(&l, 1, 1, 1, w);
    in[0] = -0.5f;
    CHECK(eni_nn_forward(&g_model, in, out, 1) == ENI_OK);
    CHECK(NEAR(out[0], tanhf(-0.5f)));

    l.act = ENI_NN_RELU;
    load_ok(&l, 1, 1, 1, w);
    in[0] = 0.0f;
    CHECK(eni_nn_forward(&g_model, in, out, 1) == ENI_OK);
    CHECK(out[0] == 0.0f);
    in[0] = 3.25f;
    CHECK(eni_nn_forward(&g_model, in, out, 1) == ENI_OK);
    CHECK(out[0] == 3.25f);

    /* Softmax over 3 values: exp(x - max) / sum */
    layer_spec_t s = { ENI_NN_DENSE, ENI_NN_SOFTMAX, 3, 3, 0 };
    float ws[12] = { 1, 0, 0,  0, 1, 0,  0, 0, 1,  0, 0, 0 };
    load_ok(&s, 1, 3, 3, ws);
    float in3[3] = { 1.0f, 2.0f, 3.0f }, out3[3];
    CHECK(eni_nn_forward(&g_model, in3, out3, 3) == ENI_OK);
    float d = expf(-2.0f) + expf(-1.0f) + 1.0f;
    CHECK(NEAR(out3[0], expf(-2.0f) / d));
    CHECK(NEAR(out3[1], expf(-1.0f) / d));
    CHECK(NEAR(out3[2], 1.0f / d));
    PASS("nn_forward_activations_exact");
}

static void test_nn_forward_conv1d(void) {
    /* in 5, kernel 3 -> 3 positions; W[0..2] is the kernel, biases per output */
    layer_spec_t l = { ENI_NN_CONV1D, ENI_NN_LINEAR, 5, 3, 3 };
    float w[18] = { 1.0f, 0.0f, -1.0f };      /* 15 weights, then 3 biases */
    w[15] = 0.5f; w[16] = 0.0f; w[17] = -0.5f;
    load_ok(&l, 1, 5, 3, w);
    float in[5] = { 1.0f, 2.0f, 4.0f, 8.0f, 16.0f }, out[3];
    CHECK(eni_nn_forward(&g_model, in, out, 3) == ENI_OK);
    CHECK(NEAR(out[0], 1.0f - 4.0f + 0.5f));
    CHECK(NEAR(out[1], 2.0f - 8.0f));
    CHECK(NEAR(out[2], 4.0f - 16.0f - 0.5f));

    /* in 5, kernel 2 -> 4 positions, but output_size 3 keeps 3 */
    layer_spec_t c = { ENI_NN_CONV1D, ENI_NN_LINEAR, 5, 3, 2 };
    float wc[18] = { 1.0f, 1.0f };
    load_ok(&c, 1, 5, 3, wc);
    float out4[4] = { 0, 0, 0, 77.0f };
    CHECK(eni_nn_forward(&g_model, in, out4, 4) == ENI_OK);
    CHECK(NEAR(out4[0], 3.0f) && NEAR(out4[1], 6.0f) && NEAR(out4[2], 12.0f));
    CHECK(out4[3] == 77.0f);
    PASS("nn_forward_conv1d");
}

static void test_nn_forward_batchnorm(void) {
    /* dst[i] = src[i] * W[i] + bias[i] */
    layer_spec_t l = { ENI_NN_BATCHNORM, ENI_NN_LINEAR, 3, 3, 0 };
    float w[12] = { 2.0f, -1.0f, 0.5f };
    w[9] = 1.0f; w[10] = 0.0f; w[11] = -2.0f;
    load_ok(&l, 1, 3, 3, w);
    float in[3] = { 1.0f, 4.0f, 6.0f }, out[3];
    CHECK(eni_nn_forward(&g_model, in, out, 3) == ENI_OK);
    CHECK(NEAR(out[0], 3.0f) && NEAR(out[1], -4.0f) && NEAR(out[2], 1.0f));
    PASS("nn_forward_batchnorm");
}

static void test_nn_forward_errors(void) {
    layer_spec_t l = { ENI_NN_DENSE, ENI_NN_LINEAR, 2, 2, 0 };
    float w[6] = { 1, 0, 0, 1, 0, 0 };
    load_ok(&l, 1, 2, 2, w);
    float in[2] = { 1.0f, 2.0f };
    float out[2] = { 55.0f, 66.0f };

    CHECK(eni_nn_forward(NULL, in, out, 2) == ENI_ERR_INVALID);
    CHECK(eni_nn_forward(&g_model, NULL, out, 2) == ENI_ERR_INVALID);
    CHECK(eni_nn_forward(&g_model, in, NULL, 2) == ENI_ERR_INVALID);
    /* max_output below output_size: refused, output untouched */
    CHECK(eni_nn_forward(&g_model, in, out, 1) == ENI_ERR_INVALID);
    CHECK(eni_nn_forward(&g_model, in, out, 0) == ENI_ERR_INVALID);
    CHECK(out[0] == 55.0f && out[1] == 66.0f);
    /* exactly output_size is enough */
    CHECK(eni_nn_forward(&g_model, in, out, 2) == ENI_OK);
    CHECK(out[0] == 1.0f && out[1] == 2.0f);

    /* No layers */
    static eni_nn_model_t empty;
    memset(&empty, 0, sizeof(empty));
    empty.input_size = 2;
    empty.output_size = 2;
    CHECK(eni_nn_forward(&empty, in, out, 2) == ENI_ERR_INVALID);

    /* output_size 0 */
    layer_spec_t z = { ENI_NN_DENSE, ENI_NN_LINEAR, 2, 2, 0 };
    load_ok(&z, 1, 2, 0, w);
    out[0] = 55.0f;
    CHECK(eni_nn_forward(&g_model, in, out, 2) == ENI_ERR_INVALID);
    CHECK(out[0] == 55.0f);
    PASS("nn_forward_errors");
}

static void test_nn_forward_widest_layer(void) {
    /* ENI_NN_MAX_NEURONS in and out (with a 1-wide layer in between to
     * stay inside ENI_NN_MAX_WEIGHTS): 128 -> 1 -> 128 */
    layer_spec_t l[2] = { { ENI_NN_DENSE, ENI_NN_LINEAR, 128, 1, 0 },
                          { ENI_NN_DENSE, ENI_NN_LINEAR, 1, 128, 0 } };
    memset(g_w, 0, sizeof(g_w));
    for (int i = 0; i < 128; i++) g_w[i] = 1.0f;           /* sum of inputs */
    /* layer 1: weights at 129..256, biases at 257..384 */
    for (int o = 0; o < 128; o++) { g_w[129 + o] = (float)o; g_w[257 + o] = 1.0f; }
    load_ok(l, 2, 128, 128, g_w);
    static float in[128], out[128];
    for (int i = 0; i < 128; i++) in[i] = 0.5f;           /* sum 64 */
    CHECK(eni_nn_forward(&g_model, in, out, 128) == ENI_OK);
    CHECK(NEAR(out[0], 1.0f));
    CHECK(NEAR(out[1], 65.0f));
    CHECK(NEAR(out[127], 64.0f * 127.0f + 1.0f));
    PASS("nn_forward_widest_layer");
}

int main(void) {
    printf("=== ENI NN Tests ===\n");
    test_nn_load();
    test_nn_load_bad_magic();
    test_nn_load_rejects_oversized_layer();
    test_nn_load_rejects_negative_sizes();
    test_nn_forward_identity();
    test_nn_softmax_normalization();
    test_nn_load_null_model_and_short_header();
    test_nn_load_layer_count_limit();
    test_nn_load_model_size_limits();
    test_nn_load_truncated_descriptor_and_weights();
    test_nn_load_weight_offsets();
    test_nn_load_weight_capacity();
    test_nn_forward_dense_exact();
    test_nn_forward_two_layers();
    test_nn_forward_activations_exact();
    test_nn_forward_conv1d();
    test_nn_forward_batchnorm();
    test_nn_forward_errors();
    test_nn_forward_widest_layer();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
