// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "eni_fw/stream_bus.h"
#include "eni_fw/router.h"
#include "eni_fw/feedback.h"
#include "eni_fw/health.h"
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

static eni_health_status_t fixed_health(void *ctx)
{
    return *(const eni_health_status_t *)ctx;
}

static void test_health_unknown_is_not_healthy(void)
{
    TEST(health_unknown_is_not_healthy);
    static const struct { eni_health_status_t a, b, want; } cases[] = {
        { ENI_HEALTH_UNKNOWN,   ENI_HEALTH_UNKNOWN,  ENI_HEALTH_UNKNOWN },
        { ENI_HEALTH_HEALTHY,   ENI_HEALTH_UNKNOWN,  ENI_HEALTH_UNKNOWN },
        { ENI_HEALTH_UNKNOWN,   ENI_HEALTH_HEALTHY,  ENI_HEALTH_UNKNOWN },
        { ENI_HEALTH_HEALTHY,   ENI_HEALTH_HEALTHY,  ENI_HEALTH_HEALTHY },
        { ENI_HEALTH_UNKNOWN,   ENI_HEALTH_DEGRADED, ENI_HEALTH_DEGRADED },
        { ENI_HEALTH_UNHEALTHY, ENI_HEALTH_UNKNOWN,  ENI_HEALTH_UNHEALTHY },
        { ENI_HEALTH_UNHEALTHY, ENI_HEALTH_DEGRADED, ENI_HEALTH_UNHEALTHY },
    };
    eni_health_monitor_t hm;
    eni_health_status_t a, b;
    eni_health_report_t report;
    if (eni_health_monitor_init(&hm, 0) != ENI_OK) { FAIL("init failed"); return; }
    eni_health_monitor_register(&hm, "a", fixed_health, &a, 0);
    eni_health_monitor_register(&hm, "b", fixed_health, &b, 0);

    const char *wrong = NULL;
    if (eni_health_monitor_get_status(&hm) != ENI_HEALTH_UNKNOWN)
        wrong = "no check has run: expected UNKNOWN";
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]) && !wrong; i++) {
        a = cases[i].a;
        b = cases[i].b;
        eni_health_monitor_tick(&hm);
        eni_health_monitor_get_report(&hm, &report);
        if (eni_health_monitor_get_status(&hm) != cases[i].want) wrong = "wrong combined status";
        else if (report.overall != cases[i].want) wrong = "report disagrees with get_status";
    }
    eni_health_monitor_destroy(&hm);
    if (wrong) { FAIL(wrong); return; }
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
    test_health_unknown_is_not_healthy();
    test_router_classify();
    test_fw_feedback_init_nan_max();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
