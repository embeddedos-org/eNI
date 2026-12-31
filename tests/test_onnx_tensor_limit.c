// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the ONNX loader (common/nn/src/onnx_loader.c) reports a model with
 * more initializers than its tensor table holds.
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

#define TABLE_SIZE (ENI_ONNX_MAX_LAYERS * 2)

static eni_onnx_status_t load_initializers(uint32_t n)
{
    static pb_msg_t graph, tensor;
    graph.len = 0;
    for (uint32_t i = 0; i < n; i++) {
        tensor.len = 0;
        pb_int(&tensor, 2, ENI_ONNX_DTYPE_FLOAT32);
        pb_sub(&graph, 5, &tensor);
    }
    return load_graph(&graph);
}

static void test_limit(void)
{
    eni_onnx_status_t st = load_initializers(TABLE_SIZE);
    CHECK(st == ENI_ONNX_OK && model.num_tensors == TABLE_SIZE,
          "%d initializers: returned %d with %u tensors", TABLE_SIZE, (int)st, model.num_tensors);
    st = load_initializers(TABLE_SIZE + 1);
    CHECK(st == ENI_ONNX_ERR_TENSOR_SIZE,
          "%d initializers: returned %d with %u tensors, want ENI_ONNX_ERR_TENSOR_SIZE (%d)",
          TABLE_SIZE + 1, (int)st, model.num_tensors, (int)ENI_ONNX_ERR_TENSOR_SIZE);
    PASS("limit");
}

int main(void)
{
    printf("=== ONNX initializer limit tests ===\n");
    test_limit();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
