// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the minimal ONNX protobuf parser (common/nn/src/onnx_loader.c).
 *
 * Models are written out byte by byte in protobuf wire format:
 * a tag byte is (field << 3) | wire_type, and a length-delimited field
 * (wire type 2) is followed by a varint length and that many bytes.
 */
#include <stdio.h>
#include <string.h>
#include "eni/onnx_loader.h"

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

/* The model holds an 8 KiB raw-data buffer, so keep it off the stack. */
static eni_onnx_model_t model;

/* ModelProto { graph (7) { node (1) { name (3), op_type (4) "Relu" } } } */
static void test_single_node(void)
{
    static const uint8_t buf[] = {
        0x3A, 0x0C,                         /* graph, 12 bytes */
        0x0A, 0x0A,                         /* node, 10 bytes */
        0x1A, 0x02, 'n', '0',               /* name "n0" */
        0x22, 0x04, 'R', 'e', 'l', 'u',     /* op_type "Relu" */
    };

    CHECK(eni_onnx_load_from_buffer(&model, buf, sizeof(buf), NULL) == ENI_ONNX_OK,
          "single node: load failed");
    CHECK(eni_onnx_get_layer_count(&model) == 1, "single node: %u layers, want 1",
          eni_onnx_get_layer_count(&model));
    const eni_onnx_layer_t *l = eni_onnx_get_layer(&model, 0);
    CHECK(l && strcmp(l->name, "n0") == 0 && l->op_type == ENI_ONNX_OP_RELU,
          "single node: wrong name or op");
    CHECK(eni_onnx_validate(&model) == ENI_ONNX_OK, "single node: validate failed");
    PASS("single_node");
}

/* Append a protobuf varint. */
static uint32_t put_varint(uint8_t *p, uint32_t v)
{
    uint32_t n = 0;
    while (v >= 0x80) {
        p[n++] = (uint8_t)(v | 0x80);
        v >>= 7;
    }
    p[n++] = (uint8_t)v;
    return n;
}

/* Build a model with one Relu node and one initializer per entry of
 * raw_sizes, each holding that many bytes of raw_data (field 9). */
static uint32_t build_model_with_initializers(uint8_t *out, const uint32_t *raw_sizes,
                                              uint32_t count)
{
    static uint8_t graph[20000];
    uint32_t g = 0;
    static const uint8_t node[] = { 0x0A, 0x06, 0x22, 0x04, 'R', 'e', 'l', 'u' };
    memcpy(graph, node, sizeof(node));
    g += sizeof(node);
    for (uint32_t t = 0; t < count; t++) {
        uint8_t hdr[8];
        uint32_t h = 0;
        hdr[h++] = 0x4A;                                /* raw_data */
        h += put_varint(hdr + h, raw_sizes[t]);
        graph[g++] = 0x2A;                              /* initializer */
        g += put_varint(graph + g, h + raw_sizes[t]);
        memcpy(graph + g, hdr, h);
        g += h;
        memset(graph + g, 0x5A, raw_sizes[t]);
        g += raw_sizes[t];
    }
    uint32_t n = 0;
    out[n++] = 0x3A;                                    /* graph */
    n += put_varint(out + n, g);
    memcpy(out + n, graph, g);
    return n + g;
}

/* Initializer data that does not fit in the model's
 * ENI_ONNX_MAX_TENSOR_SIZE (8192-byte) raw-data buffer is reported as
 * ENI_ONNX_ERR_TENSOR_SIZE. It used to be dropped: the tensor was recorded
 * with data_size 0 and the load returned ENI_ONNX_OK, so the model looked
 * valid with its weights missing. */
static void test_tensor_too_large_reported(void)
{
    static uint8_t buf[20000];
    uint32_t n;
    eni_onnx_status_t st;

    const uint32_t fits[] = { 4096, 4096 };             /* 8192 in all */
    n = build_model_with_initializers(buf, fits, 2);
    st = eni_onnx_load_from_buffer(&model, buf, n, NULL);
    CHECK(st == ENI_ONNX_OK, "2 x 4096 bytes: load returned %d, want ENI_ONNX_OK", (int)st);
    CHECK(model.num_tensors == 2 && model.tensors[1].data_size == 4096,
          "2 x 4096 bytes: tensors %u, second data_size %u", model.num_tensors,
          model.tensors[1].data_size);

    const uint32_t one_big[] = { 8193 };
    n = build_model_with_initializers(buf, one_big, 1);
    st = eni_onnx_load_from_buffer(&model, buf, n, NULL);
    CHECK(st == ENI_ONNX_ERR_TENSOR_SIZE,
          "1 x 8193 bytes: load returned %d, want ENI_ONNX_ERR_TENSOR_SIZE (%d)",
          (int)st, (int)ENI_ONNX_ERR_TENSOR_SIZE);

    const uint32_t two[] = { 5000, 5000 };              /* 10000 in all */
    n = build_model_with_initializers(buf, two, 2);
    st = eni_onnx_load_from_buffer(&model, buf, n, NULL);
    CHECK(st == ENI_ONNX_ERR_TENSOR_SIZE,
          "2 x 5000 bytes: load returned %d, want ENI_ONNX_ERR_TENSOR_SIZE (%d)",
          (int)st, (int)ENI_ONNX_ERR_TENSOR_SIZE);
    PASS("tensor_too_large_reported");
}

int main(void)
{
    printf("=== ONNX loader tests ===\n");
    test_single_node();
    test_tensor_too_large_reported();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
