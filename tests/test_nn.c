// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
#include <stdio.h>
#include <string.h>
#include <assert.h>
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

int main(void) {
    printf("=== ENI NN Tests ===\n");
    test_nn_load();
    test_nn_load_bad_magic();
    test_nn_load_rejects_oversized_layer();
    test_nn_load_rejects_negative_sizes();
    test_nn_forward_identity();
    test_nn_softmax_normalization();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
