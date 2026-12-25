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

/* A length that runs past the end of the buffer is not read.
 *
 * The node's name field declares 0xFFFFFFFF bytes (varint FF FF FF FF 0F)
 * with none left. pb_read_bytes() checked pos + len > end in uint32_t, where
 * 6 + 0xFFFFFFFF wraps to 5, so the length was accepted and the name was
 * copied from the bytes after the model -- here "LEAKED", which the caller
 * never passed in. */
static void test_length_past_end_not_read(void)
{
    static const uint8_t backing[] = {
        0x3A, 0x08,                         /* graph, 8 bytes */
        0x0A, 0x06,                         /* node, 6 bytes */
        0x1A, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F, /* name, 0xFFFFFFFF bytes */
        'L', 'E', 'A', 'K', 'E', 'D', 0,    /* not part of the model */
    };
    const uint32_t size = 10;

    eni_onnx_load_from_buffer(&model, backing, size, NULL);
    CHECK(eni_onnx_get_layer_count(&model) == 1, "%u layers, want 1",
          eni_onnx_get_layer_count(&model));
    const eni_onnx_layer_t *l = eni_onnx_get_layer(&model, 0);
    CHECK(l && l->name[0] == '\0',
          "node name read past the buffer: \"%s\", want \"\"", l ? l->name : "?");
    PASS("length_past_end_not_read");
}

int main(void)
{
    printf("=== ONNX loader tests ===\n");
    test_single_node();
    test_length_past_end_not_read();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
