// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdlib.h>
#include "eni/event.h"
#ifdef ENI_HAS_STIMULATOR
#include "eni/feedback.h"
#endif

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

static void test_feedback_event_type(void) {
    assert(ENI_EVENT_FEEDBACK == 4);
    PASS("feedback_event_type");
}

static void test_feedback_payload_init(void) {
    eni_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = ENI_EVENT_FEEDBACK;
    ev.payload.feedback.type = ENI_STIM_HAPTIC;
    ev.payload.feedback.channel = 3;
    ev.payload.feedback.amplitude = 0.5f;
    ev.payload.feedback.duration_ms = 200;
    ev.payload.feedback.frequency_hz = 100.0f;

    assert(ev.type == ENI_EVENT_FEEDBACK);
    assert(ev.payload.feedback.type == ENI_STIM_HAPTIC);
    assert(ev.payload.feedback.channel == 3);
    assert(ev.payload.feedback.amplitude > 0.4f && ev.payload.feedback.amplitude < 0.6f);
    assert(ev.payload.feedback.duration_ms == 200);
    assert(ev.payload.feedback.frequency_hz > 99.0f && ev.payload.feedback.frequency_hz < 101.0f);
    PASS("feedback_payload_init");
}

static void test_feedback_union_access(void) {
    eni_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = ENI_EVENT_FEEDBACK;
    ev.payload.feedback.type = ENI_STIM_NEURAL;
    ev.payload.feedback.amplitude = 1.5f;

    /* Verify feedback doesn't corrupt when reading the correct union member */
    assert(ev.payload.feedback.type == ENI_STIM_NEURAL);
    assert(ev.payload.feedback.amplitude > 1.4f);
    PASS("feedback_union_access");
}

static void test_stim_type_enum_values(void) {
    assert(ENI_STIM_VISUAL == 0);
    assert(ENI_STIM_AUDITORY == 1);
    assert(ENI_STIM_HAPTIC == 2);
    assert(ENI_STIM_NEURAL == 3);
    assert(ENI_STIM_TACS == 4);
    assert(ENI_STIM_TDCS == 5);
    PASS("stim_type_enum_values");
}

static void test_feedback_all_stim_types(void) {
    eni_stim_type_t types[] = {
        ENI_STIM_VISUAL, ENI_STIM_AUDITORY, ENI_STIM_HAPTIC,
        ENI_STIM_NEURAL, ENI_STIM_TACS, ENI_STIM_TDCS
    };
    for (int i = 0; i < 6; i++) {
        eni_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = ENI_EVENT_FEEDBACK;
        ev.payload.feedback.type = types[i];
        assert(ev.payload.feedback.type == types[i]);
    }
    PASS("feedback_all_stim_types");
}

#ifdef ENI_HAS_STIMULATOR
/* ---- eni_feedback_controller_* (common/src/feedback.c) ----
 * test_fw_feedback.c covers init, NULL arguments, a NaN ceiling, the rule
 * overflow, one match, one miss, low confidence, disabled and wrong type.
 * These cover the rest: the confidence boundary, rule order and
 * fallthrough, inactive rules, intent matching, every safety refusal, a
 * failing stimulator, and what is (not) written or recorded on each path.
 * NaN rules are left out: PR #196 covers them. The event header fields
 * (id, version, timestamp) are left out: open PR #458 changes them. */

#define CHECK(cond) do { if (!(cond)) { \
    printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); exit(1); } } while (0)

static int g_stim_calls;
static int g_shutdown_calls;
static eni_status_t g_stim_result;
static eni_stim_params_t g_stim_last;

static eni_status_t fake_stimulate(eni_stimulator_t *stim, const eni_stim_params_t *params)
{
    (void)stim;
    g_stim_calls++;
    g_stim_last = *params;
    return g_stim_result;
}

static void fake_shutdown(eni_stimulator_t *stim) { (void)stim; g_shutdown_calls++; }

static const eni_stimulator_ops_t fake_ops = {
    .name = "fake", .stimulate = fake_stimulate, .shutdown = fake_shutdown,
};
static const eni_stimulator_ops_t no_stimulate_ops = { .name = "none" };

static eni_stimulator_t g_stim = { .name = "fake", .ops = &fake_ops };

static void reset_fake(void)
{
    g_stim_calls = 0;
    g_shutdown_calls = 0;
    g_stim_result = ENI_OK;
    memset(&g_stim_last, 0, sizeof(g_stim_last));
}

static eni_stim_params_t params(float amp, uint32_t dur_ms, uint8_t channel)
{
    eni_stim_params_t p;
    memset(&p, 0, sizeof(p));
    p.type = ENI_STIM_HAPTIC;
    p.channel = channel;
    p.amplitude = amp;
    p.duration_ms = dur_ms;
    p.frequency_hz = 40.0f;
    return p;
}

static eni_event_t intent(const char *name, float conf)
{
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "test");
    strncpy(ev.payload.intent.name, name, sizeof(ev.payload.intent.name) - 1);
    ev.payload.intent.name[sizeof(ev.payload.intent.name) - 1] = '\0';
    ev.payload.intent.confidence = conf;
    return ev;
}

static void setup(eni_feedback_controller_t *c, eni_stimulator_t *stim)
{
    reset_fake();
    CHECK(eni_feedback_controller_init(c, stim, 1.5f, 1000) == ENI_OK);
}

static void test_ctrl_init_clamps_and_resets(void)
{
    eni_feedback_controller_t c;
    eni_stim_params_t p = params(0.5f, 100, 0);
    setup(&c, &g_stim);
    CHECK(c.enabled);
    CHECK(c.stimulator == &g_stim);
    CHECK(c.safety.max_amplitude == 1.5f);
    CHECK(c.safety.max_duration_ms == 1000);
    CHECK(c.safety.min_interval_ms == 1000);
    CHECK(c.safety.max_daily_count == 100);

    CHECK(eni_feedback_controller_add_rule(&c, "a", 0.5f, &p) == ENI_OK);
    /* Above the absolute limits: clamped, not refused */
    CHECK(eni_feedback_controller_init(&c, NULL, 9.0f, 4000000) == ENI_OK);
    CHECK(c.rule_count == 0);
    CHECK(c.stimulator == NULL);
    CHECK(c.safety.max_amplitude == ENI_STIM_ABSOLUTE_MAX_AMPLITUDE);
    CHECK(c.safety.max_duration_ms == ENI_STIM_ABSOLUTE_MAX_DURATION_MS);
    PASS("ctrl_init_clamps_and_resets");
}

static void test_ctrl_add_rule_copies(void)
{
    eni_feedback_controller_t c;
    eni_stim_params_t p = params(0.7f, 250, 3);
    char long_name[100];
    memset(long_name, 'x', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';
    setup(&c, &g_stim);

    CHECK(eni_feedback_controller_add_rule(&c, "focus", 0.25f, &p) == ENI_OK);
    p.amplitude = 1.9f; /* the rule keeps its own copy */
    CHECK(c.rule_count == 1);
    CHECK(strcmp(c.rules[0].trigger_intent, "focus") == 0);
    CHECK(c.rules[0].min_confidence == 0.25f);
    CHECK(c.rules[0].response.amplitude == 0.7f);
    CHECK(c.rules[0].response.channel == 3);
    CHECK(c.rules[0].active);

    CHECK(eni_feedback_controller_add_rule(&c, long_name, 0.0f, &p) == ENI_OK);
    CHECK(strlen(c.rules[1].trigger_intent) == sizeof(c.rules[1].trigger_intent) - 1);
    PASS("ctrl_add_rule_copies");
}

static void test_ctrl_capacity_last_rule_usable(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    char name[16];
    eni_stim_params_t p = params(0.5f, 100, 0);
    setup(&c, &g_stim);
    for (int i = 0; i < ENI_FEEDBACK_MAX_RULES; i++) {
        snprintf(name, sizeof(name), "r%d", i);
        p.channel = (uint8_t)i;
        CHECK(eni_feedback_controller_add_rule(&c, name, 0.0f, &p) == ENI_OK);
    }
    CHECK(eni_feedback_controller_add_rule(&c, "extra", 0.0f, &p) == ENI_ERR_OVERFLOW);
    CHECK(c.rule_count == ENI_FEEDBACK_MAX_RULES);

    eni_event_t ev = intent("r7", 0.1f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_OK);
    CHECK(fb.payload.feedback.channel == 7);
    ev = intent("extra", 1.0f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 5000) == ENI_ERR_NOT_FOUND);
    PASS("ctrl_capacity_last_rule_usable");
}

static void test_ctrl_confidence_boundary(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    eni_stim_params_t p = params(0.5f, 100, 0);
    setup(&c, &g_stim);
    CHECK(eni_feedback_controller_add_rule(&c, "go", 0.6f, &p) == ENI_OK);

    eni_event_t ev = intent("go", 0.59999996f) /* the float just below 0.6f */;
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_ERR_NOT_FOUND);
    CHECK(g_stim_calls == 0);
    ev = intent("go", 0.6f); /* equal passes: >= */
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_OK);
    CHECK(g_stim_calls == 1);

    /* min_confidence 0 accepts confidence 0 */
    setup(&c, &g_stim);
    CHECK(eni_feedback_controller_add_rule(&c, "rest", 0.0f, &p) == ENI_OK);
    ev = intent("rest", 0.0f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_OK);
    PASS("ctrl_confidence_boundary");
}

static void test_ctrl_rule_order_and_fallthrough(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    eni_stim_params_t strict = params(0.4f, 100, 1);
    eni_stim_params_t loose = params(0.8f, 200, 2);
    eni_stim_params_t later = params(1.2f, 300, 3);
    setup(&c, &g_stim);
    CHECK(eni_feedback_controller_add_rule(&c, "go", 0.9f, &strict) == ENI_OK);
    CHECK(eni_feedback_controller_add_rule(&c, "go", 0.5f, &loose) == ENI_OK);
    CHECK(eni_feedback_controller_add_rule(&c, "go", 0.1f, &later) == ENI_OK);

    /* 0.7 fails the first rule, matches the second; the third is not reached */
    eni_event_t ev = intent("go", 0.7f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_OK);
    CHECK(fb.payload.feedback.channel == 2);
    CHECK(g_stim_calls == 1 && g_stim_last.channel == 2);

    /* 0.95 passes the first rule, which wins */
    ev = intent("go", 0.95f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 1000) == ENI_OK);
    CHECK(fb.payload.feedback.channel == 1);

    /* An inactive rule is skipped */
    c.rules[0].active = false;
    c.rules[1].active = false;
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 2000) == ENI_OK);
    CHECK(fb.payload.feedback.channel == 3);
    c.rules[2].active = false;
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 3000) == ENI_ERR_NOT_FOUND);
    PASS("ctrl_rule_order_and_fallthrough");
}

static void test_ctrl_intent_match_is_exact(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    eni_stim_params_t p = params(0.5f, 100, 0);
    const char *misses[] = { "Focus", "focu", "focus ", "focused", "" };
    setup(&c, &g_stim);
    CHECK(eni_feedback_controller_add_rule(&c, "focus", 0.0f, &p) == ENI_OK);
    for (size_t i = 0; i < sizeof(misses) / sizeof(misses[0]); i++) {
        eni_event_t ev = intent(misses[i], 1.0f);
        CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_ERR_NOT_FOUND);
    }
    CHECK(g_stim_calls == 0);

    /* A trigger longer than 63 characters matches the 63-character name */
    char long_name[100], cut[64];
    memset(long_name, 'k', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';
    memset(cut, 'k', sizeof(cut) - 1);
    cut[sizeof(cut) - 1] = '\0';
    CHECK(eni_feedback_controller_add_rule(&c, long_name, 0.0f, &p) == ENI_OK);
    eni_event_t ev = intent(cut, 1.0f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_OK);
    PASS("ctrl_intent_match_is_exact");
}

static void test_ctrl_feedback_event_contents(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    eni_stim_params_t p = params(1.25f, 750, 9);
    p.type = ENI_STIM_TACS;
    p.frequency_hz = 10.5f;
    setup(&c, &g_stim);
    CHECK(eni_feedback_controller_add_rule(&c, "go", 0.5f, &p) == ENI_OK);

    memset(&fb, 0xAB, sizeof(fb));
    eni_event_t ev = intent("go", 0.9f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 42) == ENI_OK);
    CHECK(fb.type == ENI_EVENT_FEEDBACK);
    CHECK(fb.payload.feedback.type == ENI_STIM_TACS);
    CHECK(fb.payload.feedback.channel == 9);
    CHECK(fb.payload.feedback.amplitude == 1.25f);
    CHECK(fb.payload.feedback.duration_ms == 750);
    CHECK(fb.payload.feedback.frequency_hz == 10.5f);
    CHECK(strcmp(fb.source, "feedback_ctrl") == 0);
    /* The stimulator got the rule's parameters */
    CHECK(g_stim_last.type == ENI_STIM_TACS && g_stim_last.amplitude == 1.25f);
    CHECK(g_stim_last.duration_ms == 750 && g_stim_last.channel == 9);
    /* The delivery was recorded at the time given */
    CHECK(c.safety.total_count == 1 && c.safety.daily_count == 1);
    CHECK(c.safety.last_stim_time_ms == 42);
    PASS("ctrl_feedback_event_contents");
}

static void check_untouched(const eni_event_t *fb)
{
    const unsigned char *b = (const unsigned char *)fb;
    for (size_t i = 0; i < sizeof(*fb); i++) CHECK(b[i] == 0xAB);
}

static void test_ctrl_safety_refusals(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    eni_stim_params_t too_strong = params(1.6f, 100, 0);  /* max 1.5 */
    eni_stim_params_t too_long = params(0.5f, 1001, 0);   /* max 1000 ms */
    eni_stim_params_t at_limits = params(1.5f, 1000, 0);
    setup(&c, &g_stim);
    CHECK(eni_feedback_controller_add_rule(&c, "strong", 0.0f, &too_strong) == ENI_OK);
    CHECK(eni_feedback_controller_add_rule(&c, "long", 0.0f, &too_long) == ENI_OK);
    CHECK(eni_feedback_controller_add_rule(&c, "ok", 0.0f, &at_limits) == ENI_OK);

    eni_event_t ev = intent("strong", 1.0f);
    memset(&fb, 0xAB, sizeof(fb));
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_ERR_PERMISSION);
    check_untouched(&fb);
    ev = intent("long", 1.0f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_ERR_PERMISSION);
    check_untouched(&fb);
    CHECK(g_stim_calls == 0);
    CHECK(c.safety.total_count == 0);

    /* A refused rule does not fall through to a later matching rule */
    eni_stim_params_t weak = params(0.1f, 10, 5);
    CHECK(eni_feedback_controller_add_rule(&c, "strong", 0.0f, &weak) == ENI_OK);
    ev = intent("strong", 1.0f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_ERR_PERMISSION);
    CHECK(g_stim_calls == 0);

    /* Exactly at both limits is allowed */
    ev = intent("ok", 1.0f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 5000) == ENI_OK);
    CHECK(g_stim_calls == 1);
    PASS("ctrl_safety_refusals");
}

static void test_ctrl_rate_limit_and_daily_cap(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    eni_stim_params_t p = params(0.5f, 100, 0);
    setup(&c, &g_stim);
    CHECK(eni_feedback_controller_add_rule(&c, "go", 0.0f, &p) == ENI_OK);
    eni_event_t ev = intent("go", 1.0f);

    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 10000) == ENI_OK);
    /* The controller's interval is 1000 ms */
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 10999) == ENI_ERR_PERMISSION);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 9000) == ENI_ERR_PERMISSION);
    CHECK(c.safety.total_count == 1);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 11000) == ENI_OK);
    CHECK(c.safety.total_count == 2 && c.safety.last_stim_time_ms == 11000);

    /* ... and the daily cap is 100 */
    uint64_t t = 11000;
    for (int i = 2; i < 100; i++) {
        t += 1000;
        CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, t) == ENI_OK);
    }
    CHECK(c.safety.daily_count == 100);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, t + 1000) == ENI_ERR_PERMISSION);
    CHECK(g_stim_calls == 100);
    eni_stim_safety_reset_daily(&c.safety);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, t + 1000) == ENI_OK);
    PASS("ctrl_rate_limit_and_daily_cap");
}

static void test_ctrl_stimulator_failure(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    eni_stim_params_t p = params(0.5f, 100, 0);
    setup(&c, &g_stim);
    CHECK(eni_feedback_controller_add_rule(&c, "go", 0.0f, &p) == ENI_OK);
    eni_event_t ev = intent("go", 1.0f);

    g_stim_result = ENI_ERR_IO;
    memset(&fb, 0xAB, sizeof(fb));
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 1000) == ENI_ERR_IO);
    CHECK(g_stim_calls == 1);
    check_untouched(&fb);
    /* Not recorded: the next attempt is not rate limited */
    CHECK(c.safety.total_count == 0 && c.safety.daily_count == 0);
    g_stim_result = ENI_OK;
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 1001) == ENI_OK);
    CHECK(c.safety.total_count == 1);
    PASS("ctrl_stimulator_failure");
}

static void test_ctrl_without_stimulate_op(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    eni_stim_params_t p = params(0.5f, 100, 4);
    eni_stimulator_t no_ops = { .name = "no_ops", .ops = NULL };
    eni_stimulator_t no_stim = { .name = "no_stim", .ops = &no_stimulate_ops };
    eni_stimulator_t *stims[] = { NULL, &no_ops, &no_stim };
    for (size_t i = 0; i < 3; i++) {
        setup(&c, stims[i]);
        CHECK(eni_feedback_controller_add_rule(&c, "go", 0.0f, &p) == ENI_OK);
        eni_event_t ev = intent("go", 1.0f);
        CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_OK);
        CHECK(fb.type == ENI_EVENT_FEEDBACK && fb.payload.feedback.channel == 4);
        CHECK(c.safety.total_count == 1);
        eni_feedback_controller_shutdown(&c); /* no shutdown op: no crash */
        CHECK(!c.enabled);
    }
    PASS("ctrl_without_stimulate_op");
}

static void test_ctrl_shutdown(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    eni_stim_params_t p = params(0.5f, 100, 0);
    setup(&c, &g_stim);
    CHECK(eni_feedback_controller_add_rule(&c, "go", 0.0f, &p) == ENI_OK);

    eni_feedback_controller_shutdown(&c);
    CHECK(g_shutdown_calls == 1);
    CHECK(!c.enabled);
    eni_event_t ev = intent("go", 1.0f);
    CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_ERR_PERMISSION);
    CHECK(g_stim_calls == 0);
    PASS("ctrl_shutdown");
}

static void test_ctrl_wrong_event_types(void)
{
    eni_feedback_controller_t c;
    eni_event_t fb;
    eni_stim_params_t p = params(0.5f, 100, 0);
    eni_event_type_t types[] = { ENI_EVENT_FEATURES, ENI_EVENT_RAW,
                                 ENI_EVENT_CONTROL, ENI_EVENT_FEEDBACK };
    setup(&c, &g_stim);
    CHECK(eni_feedback_controller_add_rule(&c, "go", 0.0f, &p) == ENI_OK);
    for (size_t i = 0; i < 4; i++) {
        eni_event_t ev = intent("go", 1.0f);
        ev.type = types[i];
        CHECK(eni_feedback_controller_evaluate(&c, &ev, &fb, 0) == ENI_ERR_INVALID);
    }
    CHECK(g_stim_calls == 0);
    PASS("ctrl_wrong_event_types");
}
#endif /* ENI_HAS_STIMULATOR */

int main(void) {
    printf("=== ENI Event Feedback Tests ===\n");
    test_feedback_event_type();
    test_feedback_payload_init();
    test_feedback_union_access();
    test_stim_type_enum_values();
    test_feedback_all_stim_types();
#ifdef ENI_HAS_STIMULATOR
    test_ctrl_init_clamps_and_resets();
    test_ctrl_add_rule_copies();
    test_ctrl_capacity_last_rule_usable();
    test_ctrl_confidence_boundary();
    test_ctrl_rule_order_and_fallthrough();
    test_ctrl_intent_match_is_exact();
    test_ctrl_feedback_event_contents();
    test_ctrl_safety_refusals();
    test_ctrl_rate_limit_and_daily_cap();
    test_ctrl_stimulator_failure();
    test_ctrl_without_stimulate_op();
    test_ctrl_shutdown();
    test_ctrl_wrong_event_types();
#endif
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
