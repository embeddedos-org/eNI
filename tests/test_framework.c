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

static int g_nan_conf_stimulations = 0;

static eni_status_t nan_conf_stimulate(eni_stimulator_t *stim, const eni_stim_params_t *params)
{
    (void)stim; (void)params;
    g_nan_conf_stimulations++;
    return ENI_OK;
}

static const eni_stimulator_ops_t k_nan_conf_stim_ops = {
    .name = "nan_conf_mock",
    .stimulate = nan_conf_stimulate,
};

/* A NaN confidence is not >= any min_confidence, so it must not trigger. */
static void test_fw_feedback_nan_confidence_no_stim(void)
{
    TEST(fw_feedback_nan_confidence_no_stim);
    eni_fw_feedback_t fb;
    eni_stimulator_t stim;
    memset(&stim, 0, sizeof(stim));
    stim.ops = &k_nan_conf_stim_ops;
    eni_stim_params_t pulse = { ENI_STIM_HAPTIC, 0, 0.5f, 100, 10.0f, 0 };

    if (eni_fw_feedback_init(&fb, NULL, 1.0f, 1000) != ENI_OK) { FAIL("init failed"); return; }
    eni_fw_feedback_add_output(&fb, &stim);
    eni_fw_feedback_add_rule(&fb, "select", 0.80f, &pulse, ENI_FW_ADAPT_NONE, 0.0f);

    g_nan_conf_stimulations = 0;
    eni_event_t ev, fb_ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&ev, "select", NAN);
    eni_status_t rc = eni_fw_feedback_evaluate(&fb, &ev, &fb_ev, 10000);
    eni_fw_feedback_shutdown(&fb);
    if (rc != ENI_ERR_NOT_FOUND || g_nan_conf_stimulations != 0) {
        printf("rc=%s stimulations=%d ", eni_status_str(rc), g_nan_conf_stimulations);
        FAIL("a NaN confidence must not match a rule");
        return;
    }
    PASS();
}

int main(void)
{
    printf("=== ENI Framework Tests ===\n\n");
    test_stream_bus_empty();
    test_stream_bus_push_pop();
    test_router_classify();
    test_fw_feedback_init_nan_max();
    test_fw_feedback_nan_confidence_no_stim();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
