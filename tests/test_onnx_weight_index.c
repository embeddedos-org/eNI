// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the ONNX loader (common/nn/src/onnx_loader.c) links each layer to
 * its weight and bias tensors.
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

static pb_msg_t graph;

static void add_node(const char *op, const char *const *inputs, uint32_t n)
{
    static pb_msg_t node;
    node.len = 0;
    for (uint32_t i = 0; i < n; i++) pb_str(&node, 1, inputs[i]);
    pb_str(&node, 2, "y");
    pb_str(&node, 4, op);
    pb_sub(&graph, 1, &node);
}

static void add_initializer(const char *name)
{
    static pb_msg_t tensor;
    tensor.len = 0;
    pb_int(&tensor, 2, ENI_ONNX_DTYPE_FLOAT32);
    pb_str(&tensor, 8, name);
    pb_sub(&graph, 5, &tensor);
}

#define NONE UINT32_MAX

/* ONNX stores all nodes before the initializers they refer to. */
static void test_links(void)
{
    static const char *const conv[] = { "x", "conv.w", "conv.b" };
    static const char *const relu[] = { "h1" };
    static const char *const matmul[] = { "fc.w", "h2" };
    static const char *const add[] = { "h3", "fc.b" };
    static const char *const gemm[] = { "h4", "out.w" };
    static const char *const sum[] = { "h5", "h1" };
    static const struct { const char *op; uint32_t weight, bias; } want[] = {
        { "Conv", 1, 3 }, { "Relu", NONE, NONE }, { "MatMul", 2, NONE },
        { "Add", NONE, 0 }, { "Gemm", 4, NONE }, { "Add of two results", NONE, NONE },
    };

    graph.len = 0;
    add_node("Conv", conv, 3);
    add_node("Relu", relu, 1);
    add_node("MatMul", matmul, 2);
    add_node("Add", add, 2);
    add_node("Gemm", gemm, 2);
    add_node("Add", sum, 2);
    add_initializer("fc.b");
    add_initializer("conv.w");
    add_initializer("fc.w");
    add_initializer("conv.b");
    add_initializer("out.w");
    CHECK(load_graph(&graph) == ENI_ONNX_OK, "load failed");
    CHECK(model.num_layers == 6 && model.num_tensors == 5, "wrong layer or tensor count");
    for (uint32_t i = 0; i < 6; i++) {
        CHECK(model.layers[i].weight_idx == want[i].weight && model.layers[i].bias_idx == want[i].bias,
              "%s: weight %d, bias %d, want %d, %d", want[i].op,
              (int)model.layers[i].weight_idx, (int)model.layers[i].bias_idx,
              (int)want[i].weight, (int)want[i].bias);
    }
    PASS("links");
}

/* Names that agree in the 63 characters the tensor table keeps are still
 * told apart. */
static void test_long_names(void)
{
    char a[81], b[81];
    memset(a, 'n', sizeof(a));
    a[80] = '\0';
    memcpy(b, a, sizeof(b));
    b[79] = 'b';
    const char *in[] = { "x", b, a };

    graph.len = 0;
    add_node("Conv", in, 3);
    add_initializer(a);
    add_initializer(b);
    CHECK(load_graph(&graph) == ENI_ONNX_OK, "load failed");
    CHECK(model.layers[0].weight_idx == 1 && model.layers[0].bias_idx == 0,
          "long names: weight %d, bias %d, want 1, 0",
          (int)model.layers[0].weight_idx, (int)model.layers[0].bias_idx);
    PASS("long_names");
}

int main(void)
{
    printf("=== ONNX weight link tests ===\n");
    test_links();
    test_long_names();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
