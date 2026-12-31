// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: framework/src/decoder.c — ensemble members that list their classes
// in different orders

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/common.h"
#include "eni/decoder.h"
#include "eni/dsp.h"
#include "eni_fw/decoder.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/*
 * Features both built-in decoders read as "motor_execute":
 *  - energy: sqrt(100) = 10 > 4 * 0.5, so motor_execute at 0.92 and 0.05
 *    for the other three classes;
 *  - nn (no model loaded, heuristic): no alpha power, so idle 0 and
 *    attention 1; motor_intent = mobility * 0.5 = 0; motor_execute =
 *    activity * 0.01 = 10. Normalised: motor_execute 10/11, attention 1/11.
 * The energy decoder lists its classes as motor_execute, motor_intent,
 * attention, idle; the nn decoder as idle, attention, motor_intent,
 * motor_execute.
 */
static void make_features(eni_dsp_features_t *f)
{
    memset(f, 0, sizeof(*f));
    f->total_power = 100.0f;
    f->hjorth_activity = 1000.0f;
}

/* Each member has weight 0.5. Per class, by name:
 *   motor_execute 0.5 * 0.92 + 0.5 * 10/11 = 0.914545
 *   attention     0.5 * 0.05 + 0.5 * 1/11  = 0.070455
 *   motor_intent  0.5 * 0.05 + 0.5 * 0     = 0.025
 *   idle          0.5 * 0.05 + 0.5 * 0     = 0.025
 * The first decode smooths from zero with EMA alpha 0.3. */
#define EXPECTED_CONF (0.3f * (0.5f * 0.92f + 0.5f * (10.0f / 11.0f)))

static int run_ensemble(const eni_decoder_ops_t *first,
                        const eni_decoder_ops_t *second,
                        eni_event_t *ev)
{
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 4;
    cfg.confidence_threshold = 0.5f;

    if (eni_fw_decoder_init(&dec, first, &cfg) != ENI_OK) return -1;
    if (eni_fw_decoder_add_ensemble(&dec, second, &cfg, 1.0f) != ENI_OK) {
        eni_fw_decoder_shutdown(&dec);
        return -1;
    }
    eni_dsp_features_t feat;
    make_features(&feat);
    eni_status_t rc = eni_fw_decoder_process(&dec, &feat, ev);
    eni_fw_decoder_shutdown(&dec);
    return rc == ENI_OK ? 0 : -1;
}

static void check_motor_execute(const eni_event_t *ev)
{
    if (strcmp(ev->payload.intent.name, "motor_execute") != 0 ||
        fabsf(ev->payload.intent.confidence - EXPECTED_CONF) > 1e-4f) {
        printf("got '%s' %.4f ", ev->payload.intent.name,
               (double)ev->payload.intent.confidence);
        printf("(expected 'motor_execute' %.4f) ", (double)EXPECTED_CONF);
        FAIL("both members decoded motor_execute");
        return;
    }
    PASS();
}

/* ── Lifecycle, weights, smoothing, voting and hot swap ──
 *
 * The tests below use a scripted member: it reports the classes and
 * confidences of the mock_table_t it was initialised with. Every decoder is
 * given num_classes explicitly (open PR #218 changes num_classes 0), weights
 * are checked with two members only (open PR #220 changes renormalisation
 * from the third member on), and a swap keeps the class count (open PR #558
 * changes the count after a swap). */

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            tests_failed++;                                             \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            return;                                                     \
        }                                                               \
    } while (0)

typedef struct {
    const char  *names[4];
    float        conf[4];
    int          count;
    eni_status_t rc;      /* what decode() returns (after filling result) */
} mock_table_t;

static mock_table_t       *g_next_table; /* given to the next mock init */
static eni_status_t        g_init_rc = ENI_OK;
static int                 g_mock_shutdowns;

static eni_status_t mock_init(eni_decoder_t *dec, const eni_decoder_config_t *cfg)
{
    (void)cfg;
    if (g_init_rc != ENI_OK) return g_init_rc;
    dec->ctx = g_next_table;
    return ENI_OK;
}

static eni_status_t mock_decode(eni_decoder_t *dec, const eni_dsp_features_t *features,
                                eni_decode_result_t *result)
{
    (void)features;
    const mock_table_t *t = (const mock_table_t *)dec->ctx;
    memset(result, 0, sizeof(*result));
    for (int i = 0; i < t->count; i++) {
        strcpy(result->intents[i].name, t->names[i]);
        result->intents[i].confidence = t->conf[i];
    }
    result->count = t->count;
    /* A failing member still fills result: the caller must ignore it. */
    return t->rc;
}

static void mock_shutdown(eni_decoder_t *dec)
{
    (void)dec;
    g_mock_shutdowns++;
}

static const eni_decoder_ops_t mock_ops = {
    .name = "mock", .init = mock_init, .decode = mock_decode, .shutdown = mock_shutdown
};

static eni_decoder_config_t classes_cfg(int n)
{
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = n;
    cfg.confidence_threshold = 0.5f;
    return cfg;
}

static int init_mock(eni_fw_decoder_t *dec, mock_table_t *t, int num_classes)
{
    eni_decoder_config_t cfg = classes_cfg(num_classes);
    g_next_table = t;
    g_init_rc = ENI_OK;
    g_mock_shutdowns = 0;
    return eni_fw_decoder_init(dec, &mock_ops, &cfg) == ENI_OK ? 0 : -1;
}

static int add_mock(eni_fw_decoder_t *dec, mock_table_t *t, int num_classes, float weight)
{
    eni_decoder_config_t cfg = classes_cfg(num_classes);
    g_next_table = t;
    return eni_fw_decoder_add_ensemble(dec, &mock_ops, &cfg, weight) == ENI_OK ? 0 : -1;
}

static eni_dsp_features_t g_zero_features;

static int intent_is(const eni_event_t *ev, const char *name, float conf)
{
    return strcmp(ev->payload.intent.name, name) == 0 &&
           fabsf(ev->payload.intent.confidence - conf) < 1e-5f;
}

static void test_init_sets_defaults_and_rejects_bad_args(void)
{
    TEST(init_sets_defaults_and_rejects_bad_args);
    static mock_table_t t = { { "a", "b" }, { 0.6f, 0.4f }, 2, ENI_OK };
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg = classes_cfg(2);
    CHECK(eni_fw_decoder_init(NULL, &mock_ops, &cfg) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_init(&dec, NULL, &cfg) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_init(&dec, &mock_ops, NULL) == ENI_ERR_INVALID);

    /* A member that fails to initialise fails the decoder. */
    g_next_table = &t;
    g_init_rc = ENI_ERR_CONFIG;
    CHECK(eni_fw_decoder_init(&dec, &mock_ops, &cfg) == ENI_ERR_CONFIG);
    CHECK(!dec.initialized);
    g_init_rc = ENI_OK;

    CHECK(init_mock(&dec, &t, 3) == 0);
    CHECK(dec.initialized);
    CHECK(dec.decoder_count == 1);
    CHECK(dec.weights[0] == 1.0f);
    CHECK(dec.num_classes == 3);
    CHECK(fabsf(dec.ema_alpha - 0.3f) < 1e-6f);
    CHECK(dec.inferences_run == 0 && dec.hot_swaps == 0);
    eni_fw_decoder_shutdown(&dec);
    PASS();
}

static void test_add_ensemble_errors_and_capacity(void)
{
    TEST(add_ensemble_errors_and_capacity);
    static mock_table_t t = { { "a", "b" }, { 0.6f, 0.4f }, 2, ENI_OK };
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg = classes_cfg(2);
    memset(&dec, 0, sizeof(dec));
    CHECK(eni_fw_decoder_add_ensemble(NULL, &mock_ops, &cfg, 1.0f) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_add_ensemble(&dec, &mock_ops, &cfg, 1.0f) == ENI_ERR_INVALID);

    CHECK(init_mock(&dec, &t, 2) == 0);
    CHECK(eni_fw_decoder_add_ensemble(&dec, NULL, &cfg, 1.0f) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_add_ensemble(&dec, &mock_ops, NULL, 1.0f) == ENI_ERR_INVALID);
    g_init_rc = ENI_ERR_CONFIG;
    CHECK(eni_fw_decoder_add_ensemble(&dec, &mock_ops, &cfg, 1.0f) == ENI_ERR_CONFIG);
    g_init_rc = ENI_OK;
    CHECK(dec.decoder_count == 1);
    CHECK(dec.weights[0] == 1.0f);

    for (int i = 1; i < ENI_FW_DECODER_MAX_ENSEMBLE; i++)
        CHECK(add_mock(&dec, &t, 2, 1.0f) == 0);
    CHECK(dec.decoder_count == ENI_FW_DECODER_MAX_ENSEMBLE);
    CHECK(eni_fw_decoder_add_ensemble(&dec, &mock_ops, &cfg, 1.0f) == ENI_ERR_OVERFLOW);
    CHECK(dec.decoder_count == ENI_FW_DECODER_MAX_ENSEMBLE);
    eni_fw_decoder_shutdown(&dec);
    PASS();
}

/* Primary weight 1 and an added weight 3 normalise to 0.25 / 0.75, and the
 * combined confidence of each class is the weighted sum:
 *   x = 0.25 * 0.8 + 0.75 * 0.0 = 0.2,  y = 0.25 * 0.2 + 0.75 * 1.0 = 0.8 */
static void test_two_member_weights(void)
{
    TEST(two_member_weights);
    static mock_table_t ta = { { "x", "y" }, { 0.8f, 0.2f }, 2, ENI_OK };
    static mock_table_t tb = { { "x", "y" }, { 0.0f, 1.0f }, 2, ENI_OK };
    eni_fw_decoder_t dec;
    eni_event_t ev;
    CHECK(init_mock(&dec, &ta, 2) == 0);
    CHECK(add_mock(&dec, &tb, 2, 3.0f) == 0);
    CHECK(fabsf(dec.weights[0] - 0.25f) < 1e-6f);
    CHECK(fabsf(dec.weights[1] - 0.75f) < 1e-6f);
    eni_fw_decoder_set_ema_alpha(&dec, 1.0f);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "y", 0.8f));
    CHECK(fabsf(dec.smoothed_confidence[0] - 0.2f) < 1e-6f);
    eni_fw_decoder_shutdown(&dec);
    PASS();
}

/* With the default alpha 0.3 the confidence of a constant input climbs as
 * 0.3, 0.51, 0.657 (c_n = 0.3 + 0.7 c_{n-1}). The event is an intent from
 * "fw.decoder". */
static void test_ema_smoothing(void)
{
    TEST(ema_smoothing);
    static mock_table_t t = { { "x", "y" }, { 1.0f, 0.0f }, 2, ENI_OK };
    static const float want[] = { 0.3f, 0.51f, 0.657f };
    eni_fw_decoder_t dec;
    eni_event_t ev;
    CHECK(init_mock(&dec, &t, 2) == 0);
    for (int i = 0; i < 3; i++) {
        CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
        CHECK(intent_is(&ev, "x", want[i]));
    }
    CHECK(ev.type == ENI_EVENT_INTENT);
    CHECK(strcmp(ev.source, "fw.decoder") == 0);
    CHECK(dec.inferences_run == 3);
    eni_fw_decoder_shutdown(&dec);
    PASS();
}

static void test_set_ema_alpha_clamps(void)
{
    TEST(set_ema_alpha_clamps);
    static mock_table_t t = { { "x", "y" }, { 1.0f, 0.0f }, 2, ENI_OK };
    eni_fw_decoder_t dec;
    eni_event_t ev;
    CHECK(init_mock(&dec, &t, 2) == 0);
    eni_fw_decoder_set_ema_alpha(&dec, 0.5f);
    CHECK(dec.ema_alpha == 0.5f);
    eni_fw_decoder_set_ema_alpha(&dec, 5.0f);
    CHECK(dec.ema_alpha == 1.0f);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "x", 1.0f));
    eni_fw_decoder_set_ema_alpha(&dec, -1.0f);
    CHECK(dec.ema_alpha == 0.0f);
    /* alpha 0 keeps the smoothed value. */
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "x", 1.0f));
    eni_fw_decoder_set_ema_alpha(NULL, 0.5f);
    eni_fw_decoder_shutdown(&dec);
    eni_fw_decoder_set_ema_alpha(&dec, 0.5f); /* ignored after shutdown */
    CHECK(dec.ema_alpha == 0.0f);
    PASS();
}

/* From the third decision on, the reported class is the majority of the
 * last ENI_FW_DECODER_HISTORY_LEN (8) decisions, ties going to the class
 * listed first. With alpha 1 each decision is the current best class. */
static void test_majority_vote_over_history(void)
{
    TEST(majority_vote_over_history);
    static mock_table_t t = { { "a", "b" }, { 0.9f, 0.1f }, 2, ENI_OK };
    eni_fw_decoder_t dec;
    eni_event_t ev;
    CHECK(init_mock(&dec, &t, 2) == 0);
    eni_fw_decoder_set_ema_alpha(&dec, 1.0f);

    /* Two decisions: no vote yet, the best class is reported. */
    t.conf[0] = 0.1f; t.conf[1] = 0.9f;
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "b", 0.9f));
    t.conf[0] = 0.9f; t.conf[1] = 0.1f;
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "a", 0.9f));
    /* a a a a a in the history (with the first b): a wins */
    for (int i = 0; i < 4; i++) {
        CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
        CHECK(intent_is(&ev, "a", 0.9f));
    }
    /* History is now b a a a a a. Switch to b: b, b gives 3 b / 5 a. */
    t.conf[0] = 0.1f; t.conf[1] = 0.9f;
    for (int i = 0; i < 2; i++) {
        CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
        CHECK(intent_is(&ev, "a", 0.1f)); /* majority a, at a's current confidence */
    }
    /* 9th decision: the oldest (b) falls out of the 8-entry window, the
     * window holds a a a a a b b b -> a; 10th: a a a a b b b b, a tie -> a
     * (listed first); 11th: a a a b b b b b -> b. */
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "a", 0.1f));
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "a", 0.1f));
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "b", 0.9f));
    CHECK(dec.history_count == ENI_FW_DECODER_HISTORY_LEN);
    eni_fw_decoder_shutdown(&dec);
    PASS();
}

/* Only the first num_classes classes are ranked. */
static void test_num_classes_limits_ranking(void)
{
    TEST(num_classes_limits_ranking);
    static mock_table_t t = { { "a", "b", "c" }, { 0.1f, 0.2f, 0.7f }, 3, ENI_OK };
    eni_fw_decoder_t dec;
    eni_event_t ev;
    CHECK(init_mock(&dec, &t, 2) == 0);
    eni_fw_decoder_set_ema_alpha(&dec, 1.0f);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "b", 0.2f));
    eni_fw_decoder_shutdown(&dec);

    CHECK(init_mock(&dec, &t, 3) == 0);
    eni_fw_decoder_set_ema_alpha(&dec, 1.0f);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "c", 0.7f));
    eni_fw_decoder_shutdown(&dec);
    PASS();
}

static void test_process_errors_and_failing_members(void)
{
    TEST(process_errors_and_failing_members);
    static mock_table_t ok_t   = { { "x", "y" }, { 1.0f, 0.0f }, 2, ENI_OK };
    static mock_table_t fail_t = { { "x", "y" }, { 1.0f, 0.0f }, 2, ENI_ERR_IO };
    eni_fw_decoder_t dec;
    eni_event_t ev;
    memset(&dec, 0, sizeof(dec));
    CHECK(eni_fw_decoder_process(NULL, &g_zero_features, &ev) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_ERR_INVALID);

    /* No member decodes: ENI_ERR_RUNTIME, nothing counted. */
    CHECK(init_mock(&dec, &fail_t, 2) == 0);
    CHECK(eni_fw_decoder_process(&dec, NULL, &ev) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, NULL) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_ERR_RUNTIME);
    CHECK(dec.inferences_run == 0);
    CHECK(dec.history_count == 0);

    /* A failing member is skipped; the other contributes at its weight. */
    CHECK(add_mock(&dec, &ok_t, 2, 1.0f) == 0);
    eni_fw_decoder_set_ema_alpha(&dec, 1.0f);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "x", 0.5f));
    CHECK(dec.inferences_run == 1);
    eni_fw_decoder_shutdown(&dec);
    PASS();
}

static void test_swap_model(void)
{
    TEST(swap_model);
    static mock_table_t old_t = { { "x", "y" }, { 1.0f, 0.0f }, 2, ENI_OK };
    static mock_table_t new_t = { { "x", "y" }, { 0.0f, 1.0f }, 2, ENI_OK };
    eni_fw_decoder_t dec;
    eni_event_t ev;
    eni_decoder_config_t cfg = classes_cfg(2);

    memset(&dec, 0, sizeof(dec));
    CHECK(eni_fw_decoder_swap_model(&dec, 0, &mock_ops, &cfg) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_swap_model(NULL, 0, &mock_ops, &cfg) == ENI_ERR_INVALID);
    CHECK(init_mock(&dec, &old_t, 2) == 0);
    eni_fw_decoder_set_ema_alpha(&dec, 1.0f);
    CHECK(eni_fw_decoder_swap_model(&dec, 0, NULL, &cfg) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_swap_model(&dec, 0, &mock_ops, NULL) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_swap_model(&dec, -1, &mock_ops, &cfg) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_swap_model(&dec, 1, &mock_ops, &cfg) == ENI_ERR_INVALID);

    /* The new model fails to initialise: the old one stays, untouched. */
    g_next_table = &new_t;
    g_init_rc = ENI_ERR_CONFIG;
    CHECK(eni_fw_decoder_swap_model(&dec, 0, &mock_ops, &cfg) == ENI_ERR_CONFIG);
    g_init_rc = ENI_OK;
    CHECK(dec.hot_swaps == 0);
    CHECK(g_mock_shutdowns == 0);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "x", 1.0f));

    /* A good swap shuts the old model down and decodes with the new one. */
    g_next_table = &new_t;
    CHECK(eni_fw_decoder_swap_model(&dec, 0, &mock_ops, &cfg) == ENI_OK);
    CHECK(dec.hot_swaps == 1);
    CHECK(g_mock_shutdowns == 1);
    CHECK(dec.decoder_count == 1);
    CHECK(dec.decoders[0].ctx == &new_t);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_OK);
    CHECK(intent_is(&ev, "y", 1.0f));
    eni_fw_decoder_shutdown(&dec);
    PASS();
}

/* Shutdown shuts every member down once; later calls are refused. */
static void test_shutdown_members_once(void)
{
    TEST(shutdown_members_once);
    static mock_table_t t = { { "x", "y" }, { 1.0f, 0.0f }, 2, ENI_OK };
    eni_fw_decoder_t dec;
    eni_event_t ev;
    eni_decoder_config_t cfg = classes_cfg(2);
    CHECK(init_mock(&dec, &t, 2) == 0);
    CHECK(add_mock(&dec, &t, 2, 1.0f) == 0);
    CHECK(add_mock(&dec, &t, 2, 1.0f) == 0);
    eni_fw_decoder_shutdown(&dec);
    CHECK(g_mock_shutdowns == 3);
    CHECK(!dec.initialized);
    eni_fw_decoder_shutdown(&dec);
    eni_fw_decoder_shutdown(NULL);
    CHECK(g_mock_shutdowns == 3);
    CHECK(eni_fw_decoder_process(&dec, &g_zero_features, &ev) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_add_ensemble(&dec, &mock_ops, &cfg, 1.0f) == ENI_ERR_INVALID);
    CHECK(eni_fw_decoder_swap_model(&dec, 0, &mock_ops, &cfg) == ENI_ERR_INVALID);
    PASS();
}

/* energy first: the class names come from the energy decoder */
static void test_ensemble_energy_then_nn(void)
{
    TEST(ensemble_energy_then_nn);
    eni_event_t ev;
    if (run_ensemble(&eni_decoder_energy_ops, &eni_decoder_nn_ops, &ev) != 0) {
        FAIL("init/process failed"); return;
    }
    check_motor_execute(&ev);
}

/* nn first: the class names come from the nn decoder */
static void test_ensemble_nn_then_energy(void)
{
    TEST(ensemble_nn_then_energy);
    eni_event_t ev;
    if (run_ensemble(&eni_decoder_nn_ops, &eni_decoder_energy_ops, &ev) != 0) {
        FAIL("init/process failed"); return;
    }
    check_motor_execute(&ev);
}

/* A single decoder is unaffected: energy alone reports motor_execute at
 * 0.3 * 0.92. */
static void test_single_decoder_unchanged(void)
{
    TEST(single_decoder_unchanged);
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 4;
    cfg.confidence_threshold = 0.5f;
    if (eni_fw_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) != ENI_OK) {
        FAIL("init failed"); return;
    }
    eni_dsp_features_t feat;
    make_features(&feat);
    eni_event_t ev;
    eni_status_t rc = eni_fw_decoder_process(&dec, &feat, &ev);
    eni_fw_decoder_shutdown(&dec);
    if (rc != ENI_OK) { FAIL("process failed"); return; }
    if (strcmp(ev.payload.intent.name, "motor_execute") != 0 ||
        fabsf(ev.payload.intent.confidence - 0.3f * 0.92f) > 1e-4f) {
        printf("got '%s' %.4f ", ev.payload.intent.name,
               (double)ev.payload.intent.confidence);
        FAIL("expected 'motor_execute' 0.2760");
        return;
    }
    PASS();
}

/* A member that reports one class the energy decoder does not list. */
static eni_status_t blink_decode(eni_decoder_t *dec,
                                 const eni_dsp_features_t *features,
                                 eni_decode_result_t *result)
{
    (void)dec;
    (void)features;
    memset(result, 0, sizeof(*result));
    strcpy(result->intents[0].name, "blink");
    result->intents[0].confidence = 1.0f;
    result->count = 1;
    return ENI_OK;
}

static const eni_decoder_ops_t blink_ops = {
    .name = "blink", .init = NULL, .decode = blink_decode, .shutdown = NULL
};

/* blink 0.5 * 1.0 beats motor_execute 0.5 * 0.92. The first member's
 * num_classes is 5, so the added fifth class is ranked. */
static void test_later_member_adds_class(void)
{
    TEST(later_member_adds_class);
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 5;
    cfg.confidence_threshold = 0.5f;
    if (eni_fw_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) != ENI_OK) {
        FAIL("init failed"); return;
    }
    if (eni_fw_decoder_add_ensemble(&dec, &blink_ops, &cfg, 1.0f) != ENI_OK) {
        eni_fw_decoder_shutdown(&dec);
        FAIL("add_ensemble failed"); return;
    }
    eni_dsp_features_t feat;
    make_features(&feat);
    eni_event_t ev;
    eni_status_t rc = eni_fw_decoder_process(&dec, &feat, &ev);
    eni_fw_decoder_shutdown(&dec);
    if (rc != ENI_OK) { FAIL("process failed"); return; }
    if (strcmp(ev.payload.intent.name, "blink") != 0 ||
        fabsf(ev.payload.intent.confidence - 0.3f * 0.5f) > 1e-4f) {
        printf("got '%s' %.4f ", ev.payload.intent.name,
               (double)ev.payload.intent.confidence);
        FAIL("expected 'blink' 0.1500");
        return;
    }
    PASS();
}

/* Reports "left" and, less likely, "right"; can be told to fail. */
static bool g_left_fails;

static eni_status_t left_decode(eni_decoder_t *dec,
                                const eni_dsp_features_t *features,
                                eni_decode_result_t *result)
{
    (void)dec;
    (void)features;
    if (g_left_fails) return ENI_ERR_IO;
    memset(result, 0, sizeof(*result));
    strcpy(result->intents[0].name, "left");
    result->intents[0].confidence = 0.9f;
    strcpy(result->intents[1].name, "right");
    result->intents[1].confidence = 0.1f;
    result->count = 2;
    return ENI_OK;
}

/* The same opinion, with the classes in the other order. */
static eni_status_t left_reversed_decode(eni_decoder_t *dec,
                                         const eni_dsp_features_t *features,
                                         eni_decode_result_t *result)
{
    (void)dec;
    (void)features;
    memset(result, 0, sizeof(*result));
    strcpy(result->intents[0].name, "right");
    result->intents[0].confidence = 0.1f;
    strcpy(result->intents[1].name, "left");
    result->intents[1].confidence = 0.9f;
    result->count = 2;
    result->best_idx = 1;
    return ENI_OK;
}

static const eni_decoder_ops_t left_ops = {
    .name = "left", .init = NULL, .decode = left_decode, .shutdown = NULL
};
static const eni_decoder_ops_t left_reversed_ops = {
    .name = "left-reversed", .init = NULL, .decode = left_reversed_decode, .shutdown = NULL
};

/* Both members say "left" throughout. The first one failing must not turn
 * the smoothed state and the votes for "left" into ones for "right". */
static void test_member_failure_keeps_classes(void)
{
    TEST(member_failure_keeps_classes);
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 2;
    if (eni_fw_decoder_init(&dec, &left_ops, &cfg) != ENI_OK) { FAIL("init failed"); return; }
    if (eni_fw_decoder_add_ensemble(&dec, &left_reversed_ops, &cfg, 1.0f) != ENI_OK) {
        eni_fw_decoder_shutdown(&dec);
        FAIL("add_ensemble failed"); return;
    }
    eni_dsp_features_t feat;
    make_features(&feat);
    eni_event_t ev;
    const char *wrong = NULL;
    for (int i = 0; i < 8 && !wrong; i++) {
        g_left_fails = (i >= 4);
        if (eni_fw_decoder_process(&dec, &feat, &ev) != ENI_OK) wrong = "process failed";
        else if (strcmp(ev.payload.intent.name, "left") != 0) wrong = "decoded 'right', every member said 'left'";
    }
    g_left_fails = false;
    eni_fw_decoder_shutdown(&dec);
    if (wrong) { FAIL(wrong); return; }
    PASS();
}

/* energy lists motor_execute first, nn lists idle first. Both decode these
 * features as motor_execute, so it must stay that after the swap. */
static void test_swap_model_keeps_classes(void)
{
    TEST(swap_model_keeps_classes);
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 4;
    if (eni_fw_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) != ENI_OK) { FAIL("init failed"); return; }
    eni_dsp_features_t feat;
    make_features(&feat);
    eni_event_t ev;
    for (int i = 0; i < 8; i++) eni_fw_decoder_process(&dec, &feat, &ev);
    eni_status_t rc = eni_fw_decoder_swap_model(&dec, 0, &eni_decoder_nn_ops, &cfg);
    if (rc == ENI_OK) rc = eni_fw_decoder_process(&dec, &feat, &ev);
    eni_fw_decoder_shutdown(&dec);
    if (rc != ENI_OK) { FAIL("swap or process failed"); return; }
    if (strcmp(ev.payload.intent.name, "motor_execute") != 0) {
        printf("got '%s' ", ev.payload.intent.name);
        FAIL("expected 'motor_execute' after the swap");
        return;
    }
    PASS();
}

int main(void)
{
    printf("=== ENI Framework Decoder Ensemble Tests ===\n\n");
    test_init_sets_defaults_and_rejects_bad_args();
    test_add_ensemble_errors_and_capacity();
    test_two_member_weights();
    test_ema_smoothing();
    test_set_ema_alpha_clamps();
    test_majority_vote_over_history();
    test_num_classes_limits_ranking();
    test_process_errors_and_failing_members();
    test_swap_model();
    test_shutdown_members_once();
    test_ensemble_energy_then_nn();
    test_ensemble_nn_then_energy();
    test_single_decoder_unchanged();
    test_later_member_adds_class();
    test_member_failure_keeps_classes();
    test_swap_model_keeps_classes();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
