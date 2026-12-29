// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests which stored samples eni_ol_replay_train() trains on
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

/* 64 samples, sample k having only feature k set, so weight k moves only when
 * sample k is replayed. Eight calls of eight steps are 64 steps: each sample
 * once. Every call used to start at sample 0 again, so samples 8 to 63 were
 * never replayed however often it was called. */
static void test_short_calls_reach_every_sample(void)
{
    float features[64];
    CHECK(init_model(64) == 0, "init failed");
    for (int k = 0; k < 64; k++) {
        memset(features, 0, sizeof(features));
        features[k] = 1.0f;
        CHECK(eni_ol_replay_add(&model, features, 1, 64) == 0, "add failed");
    }
    float before[64];
    memcpy(before, model.params, sizeof(before));
    for (int call = 0; call < 8; call++) {
        CHECK(eni_ol_replay_train(&model, 8, 64, 2) == 0, "train failed");
    }
    for (int k = 0; k < 64; k++) {
        CHECK(model.params[k] > before[k] + 0.01f, "sample %d was never replayed", k);
    }
    PASS("short_calls_reach_every_sample");
}

int main(void)
{
    printf("=== online-learning replay order tests ===\n");
    test_short_calls_reach_every_sample();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
