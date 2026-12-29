// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the ONNX loader (common/nn/src/onnx_loader.c) fills in the kernel
 * size, stride and padding of a layer.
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

/* AttributeProto { name (1), ints (8), type (20) = INTS }. ints holds one
 * value per axis: one field per value, or packed. */
static void add_ints(pb_msg_t *node, const char *name, const uint32_t *v, uint32_t n, int packed)
{
    static pb_msg_t attr, vals;
    attr.len = vals.len = 0;
    pb_str(&attr, 1, name);
    for (uint32_t i = 0; i < n; i++) {
        if (packed) pb_varint(&vals, v[i]);
        else pb_int(&attr, 8, v[i]);
    }
    if (packed) pb_sub(&attr, 8, &vals);
    pb_int(&attr, 20, 7);
    pb_sub(node, 5, &attr);
}

static void test_conv_attributes(void)
{
    static const uint32_t dilations[] = { 9 }, kernel[] = { 5 }, pads[] = { 2, 3 }, strides[] = { 4 };
    for (int packed = 0; packed < 2; packed++) {
        static pb_msg_t graph, node;
        graph.len = node.len = 0;
        pb_str(&node, 3, "conv1");
        pb_str(&node, 4, "Conv");
        add_ints(&node, "dilations", dilations, 1, packed);
        add_ints(&node, "kernel_shape", kernel, 1, packed);
        add_ints(&node, "pads", pads, 2, packed);
        add_ints(&node, "strides", strides, 1, packed);
        pb_sub(&graph, 1, &node);
        CHECK(load_graph(&graph) == ENI_ONNX_OK, "load failed");
        const eni_onnx_layer_t *l = eni_onnx_get_layer(&model, 0);
        CHECK(l && l->kernel_size == 5 && l->stride == 4 && l->padding == 2,
              "kernel %u, stride %u, padding %u, want 5, 4, 2",
              l ? l->kernel_size : 0, l ? l->stride : 0, l ? l->padding : 0);
    }
    PASS("conv_attributes");
}

/* ONNX defaults: stride 1, no padding. */
static void test_defaults(void)
{
    static const uint32_t kernel[] = { 2 };
    static pb_msg_t graph, node;
    pb_str(&node, 4, "MaxPool");
    add_ints(&node, "kernel_shape", kernel, 1, 0);
    pb_sub(&graph, 1, &node);
    CHECK(load_graph(&graph) == ENI_ONNX_OK, "load failed");
    const eni_onnx_layer_t *l = eni_onnx_get_layer(&model, 0);
    CHECK(l && l->kernel_size == 2 && l->stride == 1 && l->padding == 0,
          "MaxPool: kernel %u, stride %u, padding %u, want 2, 1, 0",
          l ? l->kernel_size : 0, l ? l->stride : 0, l ? l->padding : 0);
    PASS("defaults");
}

int main(void)
{
    printf("=== ONNX attribute tests ===\n");
    test_conv_attributes();
    test_defaults();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
