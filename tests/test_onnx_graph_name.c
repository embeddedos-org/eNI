// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the ONNX loader (common/nn/src/onnx_loader.c) reports the name of
 * the graph.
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

static void test_graph_name_read(void)
{
    static pb_msg_t graph, node;
    pb_str(&node, 4, "Relu");
    pb_sub(&graph, 1, &node);
    pb_str(&graph, 2, "intent_v3");
    CHECK(load_graph(&graph) == ENI_ONNX_OK, "load failed");
    CHECK(strcmp(model.name, "intent_v3") == 0, "model name is \"%s\", want \"intent_v3\"",
          model.name);
    PASS("graph_name_read");
}

int main(void)
{
    printf("=== ONNX graph name tests ===\n");
    test_graph_name_read();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
