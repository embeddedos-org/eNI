// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the running loss of the online-learning model
 * (common/nn/src/online_learning.c).
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/online_learning.h"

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

/* The model holds the replay buffer, so keep it off the stack. */
static eni_ol_model_t model;

static int init_model(int num_params)
{
    eni_ol_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.learning_rate = 0.1f;
    return eni_ol_init(&model, &cfg, num_params);
}

/* An all-zero input always predicts 0.5 and never changes a weight, so the
 * squared error is 0.25 on every update and so is its average. Averaging
 * from a start of 0 reported 0.0025 after the first update. */
static void test_constant_error(void)
{
    float features[4] = { 0 };
    CHECK(init_model(4) == 0, "init failed");
    CHECK(eni_ol_get_loss(&model) == 0.0f, "loss before any update is not 0");
    for (int n = 1; n <= 300; n++) {
        CHECK(eni_ol_update(&model, features, 1, 4) == 0, "update failed");
        CHECK(fabsf(eni_ol_get_loss(&model) - 0.25f) < 1e-3f,
              "update %d: loss %f, want 0.25", n, (double)eni_ol_get_loss(&model));
    }

    /* Starts over after a reset. */
    eni_ol_reset(&model);
    CHECK(eni_ol_update(&model, features, 1, 4) == 0, "update failed");
    CHECK(fabsf(eni_ol_get_loss(&model) - 0.25f) < 1e-3f, "after reset: loss %f, want 0.25",
          (double)eni_ol_get_loss(&model));
    PASS("constant_error");
}

int main(void)
{
    printf("=== online-learning loss tests ===\n");
    test_constant_error();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
