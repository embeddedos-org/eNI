// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the TFLite bridge (common/tinyml/src/tflite_micro_bridge.c) refuses
 * data that is not a TFLite model.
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

static void test_model_accepted(void)
{
    eni_tflite_status_t st = init_with(valid_model, sizeof(valid_model));
    CHECK(st == ENI_TFLITE_OK, "model with the TFL3 identifier refused: %d", (int)st);
    PASS("model_accepted");
}

static void test_other_data_refused(void)
{
    static const uint8_t text[32] = "this is not a TFLite model file";
    eni_tflite_status_t st = init_with(text, sizeof(text));
    CHECK(st == ENI_TFLITE_ERR_MODEL, "a text file: init returned %d, want ENI_TFLITE_ERR_MODEL (%d)",
          (int)st, (int)ENI_TFLITE_ERR_MODEL);
    CHECK(eni_tflite_invoke(&interp) == ENI_TFLITE_ERR_INIT, "invoke runs after a refused init");

    uint8_t other[sizeof(valid_model)];
    memcpy(other, valid_model, sizeof(other));
    other[7] = '2';
    CHECK(init_with(other, sizeof(other)) == ENI_TFLITE_ERR_MODEL, "identifier TFL2 accepted");
    CHECK(init_with(valid_model, 7) == ENI_TFLITE_ERR_MODEL, "7 bytes accepted");
    PASS("other_data_refused");
}

int main(void)
{
    printf("=== TFLite model check tests ===\n");
    test_model_accepted();
    test_other_data_refused();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
