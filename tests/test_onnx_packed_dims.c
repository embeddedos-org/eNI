// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the ONNX loader (common/nn/src/onnx_loader.c) reads tensor
 * dimensions in both encodings protobuf allows for a repeated integer.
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

/* The dimensions 300 x 2, one field per value and packed into one field. */
static void test_both_encodings(void)
{
    for (int packed = 0; packed < 2; packed++) {
        static pb_msg_t graph, tensor, dims;
        graph.len = tensor.len = dims.len = 0;
        if (packed) {
            pb_varint(&dims, 300);
            pb_varint(&dims, 2);
            pb_sub(&tensor, 1, &dims);
        } else {
            pb_int(&tensor, 1, 300);
            pb_int(&tensor, 1, 2);
        }
        pb_int(&tensor, 2, ENI_ONNX_DTYPE_FLOAT32);
        pb_str(&tensor, 8, "w");
        pb_sub(&graph, 5, &tensor);
        CHECK(load_graph(&graph) == ENI_ONNX_OK && model.num_tensors == 1, "load failed");

        const eni_onnx_tensor_t *t = &model.tensors[0];
        CHECK(t->num_dims == 2, "%s: %u dimensions, want 2",
              packed ? "packed" : "unpacked", t->num_dims);
        CHECK(t->dims[0] == 300 && t->dims[1] == 2, "%s: %u x %u, want 300 x 2",
              packed ? "packed" : "unpacked", t->dims[0], t->dims[1]);
        CHECK(strcmp(t->name, "w") == 0, "the field after the dimensions was not read");
    }
    PASS("both_encodings");
}

int main(void)
{
    printf("=== ONNX dimension tests ===\n");
    test_both_encodings();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
