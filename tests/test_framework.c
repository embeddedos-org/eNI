// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "eni_fw/stream_bus.h"
#include "eni_fw/router.h"
#include "eni_fw/feedback.h"
#include <math.h>

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static eni_fw_stream_bus_t g_bus;

static void test_stream_bus_empty(void)
{
    TEST(stream_bus_empty);
    eni_fw_stream_bus_init(&g_bus);
    if (!eni_fw_stream_bus_empty(&g_bus)) { FAIL("should be empty"); return; }
    PASS();
}

static void test_stream_bus_push_pop(void)
{
    TEST(stream_bus_push_pop);
    eni_fw_stream_bus_init(&g_bus);
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&ev, "move_left", 0.9f);
    eni_fw_stream_bus_push(&g_bus, &ev);
    eni_event_t popped;
    eni_fw_stream_bus_pop(&g_bus, &popped);
    if (popped.type != ENI_EVENT_INTENT) { FAIL("wrong type"); return; }
    PASS();
}

static void test_router_classify(void)
{
    TEST(router_classify);
    eni_fw_router_t router;
    eni_fw_router_init(&router);
    eni_fw_router_add_rule(&router, ENI_EVENT_CONTROL, ENI_ROUTE_CRITICAL, 10, true);
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_CONTROL, "test");
    eni_route_priority_t pri = eni_fw_router_classify(&router, &ev);
    if (pri != ENI_ROUTE_CRITICAL) { FAIL("should be critical"); return; }
    PASS();
}

static void test_fw_feedback_init_nan_max(void)
{
    TEST(fw_feedback_init_nan_max);
    eni_fw_feedback_t fb;
    eni_status_t rc = eni_fw_feedback_init(&fb, NULL, NAN, 1000);
    if (rc != ENI_ERR_CONFIG) { FAIL("should reject a NaN max_amp with ENI_ERR_CONFIG"); return; }
    if (fb.initialized) { FAIL("should not be initialized"); return; }
    rc = eni_fw_feedback_init(&fb, NULL, 1.0f, 1000);
    if (rc != ENI_OK) { FAIL("a finite max_amp should still initialize"); return; }
    eni_fw_feedback_shutdown(&fb);
    PASS();
}

/* ── Framework feedback: delivery accounting ── */
static int g_fw_stim_calls = 0;

static eni_status_t fw_stim_fail(eni_stimulator_t *stim, const eni_stim_params_t *params)
{
    (void)stim; (void)params;
    g_fw_stim_calls++;
    return ENI_ERR_IO;
}

static eni_status_t fw_stim_ok(eni_stimulator_t *stim, const eni_stim_params_t *params)
{
    (void)stim; (void)params;
    g_fw_stim_calls++;
    return ENI_OK;
}

static const eni_stimulator_ops_t k_fw_fail_ops = { .name = "fail", .stimulate = fw_stim_fail };
static const eni_stimulator_ops_t k_fw_ok_ops   = { .name = "ok",   .stimulate = fw_stim_ok };

static void fw_feedback_setup(eni_fw_feedback_t *fb)
{
    eni_stim_params_t pulse;
    memset(&pulse, 0, sizeof(pulse));
    pulse.amplitude    = 0.5f;
    pulse.duration_ms  = 10;
    pulse.frequency_hz = 10.0f;
    eni_fw_feedback_init(fb, NULL, 1.0f, 1000);
    eni_fw_feedback_add_rule(fb, "select", 0.5f, &pulse, ENI_FW_ADAPT_NONE, 0.0f);
}

static void test_fw_feedback_all_outputs_fail(void)
{
    TEST(fw_feedback_all_outputs_fail);
    eni_fw_feedback_t fb;
    eni_stimulator_t stim = { .name = "fail", .ops = &k_fw_fail_ops, .active = true };
    fw_feedback_setup(&fb);
    eni_fw_feedback_add_output(&fb, &stim);

    eni_event_t intent, out;
    eni_event_init(&intent, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&intent, "select", 0.9f);
    memset(&out, 0, sizeof(out));

    g_fw_stim_calls = 0;
    eni_status_t rc = eni_fw_feedback_evaluate(&fb, &intent, &out, 1000);
    if (g_fw_stim_calls != 1) { FAIL("stimulator was not called"); eni_fw_feedback_shutdown(&fb); return; }
    if (rc == ENI_OK) { FAIL("returned ENI_OK although no output accepted the stimulation"); eni_fw_feedback_shutdown(&fb); return; }
    if (fb.stimulations_delivered != 0) { FAIL("counted a stimulation that was never delivered"); eni_fw_feedback_shutdown(&fb); return; }
    if (out.type == ENI_EVENT_FEEDBACK) { FAIL("emitted a feedback event for an undelivered stimulation"); eni_fw_feedback_shutdown(&fb); return; }
    if (fb.rules[0].trigger_count != 0) { FAIL("rule trigger_count advanced"); eni_fw_feedback_shutdown(&fb); return; }
    eni_fw_feedback_shutdown(&fb);
    PASS();
}

static void test_fw_feedback_failed_delivery_keeps_rate_budget(void)
{
    TEST(fw_feedback_failed_delivery_keeps_budget);
    eni_fw_feedback_t fb;
    eni_stimulator_t stim = { .name = "fail", .ops = &k_fw_fail_ops, .active = true };
    fw_feedback_setup(&fb);
    eni_fw_feedback_add_output(&fb, &stim);

    eni_event_t intent, out;
    eni_event_init(&intent, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&intent, "select", 0.9f);

    /* A failed attempt must not be recorded in the safety history, so a
     * retry right after it (once the output recovers) is still allowed. */
    eni_fw_feedback_evaluate(&fb, &intent, &out, 1000);
    stim.ops = &k_fw_ok_ops;
    eni_status_t rc = eni_fw_feedback_evaluate(&fb, &intent, &out, 1001);
    if (rc != ENI_OK) { FAIL("retry after a failed delivery was blocked"); eni_fw_feedback_shutdown(&fb); return; }
    if (fb.stimulations_delivered != 1) { FAIL("expected exactly one delivered stimulation"); eni_fw_feedback_shutdown(&fb); return; }
    eni_fw_feedback_shutdown(&fb);
    PASS();
}

static void test_fw_feedback_one_output_succeeds(void)
{
    TEST(fw_feedback_one_output_succeeds);
    eni_fw_feedback_t fb;
    eni_stimulator_t bad  = { .name = "fail", .ops = &k_fw_fail_ops, .active = true };
    eni_stimulator_t good = { .name = "ok",   .ops = &k_fw_ok_ops,   .active = true };
    fw_feedback_setup(&fb);
    eni_fw_feedback_add_output(&fb, &bad);
    eni_fw_feedback_add_output(&fb, &good);

    eni_event_t intent, out;
    eni_event_init(&intent, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&intent, "select", 0.9f);
    eni_status_t rc = eni_fw_feedback_evaluate(&fb, &intent, &out, 1000);
    if (rc != ENI_OK) { FAIL("one accepting output should be enough"); eni_fw_feedback_shutdown(&fb); return; }
    if (out.type != ENI_EVENT_FEEDBACK) { FAIL("no feedback event"); eni_fw_feedback_shutdown(&fb); return; }
    if (fb.stimulations_delivered != 1) { FAIL("delivered count should be 1"); eni_fw_feedback_shutdown(&fb); return; }
    eni_fw_feedback_shutdown(&fb);
    PASS();
}

int main(void)
{
    printf("=== ENI Framework Tests ===\n\n");
    test_stream_bus_empty();
    test_stream_bus_push_pop();
    test_router_classify();
    test_fw_feedback_init_nan_max();
    test_fw_feedback_all_outputs_fail();
    test_fw_feedback_failed_delivery_keeps_rate_budget();
    test_fw_feedback_one_output_succeeds();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
