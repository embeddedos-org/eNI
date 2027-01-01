// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that eni_ol_replay_train() reports training that did not happen
 * (common/nn/src/online_learning.c).
 */
#include <stdio.h>
#include <string.h>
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

/* eni_ol_update() refuses a feature count outside 1..64. replay_train()
 * ignored that and returned 0 with the model unchanged. */
static void test_bad_feature_count_reported(void)
{
    float features[64] = { 1.0f };
    CHECK(init_model(64) == 0, "init failed");
    CHECK(eni_ol_replay_add(&model, features, 1, 64) == 0, "add failed");

    int rc = eni_ol_replay_train(&model, 4, 65, 2);
    CHECK(rc == -1, "65 features: returned %d after %u updates, want -1", rc,
          model.update_count);
    rc = eni_ol_replay_train(&model, 4, 0, 2);
    CHECK(rc == -1, "0 features: returned %d after %u updates, want -1", rc,
          model.update_count);

    CHECK(eni_ol_replay_train(&model, 4, 64, 2) == 0, "64 features: refused");
    CHECK(model.update_count == 4, "64 features: %u updates, want 4", model.update_count);
    PASS("bad_feature_count_reported");
}

int main(void)
{
    printf("=== online-learning replay error tests ===\n");
    test_bad_feature_count_reported();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
