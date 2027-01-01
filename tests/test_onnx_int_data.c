// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the ONNX loader (common/nn/src/onnx_loader.c) decodes integer
 * initializers that are stored as varints rather than as raw_data.
 */
#include <stdio.h>
#include <string.h>
#include "eni/onnx_loader.h"
#include "onnx_writer.h"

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

/* The parsed model holds an 8 KiB raw-data buffer, so keep it off the stack. */
static eni_onnx_model_t model;

/* Wrap graph in a ModelProto (field 7) and load it. */
static eni_onnx_status_t load_graph(const pb_msg_t *graph)
{
    static pb_msg_t m;
    m.len = 0;
    pb_sub(&m, 7, graph);
    return eni_onnx_load_from_buffer(&model, m.data, m.len, NULL);
}

/* One tensor with vals packed in the given field; returns its descriptor. */
static const eni_onnx_tensor_t *load_ints(uint32_t field, uint32_t dtype,
                                          const int64_t *vals, uint32_t n)
{
    static pb_msg_t graph, tensor, packed;
    graph.len = tensor.len = packed.len = 0;
    for (uint32_t i = 0; i < n; i++) pb_varint(&packed, (uint64_t)vals[i]);
    pb_int(&tensor, 1, n);
    pb_int(&tensor, 2, dtype);
    pb_sub(&tensor, field, &packed);
    pb_str(&tensor, 8, "t");
    pb_sub(&graph, 5, &tensor);
    if (load_graph(&graph) != ENI_ONNX_OK || model.num_tensors != 1) return NULL;
    return &model.tensors[0];
}

static void test_int32(void)
{
    static const int64_t vals[] = { 1, 300, -2 };
    int32_t got[3] = { 0 };
    const eni_onnx_tensor_t *t = load_ints(5, ENI_ONNX_DTYPE_INT32, vals, 3);
    CHECK(t, "int32: load failed");
    CHECK(t->data_size == sizeof(got), "int32: 3 values take %u bytes, want 12", t->data_size);
    memcpy(got, model.raw_data + t->data_offset, sizeof(got));
    CHECK(got[0] == 1 && got[1] == 300 && got[2] == -2, "int32: %d %d %d, want 1 300 -2",
          (int)got[0], (int)got[1], (int)got[2]);
    CHECK(strcmp(t->name, "t") == 0, "int32: the field after the data was not read");
    PASS("int32");
}

/* INT8 weights are stored in int32_data, one varint per value. */
static void test_int8(void)
{
    static const int64_t vals[] = { 127, -128, -1, 5 };
    const eni_onnx_tensor_t *t = load_ints(5, ENI_ONNX_DTYPE_INT8, vals, 4);
    CHECK(t, "int8: load failed");
    CHECK(t->data_size == 4, "int8: 4 values take %u bytes, want 4", t->data_size);
    int8_t got[4];
    memcpy(got, model.raw_data + t->data_offset, sizeof(got));
    CHECK(got[0] == 127 && got[1] == -128 && got[2] == -1 && got[3] == 5, "int8: wrong values");
    PASS("int8");
}

/* Shapes for Reshape and similar are int64_data. */
static void test_int64(void)
{
    static const int64_t vals[] = { -1, 128 };
    int64_t got[2] = { 0 };
    const eni_onnx_tensor_t *t = load_ints(7, ENI_ONNX_DTYPE_INT64, vals, 2);
    CHECK(t, "int64: load failed");
    CHECK(t->data_size == sizeof(got), "int64: 2 values take %u bytes, want 16", t->data_size);
    memcpy(got, model.raw_data + t->data_offset, sizeof(got));
    CHECK(got[0] == -1 && got[1] == 128, "int64: %lld %lld, want -1 128",
          (long long)got[0], (long long)got[1]);
    PASS("int64");
}

int main(void)
{
    printf("=== ONNX integer initializer tests ===\n");
    test_int32();
    test_int8();
    test_int64();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
