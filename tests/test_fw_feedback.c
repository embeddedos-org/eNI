// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: common/src/feedback.c — feedback controller, and
//       framework/src/feedback.c — framework feedback (eni_fw_feedback_*)

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/common.h"
#include "eni/feedback.h"
#include "eni_fw/feedback.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* ── Mock stimulator ── */
static int g_stim_count = 0;
static eni_stim_params_t g_last_stim_params;

static eni_status_t mock_stim_init(eni_stimulator_t *stim, const void *config)
{
    (void)stim; (void)config;
    return ENI_OK;
}

static eni_status_t mock_stimulate(eni_stimulator_t *stim, const eni_stim_params_t *params)
{
    (void)stim;
    g_stim_count++;
    g_last_stim_params = *params;
    return ENI_OK;
}

static void mock_stim_shutdown(eni_stimulator_t *stim) { (void)stim; }

static const eni_stimulator_ops_t mock_stim_ops = {
    .name = "mock_stim",
    .init = mock_stim_init,
    .stimulate = mock_stimulate,
    .stop = NULL,
    .get_status = NULL,
    .shutdown = mock_stim_shutdown,
};

static eni_stimulator_t g_mock_stim = {
    .name = "mock",
    .ops = &mock_stim_ops,
    .ctx = NULL,
    .active = true,
};

/* ── Test: init feedback controller ── */
static void test_feedback_init(void)
{
    TEST(feedback_init);
    eni_feedback_controller_t ctrl;
    eni_status_t rc = eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);
    if (rc != ENI_OK) { FAIL("init failed"); return; }
    if (!ctrl.enabled) { FAIL("should be enabled"); return; }
    if (ctrl.rule_count != 0) { FAIL("should have 0 rules"); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ── Test: init with NULL ── */
static void test_feedback_init_null(void)
{
    TEST(feedback_init_null);
    eni_status_t rc = eni_feedback_controller_init(NULL, &g_mock_stim, 1.0f, 500);
    if (rc != ENI_ERR_INVALID) { FAIL("should reject NULL"); return; }
    PASS();
}

/* ── Test: init with a NaN amplitude ceiling ── */
static void test_feedback_init_nan_max(void)
{
    TEST(feedback_init_nan_max);
    eni_feedback_controller_t ctrl;
    eni_status_t rc = eni_feedback_controller_init(&ctrl, &g_mock_stim, NAN, 500);
    if (rc != ENI_ERR_CONFIG) { FAIL("should reject a NaN max_amp with ENI_ERR_CONFIG"); return; }
    if (ctrl.enabled) { FAIL("should not be enabled"); return; }
    PASS();
}

/* ── Test: add rule ── */
static void test_feedback_add_rule(void)
{
    TEST(feedback_add_rule);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);

    eni_stim_params_t response = {
        .type = ENI_STIM_HAPTIC,
        .channel = 0,
        .amplitude = 0.5f,
        .duration_ms = 200,
        .frequency_hz = 50.0f,
    };

    eni_status_t rc = eni_feedback_controller_add_rule(&ctrl, "focus", 0.7f, &response);
    if (rc != ENI_OK) { FAIL("add_rule failed"); return; }
    if (ctrl.rule_count != 1) { FAIL("wrong rule count"); return; }
    if (strcmp(ctrl.rules[0].trigger_intent, "focus") != 0) { FAIL("wrong intent"); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ── Test: add rule invalid args ── */
static void test_feedback_add_rule_invalid(void)
{
    TEST(feedback_add_rule_invalid);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);
    eni_stim_params_t response = {0};

    eni_status_t rc = eni_feedback_controller_add_rule(NULL, "focus", 0.7f, &response);
    if (rc != ENI_ERR_INVALID) { FAIL("should reject NULL ctrl"); return; }
    rc = eni_feedback_controller_add_rule(&ctrl, NULL, 0.7f, &response);
    if (rc != ENI_ERR_INVALID) { FAIL("should reject NULL intent"); return; }
    rc = eni_feedback_controller_add_rule(&ctrl, "focus", 0.7f, NULL);
    if (rc != ENI_ERR_INVALID) { FAIL("should reject NULL response"); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ── Test: evaluate matching rule ── */
static void test_feedback_evaluate_match(void)
{
    TEST(feedback_evaluate_match);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);

    eni_stim_params_t response = {
        .type = ENI_STIM_HAPTIC, .channel = 0,
        .amplitude = 0.5f, .duration_ms = 200, .frequency_hz = 50.0f,
    };
    eni_feedback_controller_add_rule(&ctrl, "focus", 0.7f, &response);

    eni_event_t intent_ev;
    eni_event_init(&intent_ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&intent_ev, "focus", 0.9f);

    g_stim_count = 0;
    eni_event_t feedback_ev;
    eni_status_t rc = eni_feedback_controller_evaluate(&ctrl, &intent_ev, &feedback_ev, 1000);
    if (rc != ENI_OK) { FAIL("evaluate should succeed"); eni_feedback_controller_shutdown(&ctrl); return; }
    if (g_stim_count != 1) { FAIL("stimulator should be called once"); eni_feedback_controller_shutdown(&ctrl); return; }
    if (feedback_ev.type != ENI_EVENT_FEEDBACK) { FAIL("wrong feedback type"); eni_feedback_controller_shutdown(&ctrl); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ── Test: the feedback event has the header of any other event ── */
static void test_feedback_event_header(void)
{
    TEST(feedback_event_header);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);
    eni_stim_params_t response = { .type = ENI_STIM_HAPTIC, .amplitude = 0.5f, .duration_ms = 200 };
    eni_feedback_controller_add_rule(&ctrl, "focus", 0.7f, &response);

    eni_event_t intent_ev, feedback_ev;
    eni_event_init(&intent_ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&intent_ev, "focus", 0.9f);
    eni_status_t rc = eni_feedback_controller_evaluate(&ctrl, &intent_ev, &feedback_ev, 5000);
    eni_feedback_controller_shutdown(&ctrl);

    if (rc != ENI_OK) { FAIL("evaluate failed"); return; }
    if (feedback_ev.id == 0 || feedback_ev.id == intent_ev.id) { FAIL("event has no id of its own"); return; }
    if (feedback_ev.version != intent_ev.version) { FAIL("event has no version"); return; }
    if (feedback_ev.timestamp.sec < intent_ev.timestamp.sec) { FAIL("event has no timestamp"); return; }
    if (strcmp(feedback_ev.source, "feedback_ctrl") != 0) { FAIL("wrong source"); return; }
    PASS();
}

/* ── Test: evaluate no match ── */
static void test_feedback_evaluate_no_match(void)
{
    TEST(feedback_evaluate_no_match);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);

    eni_stim_params_t response = {
        .type = ENI_STIM_HAPTIC, .amplitude = 0.5f, .duration_ms = 200,
    };
    eni_feedback_controller_add_rule(&ctrl, "focus", 0.7f, &response);

    eni_event_t intent_ev;
    eni_event_init(&intent_ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&intent_ev, "motor_execute", 0.9f); /* Wrong intent */

    eni_event_t feedback_ev;
    eni_status_t rc = eni_feedback_controller_evaluate(&ctrl, &intent_ev, &feedback_ev, 1000);
    if (rc != ENI_ERR_NOT_FOUND) { FAIL("should return NOT_FOUND"); eni_feedback_controller_shutdown(&ctrl); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ── Test: evaluate low confidence ── */
static void test_feedback_evaluate_low_confidence(void)
{
    TEST(feedback_evaluate_low_confidence);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);

    eni_stim_params_t response = {
        .type = ENI_STIM_HAPTIC, .amplitude = 0.5f, .duration_ms = 200,
    };
    eni_feedback_controller_add_rule(&ctrl, "focus", 0.7f, &response);

    eni_event_t intent_ev;
    eni_event_init(&intent_ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&intent_ev, "focus", 0.3f); /* Too low */

    eni_event_t feedback_ev;
    eni_status_t rc = eni_feedback_controller_evaluate(&ctrl, &intent_ev, &feedback_ev, 1000);
    if (rc != ENI_ERR_NOT_FOUND) { FAIL("should return NOT_FOUND for low conf"); eni_feedback_controller_shutdown(&ctrl); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ── Test: evaluate disabled controller ── */
static void test_feedback_evaluate_disabled(void)
{
    TEST(feedback_evaluate_disabled);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);
    ctrl.enabled = false;

    eni_event_t intent_ev, feedback_ev;
    eni_event_init(&intent_ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&intent_ev, "focus", 0.9f);

    eni_status_t rc = eni_feedback_controller_evaluate(&ctrl, &intent_ev, &feedback_ev, 1000);
    if (rc != ENI_ERR_PERMISSION) { FAIL("should reject disabled"); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ── Test: evaluate wrong event type ── */
static void test_feedback_evaluate_wrong_type(void)
{
    TEST(feedback_evaluate_wrong_type);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);

    eni_event_t raw_ev, feedback_ev;
    eni_event_init(&raw_ev, ENI_EVENT_RAW, "test");

    eni_status_t rc = eni_feedback_controller_evaluate(&ctrl, &raw_ev, &feedback_ev, 1000);
    if (rc != ENI_ERR_INVALID) { FAIL("should reject non-intent event"); eni_feedback_controller_shutdown(&ctrl); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ── Test: evaluate NULL args ── */
static void test_feedback_evaluate_null(void)
{
    TEST(feedback_evaluate_null);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);
    eni_event_t ev, fb;
    eni_event_init(&ev, ENI_EVENT_INTENT, "test");

    if (eni_feedback_controller_evaluate(NULL, &ev, &fb, 0) != ENI_ERR_INVALID) { FAIL("null ctrl"); return; }
    if (eni_feedback_controller_evaluate(&ctrl, NULL, &fb, 0) != ENI_ERR_INVALID) { FAIL("null ev"); return; }
    if (eni_feedback_controller_evaluate(&ctrl, &ev, NULL, 0) != ENI_ERR_INVALID) { FAIL("null fb"); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ── Test: rule overflow ── */
static void test_feedback_rule_overflow(void)
{
    TEST(feedback_rule_overflow);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);
    eni_stim_params_t response = { .type = ENI_STIM_HAPTIC, .amplitude = 0.1f, .duration_ms = 100 };

    for (int i = 0; i < ENI_FEEDBACK_MAX_RULES; i++) {
        char name[32];
        snprintf(name, sizeof(name), "rule_%d", i);
        eni_status_t rc = eni_feedback_controller_add_rule(&ctrl, name, 0.5f, &response);
        if (rc != ENI_OK) { FAIL("add_rule should succeed"); eni_feedback_controller_shutdown(&ctrl); return; }
    }
    /* Next add should overflow */
    eni_status_t rc = eni_feedback_controller_add_rule(&ctrl, "overflow", 0.5f, &response);
    if (rc != ENI_ERR_OVERFLOW) { FAIL("should overflow"); eni_feedback_controller_shutdown(&ctrl); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ── Test: shutdown null ── */
static void test_feedback_shutdown_null(void)
{
    TEST(feedback_shutdown_null);
    eni_feedback_controller_shutdown(NULL); /* Should not crash */
    PASS();
}

/* ── Test: multiple rules, match second ── */
static void test_feedback_multiple_rules(void)
{
    TEST(feedback_multiple_rules);
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &g_mock_stim, 1.0f, 500);

    eni_stim_params_t resp1 = { .type = ENI_STIM_HAPTIC, .amplitude = 0.3f, .duration_ms = 100 };
    eni_stim_params_t resp2 = { .type = ENI_STIM_AUDITORY, .amplitude = 0.5f, .duration_ms = 200 };
    eni_feedback_controller_add_rule(&ctrl, "motor", 0.7f, &resp1);
    eni_feedback_controller_add_rule(&ctrl, "focus", 0.6f, &resp2);

    eni_event_t intent_ev;
    eni_event_init(&intent_ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&intent_ev, "focus", 0.8f);

    g_stim_count = 0;
    eni_event_t feedback_ev;
    eni_status_t rc = eni_feedback_controller_evaluate(&ctrl, &intent_ev, &feedback_ev, 2000);
    if (rc != ENI_OK) { FAIL("should match focus rule"); eni_feedback_controller_shutdown(&ctrl); return; }
    if (feedback_ev.payload.feedback.type != ENI_STIM_AUDITORY) { FAIL("wrong stim type"); eni_feedback_controller_shutdown(&ctrl); return; }
    eni_feedback_controller_shutdown(&ctrl);
    PASS();
}

/* ══ framework/src/feedback.c (eni_fw_feedback_*) ══
 *
 * Left out because open PRs change them: a NaN confidence (#212), the
 * fatigue adaptation (#548), and an output whose stimulate() fails (#158).
 * Every output below accepts the stimulation, and every stimulation that
 * should be delivered is at least the 100 ms minimum interval after the
 * previous one. */

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            tests_failed++;                                             \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            return;                                                     \
        }                                                               \
    } while (0)

static eni_fw_feedback_t g_fw;

/* Outputs that count what they receive. */
static int   g_out_calls[2];
static float g_out_amp[2];

static eni_status_t out0_stimulate(eni_stimulator_t *stim, const eni_stim_params_t *params)
{
    (void)stim;
    g_out_calls[0]++;
    g_out_amp[0] = params->amplitude;
    return ENI_OK;
}

static eni_status_t out1_stimulate(eni_stimulator_t *stim, const eni_stim_params_t *params)
{
    (void)stim;
    g_out_calls[1]++;
    g_out_amp[1] = params->amplitude;
    return ENI_OK;
}

static const eni_stimulator_ops_t out0_ops = { .name = "out0", .stimulate = out0_stimulate };
static const eni_stimulator_ops_t out1_ops = { .name = "out1", .stimulate = out1_stimulate };
static const eni_stimulator_ops_t no_stim_ops = { .name = "none" };
static eni_stimulator_t g_out0 = { .name = "out0", .ops = &out0_ops };
static eni_stimulator_t g_out1 = { .name = "out1", .ops = &out1_ops };
static eni_stimulator_t g_out_none = { .name = "none", .ops = &no_stim_ops };

static const eni_stim_params_t k_pulse = {
    .type = ENI_STIM_HAPTIC, .channel = 3, .amplitude = 0.8f,
    .duration_ms = 50, .frequency_hz = 20.0f,
};

static void fw_reset_outputs(void)
{
    memset(g_out_calls, 0, sizeof(g_out_calls));
    memset(g_out_amp, 0, sizeof(g_out_amp));
}

/* max_amp 1.0, max_dur 100 ms; the safety gate then has a 100 ms minimum
 * interval and 1000 stimulations a day. */
static int fw_setup(void)
{
    fw_reset_outputs();
    return eni_fw_feedback_init(&g_fw, NULL, 1.0f, 100) == ENI_OK ? 0 : -1;
}

static eni_status_t fw_eval(const char *intent, float conf, uint64_t t, eni_event_t *out)
{
    eni_event_t in;
    eni_event_init(&in, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&in, intent, conf);
    return eni_fw_feedback_evaluate(&g_fw, &in, out, t);
}

static void test_fw_init_and_args(void)
{
    TEST(fw_init_and_args);
    CHECK(eni_fw_feedback_init(NULL, NULL, 1.0f, 100) == ENI_ERR_INVALID);
    CHECK(fw_setup() == 0);
    CHECK(g_fw.initialized && g_fw.enabled);
    CHECK(g_fw.global_intensity == 1.0f);
    CHECK(g_fw.rule_count == 0 && g_fw.output_count == 0);
    CHECK(g_fw.safety.max_amplitude == 1.0f);
    CHECK(g_fw.safety.max_duration_ms == 100);
    CHECK(g_fw.safety.min_interval_ms == 100);
    CHECK(g_fw.safety.max_daily_count == 1000);
    CHECK(g_fw.evaluations == 0 && g_fw.stimulations_delivered == 0 && g_fw.stimulations_blocked == 0);
    eni_fw_feedback_shutdown(&g_fw);
    PASS();
}

static void test_fw_add_output(void)
{
    TEST(fw_add_output);
    memset(&g_fw, 0, sizeof(g_fw));
    CHECK(eni_fw_feedback_add_output(NULL, &g_out0) == ENI_ERR_INVALID);
    CHECK(eni_fw_feedback_add_output(&g_fw, &g_out0) == ENI_ERR_INVALID); /* uninitialised */
    CHECK(fw_setup() == 0);
    CHECK(eni_fw_feedback_add_output(&g_fw, NULL) == ENI_ERR_INVALID);
    for (int i = 0; i < ENI_FW_FEEDBACK_MAX_OUTPUTS; i++)
        CHECK(eni_fw_feedback_add_output(&g_fw, &g_out0) == ENI_OK);
    CHECK(g_fw.output_count == ENI_FW_FEEDBACK_MAX_OUTPUTS);
    CHECK(eni_fw_feedback_add_output(&g_fw, &g_out1) == ENI_ERR_OVERFLOW);
    CHECK(g_fw.output_count == ENI_FW_FEEDBACK_MAX_OUTPUTS);
    eni_fw_feedback_shutdown(&g_fw);
    PASS();
}

static void test_fw_add_rule(void)
{
    TEST(fw_add_rule);
    char long_intent[100];
    memset(long_intent, 'i', sizeof(long_intent) - 1);
    long_intent[sizeof(long_intent) - 1] = '\0';

    memset(&g_fw, 0, sizeof(g_fw));
    CHECK(eni_fw_feedback_add_rule(NULL, "x", 0.5f, &k_pulse, ENI_FW_ADAPT_NONE, 0.1f) == ENI_ERR_INVALID);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "x", 0.5f, &k_pulse, ENI_FW_ADAPT_NONE, 0.1f) == ENI_ERR_INVALID);
    CHECK(fw_setup() == 0);
    CHECK(eni_fw_feedback_add_rule(&g_fw, NULL, 0.5f, &k_pulse, ENI_FW_ADAPT_NONE, 0.1f) == ENI_ERR_INVALID);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "x", 0.5f, NULL, ENI_FW_ADAPT_NONE, 0.1f) == ENI_ERR_INVALID);
    CHECK(g_fw.rule_count == 0);

    CHECK(eni_fw_feedback_add_rule(&g_fw, "grip", 0.6f, &k_pulse, ENI_FW_ADAPT_PERFORMANCE, 0.2f) == ENI_OK);
    const eni_fw_feedback_rule_t *r = &g_fw.rules[0];
    CHECK(strcmp(r->trigger_intent, "grip") == 0);
    CHECK(r->min_confidence == 0.6f);
    CHECK(r->response.amplitude == k_pulse.amplitude && r->response.channel == 3);
    CHECK(r->adapt_mode == ENI_FW_ADAPT_PERFORMANCE);
    CHECK(r->adapt_rate == 0.2f);
    CHECK(r->current_intensity == 1.0f);
    CHECK(r->active && r->trigger_count == 0);

    /* A rate of 0 or below falls back to 0.01; a long intent is cut to 63
     * characters and terminated. */
    CHECK(eni_fw_feedback_add_rule(&g_fw, long_intent, 0.5f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);
    CHECK(g_fw.rules[1].adapt_rate == 0.01f);
    CHECK(strlen(g_fw.rules[1].trigger_intent) == sizeof(g_fw.rules[1].trigger_intent) - 1);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "neg", 0.5f, &k_pulse, ENI_FW_ADAPT_NONE, -1.0f) == ENI_OK);
    CHECK(g_fw.rules[2].adapt_rate == 0.01f);

    while (g_fw.rule_count < ENI_FW_FEEDBACK_MAX_RULES)
        CHECK(eni_fw_feedback_add_rule(&g_fw, "fill", 0.5f, &k_pulse, ENI_FW_ADAPT_NONE, 0.1f) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "more", 0.5f, &k_pulse, ENI_FW_ADAPT_NONE, 0.1f) == ENI_ERR_OVERFLOW);
    CHECK(g_fw.rule_count == ENI_FW_FEEDBACK_MAX_RULES);
    eni_fw_feedback_shutdown(&g_fw);
    PASS();
}

/* A matching intent stimulates every output once and returns a feedback
 * event that carries the stimulation. */
static void test_fw_evaluate_delivers(void)
{
    TEST(fw_evaluate_delivers);
    eni_event_t out;
    CHECK(fw_setup() == 0);
    CHECK(eni_fw_feedback_add_output(&g_fw, &g_out0) == ENI_OK);
    CHECK(eni_fw_feedback_add_output(&g_fw, &g_out_none) == ENI_OK); /* no stimulate(): skipped */
    CHECK(eni_fw_feedback_add_output(&g_fw, &g_out1) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "grip", 0.6f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);

    CHECK(fw_eval("grip", 0.9f, 1000, &out) == ENI_OK);
    CHECK(g_out_calls[0] == 1 && g_out_calls[1] == 1);
    CHECK(fabsf(g_out_amp[0] - 0.8f) < 1e-6f && fabsf(g_out_amp[1] - 0.8f) < 1e-6f);
    CHECK(out.type == ENI_EVENT_FEEDBACK);
    CHECK(strcmp(out.source, "fw.feedback") == 0);
    CHECK(out.payload.feedback.type == ENI_STIM_HAPTIC);
    CHECK(out.payload.feedback.channel == 3);
    CHECK(fabsf(out.payload.feedback.amplitude - 0.8f) < 1e-6f);
    CHECK(out.payload.feedback.duration_ms == 50);
    CHECK(out.payload.feedback.frequency_hz == 20.0f);
    CHECK(g_fw.evaluations == 1);
    CHECK(g_fw.stimulations_delivered == 1);
    CHECK(g_fw.rules[0].trigger_count == 1);
    eni_fw_feedback_shutdown(&g_fw);
    PASS();
}

/* min_confidence is inclusive; below it, or another intent, is NOT_FOUND
 * and stimulates nothing. The first matching rule wins. */
static void test_fw_evaluate_matching(void)
{
    TEST(fw_evaluate_matching);
    eni_stim_params_t weak = k_pulse;
    eni_event_t out;
    weak.amplitude = 0.2f;
    CHECK(fw_setup() == 0);
    CHECK(eni_fw_feedback_add_output(&g_fw, &g_out0) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "grip", 0.9f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "grip", 0.5f, &weak, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);

    CHECK(fw_eval("release", 0.99f, 1000, &out) == ENI_ERR_NOT_FOUND);
    CHECK(fw_eval("gri", 0.99f, 1000, &out) == ENI_ERR_NOT_FOUND);
    CHECK(fw_eval("grip", 0.49f, 1000, &out) == ENI_ERR_NOT_FOUND);
    CHECK(g_out_calls[0] == 0);

    /* 0.5 reaches the second rule exactly; 0.9 the first. */
    CHECK(fw_eval("grip", 0.5f, 1000, &out) == ENI_OK);
    CHECK(fabsf(g_out_amp[0] - 0.2f) < 1e-6f);
    CHECK(fw_eval("grip", 0.9f, 1200, &out) == ENI_OK);
    CHECK(fabsf(g_out_amp[0] - 0.8f) < 1e-6f);
    CHECK(g_fw.rules[0].trigger_count == 1 && g_fw.rules[1].trigger_count == 1);
    CHECK(g_fw.evaluations == 5);
    CHECK(g_fw.stimulations_delivered == 2);
    eni_fw_feedback_shutdown(&g_fw);
    PASS();
}

/* CONFIDENCE scales by the confidence, never below 0.1; PERFORMANCE steps
 * the intensity down below 0.5, up above 0.8, and holds it in between and
 * at both edges, within 0.1..1.0. Global intensity multiplies on top. */
static void test_fw_adaptation(void)
{
    TEST(fw_adaptation);
    eni_event_t out;
    uint64_t t = 1000;
    CHECK(fw_setup() == 0);
    CHECK(eni_fw_feedback_add_output(&g_fw, &g_out0) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "conf", 0.0f, &k_pulse, ENI_FW_ADAPT_CONFIDENCE, 0.0f) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "perf", 0.0f, &k_pulse, ENI_FW_ADAPT_PERFORMANCE, 0.25f) == ENI_OK);

    CHECK(fw_eval("conf", 0.5f, t += 200, &out) == ENI_OK);
    CHECK(fabsf(g_out_amp[0] - 0.8f * 0.5f) < 1e-6f);
    CHECK(fw_eval("conf", 0.05f, t += 200, &out) == ENI_OK);
    CHECK(fabsf(g_out_amp[0] - 0.8f * 0.1f) < 1e-6f);

    static const struct { float conf; float intensity; } perf[] = {
        { 0.9f, 1.0f },   /* +0.25, clamped at 1.0 */
        { 0.3f, 0.75f },  /* below 0.5: -0.25 */
        { 0.5f, 0.75f },  /* 0.5 is not below 0.5: hold */
        { 0.8f, 0.75f },  /* 0.8 is not above 0.8: hold */
        { 0.6f, 0.75f },  /* in between: hold */
        { 0.81f, 1.0f },  /* above 0.8: +0.25 */
        { 0.1f, 0.75f }, { 0.1f, 0.5f }, { 0.1f, 0.25f },
        { 0.1f, 0.1f },   /* 0.0 clamped to 0.1 */
    };
    for (size_t i = 0; i < sizeof(perf) / sizeof(perf[0]); i++) {
        CHECK(fw_eval("perf", perf[i].conf, t += 200, &out) == ENI_OK);
        CHECK(fabsf(g_fw.rules[1].current_intensity - perf[i].intensity) < 1e-6f);
        CHECK(fabsf(g_out_amp[0] - 0.8f * perf[i].intensity) < 1e-6f);
    }

    eni_fw_feedback_set_intensity(&g_fw, 0.5f);
    CHECK(fw_eval("conf", 1.0f, t += 200, &out) == ENI_OK);
    CHECK(fabsf(out.payload.feedback.amplitude - 0.4f) < 1e-6f);
    eni_fw_feedback_shutdown(&g_fw);
    PASS();
}

static void test_fw_set_intensity_clamps(void)
{
    TEST(fw_set_intensity_clamps);
    CHECK(fw_setup() == 0);
    eni_fw_feedback_set_intensity(&g_fw, 0.25f);
    CHECK(g_fw.global_intensity == 0.25f);
    eni_fw_feedback_set_intensity(&g_fw, 2.0f);
    CHECK(g_fw.global_intensity == 1.0f);
    eni_fw_feedback_set_intensity(&g_fw, -1.0f);
    CHECK(g_fw.global_intensity == 0.0f);
    eni_fw_feedback_set_intensity(NULL, 0.5f);
    eni_fw_feedback_shutdown(&g_fw);
    eni_fw_feedback_set_intensity(&g_fw, 0.5f); /* ignored after shutdown */
    CHECK(g_fw.global_intensity == 0.0f);
    PASS();
}

/* The safety gate blocks an amplitude above max_amp and a second
 * stimulation inside the 100 ms minimum interval: nothing reaches the
 * outputs, the block is counted, the rule's trigger count is not. */
static void test_fw_safety_blocks(void)
{
    TEST(fw_safety_blocks);
    eni_stim_params_t strong = k_pulse;
    eni_event_t out;
    strong.amplitude = 1.5f;
    CHECK(fw_setup() == 0);
    CHECK(eni_fw_feedback_add_output(&g_fw, &g_out0) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "strong", 0.0f, &strong, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "grip", 0.0f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);

    CHECK(fw_eval("strong", 1.0f, 1000, &out) == ENI_ERR_PERMISSION);
    CHECK(g_out_calls[0] == 0);
    CHECK(g_fw.stimulations_blocked == 1);
    CHECK(g_fw.rules[0].trigger_count == 0);

    /* Half intensity brings 1.5 down to 0.75, which passes. */
    eni_fw_feedback_set_intensity(&g_fw, 0.5f);
    CHECK(fw_eval("strong", 1.0f, 1000, &out) == ENI_OK);
    CHECK(fabsf(g_out_amp[0] - 0.75f) < 1e-6f);
    eni_fw_feedback_set_intensity(&g_fw, 1.0f);

    CHECK(fw_eval("grip", 1.0f, 1050, &out) == ENI_ERR_PERMISSION); /* 50 ms later */
    CHECK(g_out_calls[0] == 1);
    CHECK(g_fw.stimulations_blocked == 2);
    CHECK(fw_eval("grip", 1.0f, 1100, &out) == ENI_OK);             /* 100 ms later */
    CHECK(g_out_calls[0] == 2);
    CHECK(g_fw.stimulations_delivered == 2);
    CHECK(g_fw.evaluations == 4);
    eni_fw_feedback_shutdown(&g_fw);
    PASS();
}

static void test_fw_evaluate_errors_and_enable(void)
{
    TEST(fw_evaluate_errors_and_enable);
    eni_event_t in, out;
    eni_event_init(&in, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&in, "grip", 0.9f);
    memset(&g_fw, 0, sizeof(g_fw));
    CHECK(eni_fw_feedback_evaluate(NULL, &in, &out, 1000) == ENI_ERR_INVALID);
    CHECK(eni_fw_feedback_evaluate(&g_fw, &in, &out, 1000) == ENI_ERR_INVALID);

    CHECK(fw_setup() == 0);
    CHECK(eni_fw_feedback_add_output(&g_fw, &g_out0) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "grip", 0.5f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);
    CHECK(eni_fw_feedback_evaluate(&g_fw, NULL, &out, 1000) == ENI_ERR_INVALID);
    CHECK(eni_fw_feedback_evaluate(&g_fw, &in, NULL, 1000) == ENI_ERR_INVALID);

    eni_event_t raw;
    eni_event_init(&raw, ENI_EVENT_RAW, "test");
    CHECK(eni_fw_feedback_evaluate(&g_fw, &raw, &out, 1000) == ENI_ERR_INVALID);
    CHECK(g_out_calls[0] == 0);

    eni_fw_feedback_enable(&g_fw, false);
    uint64_t before = g_fw.evaluations;
    CHECK(eni_fw_feedback_evaluate(&g_fw, &in, &out, 1000) == ENI_ERR_PERMISSION);
    CHECK(g_fw.evaluations == before); /* refused before evaluating */
    CHECK(g_out_calls[0] == 0);
    eni_fw_feedback_enable(&g_fw, true);
    CHECK(eni_fw_feedback_evaluate(&g_fw, &in, &out, 1000) == ENI_OK);
    CHECK(g_out_calls[0] == 1);
    eni_fw_feedback_enable(NULL, false);
    eni_fw_feedback_shutdown(&g_fw);
    eni_fw_feedback_enable(&g_fw, false); /* ignored after shutdown */
    CHECK(g_fw.enabled);
    PASS();
}

static void test_fw_remove_rule(void)
{
    TEST(fw_remove_rule);
    eni_event_t out;
    memset(&g_fw, 0, sizeof(g_fw));
    CHECK(eni_fw_feedback_remove_rule(NULL, 0) == ENI_ERR_INVALID);
    CHECK(eni_fw_feedback_remove_rule(&g_fw, 0) == ENI_ERR_INVALID);
    CHECK(fw_setup() == 0);
    CHECK(eni_fw_feedback_remove_rule(&g_fw, 0) == ENI_ERR_INVALID); /* no rules */
    CHECK(eni_fw_feedback_add_rule(&g_fw, "a", 0.0f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "b", 0.0f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "c", 0.0f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);
    CHECK(eni_fw_feedback_remove_rule(&g_fw, -1) == ENI_ERR_INVALID);
    CHECK(eni_fw_feedback_remove_rule(&g_fw, 3) == ENI_ERR_INVALID);
    CHECK(g_fw.rule_count == 3);

    CHECK(eni_fw_feedback_remove_rule(&g_fw, 1) == ENI_OK);
    CHECK(g_fw.rule_count == 2);
    CHECK(strcmp(g_fw.rules[0].trigger_intent, "a") == 0);
    CHECK(strcmp(g_fw.rules[1].trigger_intent, "c") == 0);
    CHECK(fw_eval("b", 1.0f, 1000, &out) == ENI_ERR_NOT_FOUND);
    CHECK(fw_eval("c", 1.0f, 1000, &out) == ENI_OK);
    /* Removing the last rule needs no shift. */
    CHECK(eni_fw_feedback_remove_rule(&g_fw, 1) == ENI_OK);
    CHECK(g_fw.rule_count == 1);
    CHECK(strcmp(g_fw.rules[0].trigger_intent, "a") == 0);
    eni_fw_feedback_shutdown(&g_fw);
    PASS();
}

/* Without outputs the controller still evaluates and reports the event. */
static void test_fw_no_outputs_event_only(void)
{
    TEST(fw_no_outputs_event_only);
    eni_event_t out;
    CHECK(fw_setup() == 0);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "grip", 0.0f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);
    CHECK(fw_eval("grip", 1.0f, 1000, &out) == ENI_OK);
    CHECK(out.type == ENI_EVENT_FEEDBACK);
    CHECK(fabsf(out.payload.feedback.amplitude - 0.8f) < 1e-6f);
    CHECK(g_out_calls[0] == 0 && g_out_calls[1] == 0);
    eni_fw_feedback_shutdown(&g_fw);
    PASS();
}

static void test_fw_shutdown(void)
{
    TEST(fw_shutdown);
    eni_event_t out;
    eni_fw_feedback_shutdown(NULL);
    CHECK(fw_setup() == 0);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "grip", 0.0f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);
    eni_fw_feedback_shutdown(&g_fw);
    CHECK(!g_fw.initialized);
    eni_fw_feedback_shutdown(&g_fw);
    CHECK(fw_eval("grip", 1.0f, 1000, &out) == ENI_ERR_INVALID);
    CHECK(eni_fw_feedback_add_rule(&g_fw, "x", 0.0f, &k_pulse, ENI_FW_ADAPT_NONE, 0.0f) == ENI_ERR_INVALID);
    CHECK(eni_fw_feedback_add_output(&g_fw, &g_out0) == ENI_ERR_INVALID);
    CHECK(eni_fw_feedback_remove_rule(&g_fw, 0) == ENI_ERR_INVALID);
    PASS();
}

int main(void)
{
    printf("=== ENI Feedback Controller Tests ===\n\n");
    test_feedback_init();
    test_feedback_init_null();
    test_feedback_init_nan_max();
    test_feedback_add_rule();
    test_feedback_add_rule_invalid();
    test_feedback_evaluate_match();
    test_feedback_event_header();
    test_feedback_evaluate_no_match();
    test_feedback_evaluate_low_confidence();
    test_feedback_evaluate_disabled();
    test_feedback_evaluate_wrong_type();
    test_feedback_evaluate_null();
    test_feedback_rule_overflow();
    test_feedback_shutdown_null();
    test_feedback_multiple_rules();
    test_fw_init_and_args();
    test_fw_add_output();
    test_fw_add_rule();
    test_fw_evaluate_delivers();
    test_fw_evaluate_matching();
    test_fw_adaptation();
    test_fw_set_intensity_clamps();
    test_fw_safety_blocks();
    test_fw_evaluate_errors_and_enable();
    test_fw_remove_rule();
    test_fw_no_outputs_event_only();
    test_fw_shutdown();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
