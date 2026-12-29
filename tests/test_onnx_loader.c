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

/* eni_onnx_config_t.max_layers limits the nodes a load accepts; a model
 * with more is refused with ENI_ONNX_ERR_LAYER_COUNT, as one with more than
 * ENI_ONNX_MAX_LAYERS is. The field used to be ignored, so a two-node model
 * loaded with max_layers 1. */
static void test_config_max_layers_honoured(void)
{
    static const uint8_t buf[] = {
        0x3A, 0x10,                         /* graph, 16 bytes */
        0x0A, 0x06,                         /* node, 6 bytes */
        0x22, 0x04, 'R', 'e', 'l', 'u',     /* op_type "Relu" */
        0x0A, 0x06,                         /* node, 6 bytes */
        0x22, 0x04, 'T', 'a', 'n', 'h',     /* op_type "Tanh" */
    };
    eni_onnx_config_t cfg = { ENI_ONNX_MAX_MODEL_SIZE, 2 };
    eni_onnx_status_t st;

    st = eni_onnx_load_from_buffer(&model, buf, sizeof(buf), &cfg);
    CHECK(st == ENI_ONNX_OK && eni_onnx_get_layer_count(&model) == 2,
          "max_layers 2: load returned %d with %u layers, want ENI_ONNX_OK with 2",
          (int)st, eni_onnx_get_layer_count(&model));

    cfg.max_layers = 1;
    st = eni_onnx_load_from_buffer(&model, buf, sizeof(buf), &cfg);
    CHECK(st == ENI_ONNX_ERR_LAYER_COUNT,
          "max_layers 1, 2 nodes: load returned %d, want ENI_ONNX_ERR_LAYER_COUNT (%d)",
          (int)st, (int)ENI_ONNX_ERR_LAYER_COUNT);
    PASS("config_max_layers_honoured");
}

int main(void)
{
    printf("=== ONNX loader tests ===\n");
    test_single_node();
    test_config_max_layers_honoured();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
