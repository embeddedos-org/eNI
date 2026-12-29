// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "eni_fw/stream_bus.h"
#include "eni_fw/provider_manager.h"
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

/* A provider that has data on every poll. */
static eni_status_t busy_poll(eni_provider_t *prov, eni_event_t *ev)
{
    return eni_event_init(ev, ENI_EVENT_CONTROL, prov->name);
}

static const eni_provider_ops_t busy_ops = { .name = "busy", .poll = busy_poll };

static void test_provider_manager_poll_any_is_fair(void)
{
    TEST(provider_manager_poll_any_is_fair);
    static eni_fw_provider_manager_t mgr;
    eni_fw_provider_manager_init(&mgr);
    eni_fw_provider_manager_add(&mgr, &busy_ops, "a", NULL);
    eni_fw_provider_manager_add(&mgr, &busy_ops, "b", NULL);
    eni_fw_provider_manager_add(&mgr, &busy_ops, "c", NULL);
    eni_fw_provider_manager_start_all(&mgr);

    int served[3] = { 0, 0, 0 };
    for (int n = 0; n < 9; n++) {
        eni_event_t ev;
        int idx = -1;
        if (eni_fw_provider_manager_poll_any(&mgr, &ev, &idx) != ENI_OK || idx < 0 || idx > 2) {
            FAIL("poll_any returned no event"); return;
        }
        served[idx]++;
    }
    eni_fw_provider_manager_shutdown(&mgr);
    if (served[0] != 3 || served[1] != 3 || served[2] != 3) {
        printf("events per provider: %d %d %d ", served[0], served[1], served[2]);
        FAIL("expected 3 from each");
        return;
    }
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

int main(void)
{
    printf("=== ENI Framework Tests ===\n\n");
    test_stream_bus_empty();
    test_stream_bus_push_pop();
    test_provider_manager_poll_any_is_fair();
    test_router_classify();
    test_fw_feedback_init_nan_max();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
