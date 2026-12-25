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

/* A skipped field whose length runs past the end of the buffer ends the
 * parse; it does not move the read position backwards.
 *
 * The graph holds one Relu node and then an unknown field 2 declaring
 * 0xFFFFFFF2 bytes (varint F2 FF FF FF 0F). pb_skip_field() added the
 * length to pos (14) in uint32_t, which wrapped to 0, so the graph was
 * parsed again from its first byte: the node was added over and over
 * until the 32-layer limit returned ENI_ONNX_ERR_LAYER_COUNT. */
static void test_skip_past_end_does_not_rewind(void)
{
    static const uint8_t buf[] = {
        0x3A, 0x0E,                         /* graph, 14 bytes */
        0x0A, 0x06,                         /* node, 6 bytes */
        0x22, 0x04, 'R', 'e', 'l', 'u',     /* op_type "Relu" */
        0x12, 0xF2, 0xFF, 0xFF, 0xFF, 0x0F, /* field 2, 0xFFFFFFF2 bytes */
    };

    eni_onnx_status_t st = eni_onnx_load_from_buffer(&model, buf, sizeof(buf), NULL);
    CHECK(st == ENI_ONNX_OK, "load returned %d, want ENI_ONNX_OK", (int)st);
    CHECK(eni_onnx_get_layer_count(&model) == 1, "%u layers, want 1",
          eni_onnx_get_layer_count(&model));
    PASS("skip_past_end_does_not_rewind");
}

int main(void)
{
    printf("=== ONNX loader tests ===\n");
    test_single_node();
    test_skip_past_end_does_not_rewind();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
