// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that eni_tflite_set_input() (common/tinyml/src/tflite_micro_bridge.c)
 * takes exactly one input tensor.
 */
#include <stdio.h>
#include <string.h>
#include "eni/tflite_micro.h"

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

/* The interpreter holds its 64 KiB arena, so keep it off the stack. */
static eni_tflite_interpreter_t interp;

/* The start of a .tflite file: root table offset, then the identifier. The
 * root table follows; its first word is the distance back to its vtable. */
static const uint8_t valid_model[32] = {
    16, 0, 0, 0, 'T', 'F', 'L', '3', 4, 0, 4, 0, 0, 0, 0, 0,
    8, 0, 0, 0,
};

static eni_tflite_status_t init_with(const uint8_t *data, uint32_t size)
{
    eni_tflite_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.model_data = data;
    cfg.model_size = size;
    return eni_tflite_init(&interp, &cfg);
}

/* A short input used to overwrite only the start of the tensor, so the rest
 * still held the previous window; a long one was cut. */
static void test_size_must_match(void)
{
    static float in[65];
    float out[4];
    eni_tflite_tensor_info_t info;

    CHECK(init_with(valid_model, sizeof(valid_model)) == ENI_TFLITE_OK, "init failed");
    CHECK(eni_tflite_get_input_info(&interp, 0, &info) == ENI_TFLITE_OK, "no input info");
    const size_t full = (size_t)info.bytes;
    CHECK(full == 64 * sizeof(float), "input tensor is %d bytes, the test expects 256", info.bytes);

    /* A window with all its energy in the last quarter: class 3. */
    for (int i = 48; i < 64; i++) in[i] = 1.0f;
    CHECK(eni_tflite_set_input(&interp, 0, in, full) == ENI_TFLITE_OK, "full window refused");

    /* Half a silent window on top of it. */
    memset(in, 0, sizeof(in));
    eni_tflite_status_t st = eni_tflite_set_input(&interp, 0, in, full / 2);
    CHECK(eni_tflite_invoke(&interp) == ENI_TFLITE_OK, "invoke failed");
    CHECK(eni_tflite_get_output(&interp, 0, out, sizeof(out)) == ENI_TFLITE_OK, "no output");
    CHECK(st == ENI_TFLITE_ERR_TENSOR,
          "half a silent window: set_input returned %d, and class 3 of the old window is at %.2f",
          (int)st, (double)out[3]);

    CHECK(eni_tflite_set_input(&interp, 0, in, full + sizeof(float)) == ENI_TFLITE_ERR_TENSOR,
          "one sample too many accepted");
    CHECK(eni_tflite_set_input(&interp, 0, in, full) == ENI_TFLITE_OK, "full window refused");
    PASS("size_must_match");
}

int main(void)
{
    printf("=== TFLite input size tests ===\n");
    test_size_must_match();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
