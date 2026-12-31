// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the ONNX loader (common/nn/src/onnx_loader.c) refuses a model that
 * is cut short, for example by an interrupted download.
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

static void build(pb_msg_t *m)
{
    static pb_msg_t graph, node, tensor;
    static const uint8_t weights[64] = { 0 };
    graph.len = node.len = tensor.len = 0;
    m->len = 0;
    pb_str(&node, 1, "x");
    pb_str(&node, 4, "Relu");
    pb_sub(&graph, 1, &node);
    pb_int(&tensor, 1, 16);
    pb_int(&tensor, 2, ENI_ONNX_DTYPE_FLOAT32);
    pb_bytes(&tensor, 9, weights, sizeof(weights));
    pb_sub(&graph, 5, &tensor);
    pb_int(m, 1, 8);        /* ir_version */
    pb_sub(m, 7, &graph);
}

static void test_truncated_file(void)
{
    static pb_msg_t m;
    build(&m);
    CHECK(eni_onnx_load_from_buffer(&model, m.data, m.len, NULL) == ENI_ONNX_OK, "whole model refused");
    CHECK(model.ir_version == 8 && model.num_layers == 1 && model.num_tensors == 1,
          "whole model: wrong contents");
    /* Cut anywhere inside the graph (it starts after ir_version, its tag and
     * its length byte). */
    for (uint32_t n = m.len - 1; n >= 4; n--) {
        eni_onnx_status_t st = eni_onnx_load_from_buffer(&model, m.data, n, NULL);
        CHECK(st == ENI_ONNX_ERR_FORMAT,
              "first %u of %u bytes: returned %d with ir_version %u and %u layers, want ENI_ONNX_ERR_FORMAT (%d)",
              n, m.len, (int)st, model.ir_version, model.num_layers, (int)ENI_ONNX_ERR_FORMAT);
        CHECK(eni_onnx_get_layer_count(&model) == 0, "a refused model reports layers");
    }
    PASS("truncated_file");
}

/* The same for a node or an initializer that runs past the end of the graph. */
static void test_truncated_entry(void)
{
    static const uint32_t fields[] = { 1, 5 };
    for (int i = 0; i < 2; i++) {
        static pb_msg_t m, graph;
        m.len = graph.len = 0;
        pb_str(&graph, fields[i], "0123456789");
        graph.len -= 4;
        pb_sub(&m, 7, &graph);
        eni_onnx_status_t st = eni_onnx_load_from_buffer(&model, m.data, m.len, NULL);
        CHECK(st == ENI_ONNX_ERR_FORMAT, "graph field %u cut short: returned %d", fields[i], (int)st);
    }
    PASS("truncated_entry");
}

int main(void)
{
    printf("=== ONNX truncation tests ===\n");
    test_truncated_file();
    test_truncated_entry();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
