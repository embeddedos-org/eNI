// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the online-learning model (common/nn/src/online_learning.c):
 * init defaults, the SGD update with momentum and weight decay against
 * hand-worked values, prediction, the replay ring buffer, checkpoints and
 * reset.
 *
 * Not covered here, because open fix PRs change them:
 *  - the value of the running loss after an update (PR #356); only "0
 *    before any update" and "positive after one" are checked;
 *  - which samples a second eni_ol_replay_train() call starts from
 *    (PR #358); only a single call on a fresh buffer is checked;
 *  - the return value of eni_ol_replay_train() when the update refuses
 *    the feature count (PR #360).
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/online_learning.h"

static int passed = 0;
static int failed = 0;

#define ASSERT(cond)                                                    \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            failed++;                                                   \
            return;                                                     \
        }                                                               \
    } while (0)
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

static int near(float a, float b) { return fabsf(a - b) < 1e-6f; }
static float sig(float x) { return 1.0f / (1.0f + expf(-x)); }

/* The model is about 60 KiB (three parameter arrays and the replay
 * buffer): keep it and the checkpoint buffer static. */
static eni_ol_model_t model;
static eni_ol_model_t copy;
static unsigned char ckpt[sizeof(eni_ol_model_t)];

static int init_model(int num_params, float lr, float momentum, float decay)
{
    eni_ol_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.learning_rate = lr;
    cfg.momentum = momentum;
    cfg.weight_decay = decay;
    return eni_ol_init(&model, &cfg, num_params);
}

static void test_init_arguments(void)
{
    eni_ol_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));

    ASSERT(eni_ol_init(NULL, &cfg, 4) == -1);
    ASSERT(eni_ol_init(&model, NULL, 4) == -1);
    ASSERT(eni_ol_init(&model, &cfg, 0) == -1);
    ASSERT(eni_ol_init(&model, &cfg, -1) == -1);
    ASSERT(eni_ol_init(&model, &cfg, ENI_OL_MAX_PARAMS + 1) == -1);
    ASSERT(eni_ol_init(&model, &cfg, ENI_OL_MAX_PARAMS) == 0);
    ASSERT(model.num_params == ENI_OL_MAX_PARAMS);
    PASS("init_arguments");
}

static void test_init_defaults(void)
{
    eni_ol_config_t cfg = { 0.0f, 0.9f, 0.01f, 0, 7 };

    ASSERT(eni_ol_init(&model, &cfg, 200) == 0);
    ASSERT(model.config.learning_rate == 0.01f);   /* 0 -> default */
    ASSERT(model.config.batch_size == 1);          /* 0 -> default */
    ASSERT(model.config.momentum == 0.9f);
    ASSERT(model.config.weight_decay == 0.01f);
    ASSERT(model.config.max_epochs == 7);
    ASSERT(model.replay.capacity == ENI_OL_REPLAY_CAPACITY);
    ASSERT(model.replay.count == 0 && model.replay.head == 0);
    ASSERT(model.update_count == 0);
    ASSERT(eni_ol_get_loss(&model) == 0.0f);

    /* params[i] = 0.001 * ((i % 100) / 100 - 0.5); the rest stay 0 */
    ASSERT(near(model.params[0], -0.0005f));
    ASSERT(near(model.params[50], 0.0f));
    ASSERT(near(model.params[99], 0.001f * (0.99f - 0.5f)));
    ASSERT(near(model.params[100], -0.0005f));
    ASSERT(model.params[200] == 0.0f);
    ASSERT(model.velocity[0] == 0.0f);

    cfg.learning_rate = -1.0f;
    cfg.batch_size = -3;
    ASSERT(eni_ol_init(&model, &cfg, 4) == 0);
    ASSERT(model.config.learning_rate == 0.01f);
    ASSERT(model.config.batch_size == 1);

    cfg.learning_rate = 0.25f;
    cfg.batch_size = 8;
    ASSERT(eni_ol_init(&model, &cfg, 4) == 0);
    ASSERT(model.config.learning_rate == 0.25f);
    ASSERT(model.config.batch_size == 8);
    PASS("init_defaults");
}

static void test_update_arguments(void)
{
    float f[65] = { 0 };

    ASSERT(init_model(4, 0.1f, 0, 0) == 0);
    ASSERT(eni_ol_update(NULL, f, 1, 4) == -1);
    ASSERT(eni_ol_update(&model, NULL, 1, 4) == -1);
    ASSERT(eni_ol_update(&model, f, 1, 0) == -1);
    ASSERT(eni_ol_update(&model, f, 1, 65) == -1);
    ASSERT(model.update_count == 0);
    ASSERT(eni_ol_update(&model, f, 1, 64) == 0);
    ASSERT(model.update_count == 1);
    PASS("update_arguments");
}

/* Two parameters from 0, features [1, 2], label 1, lr 0.1, momentum 0.9.
 * Step 1: logit 0, pred 0.5, error -0.5, grad [-0.5, -1], v = grad,
 *         params [0.05, 0.1].
 * Step 2: logit 0.05 + 0.2 = 0.25, error e = sigmoid(0.25) - 1,
 *         v = 0.9 * v + e * x, params -= 0.1 * v. */
static void test_update_worked_example(void)
{
    const float x[2] = { 1.0f, 2.0f };

    ASSERT(init_model(2, 0.1f, 0.9f, 0.0f) == 0);
    model.params[0] = 0.0f;
    model.params[1] = 0.0f;

    ASSERT(eni_ol_update(&model, x, 1, 2) == 0);
    ASSERT(near(model.velocity[0], -0.5f) && near(model.velocity[1], -1.0f));
    ASSERT(near(model.params[0], 0.05f) && near(model.params[1], 0.1f));
    ASSERT(eni_ol_get_loss(&model) > 0.0f);

    ASSERT(eni_ol_update(&model, x, 1, 2) == 0);
    float e = sig(0.25f) - 1.0f;
    float v0 = 0.9f * -0.5f + e * 1.0f;
    float v1 = 0.9f * -1.0f + e * 2.0f;
    ASSERT(near(model.velocity[0], v0) && near(model.velocity[1], v1));
    ASSERT(near(model.params[0], 0.05f - 0.1f * v0));
    ASSERT(near(model.params[1], 0.1f - 0.1f * v1));
    ASSERT(model.update_count == 2);
    PASS("update_worked_example");
}

/* label > 0 is the positive class; 0 and negative labels are class 0. */
static void test_update_label_sign(void)
{
    const float x[1] = { 1.0f };
    int labels[3] = { 0, -1, 5 };
    float want[3] = { -0.05f, -0.05f, 0.05f }; /* -lr * (0.5 - target) */

    for (int n = 0; n < 3; n++) {
        ASSERT(init_model(1, 0.1f, 0, 0) == 0);
        model.params[0] = 0.0f;
        ASSERT(eni_ol_update(&model, x, labels[n], 1) == 0);
        ASSERT(near(model.params[0], want[n]));
    }
    PASS("update_label_sign");
}

/* With a zero feature only weight decay moves the weight:
 * p -= lr * decay * p, i.e. p * (1 - 0.1 * 0.5) = 0.95 p. */
static void test_update_weight_decay(void)
{
    const float x[1] = { 0.0f };

    ASSERT(init_model(1, 0.1f, 0.0f, 0.5f) == 0);
    model.params[0] = 2.0f;
    ASSERT(eni_ol_update(&model, x, 1, 1) == 0);
    ASSERT(near(model.params[0], 1.9f));
    ASSERT(eni_ol_update(&model, x, 0, 1) == 0);
    ASSERT(near(model.params[0], 1.805f));
    PASS("update_weight_decay");
}

/* More features than parameters: only the first num_params are used. */
static void test_update_features_beyond_params(void)
{
    const float x[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

    ASSERT(init_model(2, 0.1f, 0, 0) == 0);
    model.params[0] = 0.0f;
    model.params[1] = 0.0f;
    ASSERT(eni_ol_update(&model, x, 1, 4) == 0);
    ASSERT(near(model.params[0], 0.05f) && near(model.params[1], 0.05f));
    ASSERT(model.params[2] == 0.0f && model.params[3] == 0.0f);
    ASSERT(model.velocity[2] == 0.0f);
    PASS("update_features_beyond_params");
}

static void test_predict(void)
{
    const float x[3] = { 1.0f, -2.0f, 4.0f };

    ASSERT(init_model(2, 0.1f, 0, 0) == 0);
    ASSERT(eni_ol_predict(NULL, x, 2, 2) == 0.0f);
    ASSERT(eni_ol_predict(&model, NULL, 2, 2) == 0.0f);

    model.params[0] = 0.5f;
    model.params[1] = 0.25f;
    /* logit 0.5 - 0.5 = 0; the third feature is past num_params */
    ASSERT(near(eni_ol_predict(&model, x, 3, 2), 0.5f));
    /* logit 0.5 */
    ASSERT(near(eni_ol_predict(&model, x, 1, 7), sig(0.5f)));
    ASSERT(eni_ol_predict(&model, x, 0, 2) == 0.5f);

    /* logits beyond +-10 saturate exactly; just inside they do not */
    model.params[0] = 11.0f;
    ASSERT(eni_ol_predict(&model, x, 1, 2) == 1.0f);
    model.params[0] = -11.0f;
    ASSERT(eni_ol_predict(&model, x, 1, 2) == 0.0f);
    model.params[0] = 9.0f;
    ASSERT(eni_ol_predict(&model, x, 1, 2) < 1.0f);
    ASSERT(near(eni_ol_predict(&model, x, 1, 2), sig(9.0f)));
    PASS("predict");
}

static void test_replay_add(void)
{
    float f[65];
    for (int i = 0; i < 65; i++) f[i] = (float)(i + 1);

    ASSERT(init_model(8, 0.1f, 0, 0) == 0);
    ASSERT(eni_ol_replay_add(NULL, f, 1, 4) == -1);
    ASSERT(eni_ol_replay_add(&model, NULL, 1, 4) == -1);
    ASSERT(eni_ol_replay_add(&model, f, 1, 0) == -1);
    ASSERT(eni_ol_replay_add(&model, f, 1, 65) == -1);
    ASSERT(model.replay.count == 0);

    /* a short sample is stored zero-padded, with weight 1 */
    model.replay.samples[0].features[3] = 99.0f;
    ASSERT(eni_ol_replay_add(&model, f, 3, 3) == 0);
    ASSERT(model.replay.count == 1 && model.replay.head == 1);
    eni_ol_sample_t *s = &model.replay.samples[0];
    ASSERT(s->features[0] == 1.0f && s->features[2] == 3.0f);
    ASSERT(s->features[3] == 0.0f && s->features[63] == 0.0f);
    ASSERT(s->label == 3 && s->weight == 1.0f);

    ASSERT(eni_ol_replay_add(&model, f, -2, 64) == 0);
    ASSERT(model.replay.samples[1].features[63] == 64.0f);
    ASSERT(model.replay.samples[1].label == -2);
    PASS("replay_add");
}

/* The ring buffer holds ENI_OL_REPLAY_CAPACITY samples; the next one
 * overwrites the oldest. */
static void test_replay_wraps(void)
{
    float f[1];

    ASSERT(init_model(1, 0.1f, 0, 0) == 0);
    for (int n = 0; n < ENI_OL_REPLAY_CAPACITY; n++) {
        f[0] = (float)n;
        ASSERT(eni_ol_replay_add(&model, f, n, 1) == 0);
    }
    ASSERT(model.replay.count == ENI_OL_REPLAY_CAPACITY);
    ASSERT(model.replay.head == 0);
    ASSERT(model.replay.samples[ENI_OL_REPLAY_CAPACITY - 1].label ==
           ENI_OL_REPLAY_CAPACITY - 1);

    f[0] = 1000.0f;
    ASSERT(eni_ol_replay_add(&model, f, 1000, 1) == 0);
    ASSERT(model.replay.count == ENI_OL_REPLAY_CAPACITY);
    ASSERT(model.replay.head == 1);
    ASSERT(model.replay.samples[0].label == 1000);
    ASSERT(model.replay.samples[0].features[0] == 1000.0f);
    ASSERT(model.replay.samples[1].label == 1);
    PASS("replay_wraps");
}

/* One call on a fresh buffer: three steps over two samples train on
 * sample 0, 1, 0. Sample k has only feature k set and label 1, so from
 * zero weights each replay of sample k moves only weight k up. */
static void test_replay_train(void)
{
    float f[2];

    ASSERT(init_model(2, 0.1f, 0, 0) == 0);
    ASSERT(eni_ol_replay_train(NULL, 1, 2, 2) == -1);
    ASSERT(eni_ol_replay_train(&model, 1, 2, 2) == -1); /* empty */

    model.params[0] = 0.0f;
    model.params[1] = 0.0f;
    f[0] = 1.0f; f[1] = 0.0f;
    ASSERT(eni_ol_replay_add(&model, f, 1, 2) == 0);
    f[0] = 0.0f; f[1] = 1.0f;
    ASSERT(eni_ol_replay_add(&model, f, 1, 2) == 0);

    ASSERT(eni_ol_replay_train(&model, 0, 2, 2) == 0);
    ASSERT(model.update_count == 0);

    ASSERT(eni_ol_replay_train(&model, 3, 2, 2) == 0);
    ASSERT(model.update_count == 3);
    /* weight 0: two steps, 0 -> 0.05 -> 0.05 + 0.1 * (1 - sigmoid(0.05));
     * weight 1: one step, 0 -> 0.05 */
    ASSERT(near(model.params[0], 0.05f + 0.1f * (1.0f - sig(0.05f))));
    ASSERT(near(model.params[1], 0.05f));
    PASS("replay_train");
}

static void test_checkpoint(void)
{
    const float x[2] = { 0.5f, -1.0f };

    ASSERT(init_model(2, 0.1f, 0.5f, 0.01f) == 0);
    ASSERT(eni_ol_update(&model, x, 1, 2) == 0);
    ASSERT(eni_ol_replay_add(&model, x, 1, 2) == 0);

    ASSERT(eni_ol_save_checkpoint(NULL, ckpt, sizeof(ckpt)) == -1);
    ASSERT(eni_ol_save_checkpoint(&model, NULL, sizeof(ckpt)) == -1);
    ASSERT(eni_ol_save_checkpoint(&model, ckpt, sizeof(ckpt) - 1) == -1);
    ASSERT(eni_ol_save_checkpoint(&model, ckpt, sizeof(ckpt)) == 0);
    memcpy(&copy, &model, sizeof(copy));

    /* train on, then restore */
    for (int n = 0; n < 5; n++) ASSERT(eni_ol_update(&model, x, 0, 2) == 0);
    ASSERT(memcmp(&model, &copy, sizeof(copy)) != 0);

    ASSERT(eni_ol_load_checkpoint(NULL, ckpt, sizeof(ckpt)) == -1);
    ASSERT(eni_ol_load_checkpoint(&model, NULL, sizeof(ckpt)) == -1);
    ASSERT(eni_ol_load_checkpoint(&model, ckpt, sizeof(ckpt) - 1) == -1);
    ASSERT(model.update_count == 6); /* refused loads left it alone */
    ASSERT(eni_ol_load_checkpoint(&model, ckpt, sizeof(ckpt)) == 0);
    ASSERT(memcmp(&model, &copy, sizeof(copy)) == 0);
    ASSERT(model.update_count == 1 && model.replay.count == 1);
    PASS("checkpoint");
}

static void test_reset_and_loss(void)
{
    const float x[2] = { 1.0f, 1.0f };

    ASSERT(eni_ol_get_loss(NULL) == 0.0f);
    eni_ol_reset(NULL); /* must not crash */

    ASSERT(init_model(2, 0.2f, 0.3f, 0.4f) == 0);
    ASSERT(eni_ol_update(&model, x, 1, 2) == 0);
    ASSERT(eni_ol_replay_add(&model, x, 1, 2) == 0);
    ASSERT(eni_ol_get_loss(&model) > 0.0f);

    eni_ol_reset(&model);
    ASSERT(model.config.learning_rate == 0.2f);
    ASSERT(model.config.momentum == 0.3f);
    ASSERT(model.config.weight_decay == 0.4f);
    ASSERT(model.num_params == 2);
    ASSERT(model.replay.capacity == ENI_OL_REPLAY_CAPACITY);
    ASSERT(model.replay.count == 0 && model.replay.head == 0);
    ASSERT(model.update_count == 0);
    ASSERT(eni_ol_get_loss(&model) == 0.0f);
    ASSERT(model.params[0] == 0.0f && model.params[1] == 0.0f);
    ASSERT(model.velocity[0] == 0.0f);

    /* still usable */
    ASSERT(eni_ol_update(&model, x, 1, 2) == 0);
    ASSERT(model.update_count == 1);
    ASSERT(eni_ol_replay_train(&model, 1, 2, 2) == -1); /* buffer emptied */
    PASS("reset_and_loss");
}

/* A separable two-feature problem: label 1 when feature 0 > feature 1.
 * After training the model ranks both classes correctly. */
static void test_learns_separable_data(void)
{
    const float pos[2][2] = { { 1.0f, 0.0f }, { 0.8f, 0.1f } };
    const float neg[2][2] = { { 0.0f, 1.0f }, { 0.1f, 0.9f } };

    ASSERT(init_model(2, 0.5f, 0.5f, 0.0f) == 0);
    for (int epoch = 0; epoch < 100; epoch++) {
        for (int n = 0; n < 2; n++) {
            ASSERT(eni_ol_update(&model, pos[n], 1, 2) == 0);
            ASSERT(eni_ol_update(&model, neg[n], 0, 2) == 0);
        }
    }
    for (int n = 0; n < 2; n++) {
        ASSERT(eni_ol_predict(&model, pos[n], 2, 2) > 0.9f);
        ASSERT(eni_ol_predict(&model, neg[n], 2, 2) < 0.1f);
    }
    ASSERT(model.update_count == 400);
    PASS("learns_separable_data");
}

int main(void)
{
    printf("=== online-learning tests ===\n");
    test_init_arguments();
    test_init_defaults();
    test_update_arguments();
    test_update_worked_example();
    test_update_label_sign();
    test_update_weight_decay();
    test_update_features_beyond_params();
    test_predict();
    test_replay_add();
    test_replay_wraps();
    test_replay_train();
    test_checkpoint();
    test_reset_and_loss();
    test_learns_separable_data();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
