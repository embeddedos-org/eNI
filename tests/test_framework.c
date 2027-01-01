// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "eni_fw/stream_bus.h"
#include "eni_fw/router.h"
#include "eni_fw/feedback.h"
#include "eni_fw/service.h"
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

/* A provider whose poll returns whatever the test asks for. */
static eni_status_t g_poll_status;

static eni_status_t status_poll(eni_provider_t *prov, eni_event_t *ev)
{
    if (g_poll_status != ENI_OK) return g_poll_status;
    return eni_event_init(ev, ENI_EVENT_CONTROL, prov->name);
}

static const eni_provider_ops_t status_ops = { .name = "status", .poll = status_poll };

static void test_service_reports_provider_error(void)
{
    TEST(service_reports_provider_error);
    static eni_fw_service_t svc;
    eni_config_t cfg;
    eni_config_load_defaults(&cfg, ENI_VARIANT_FRAMEWORK);
    if (eni_fw_service_init(&svc, &cfg) != ENI_OK ||
        eni_fw_service_add_provider(&svc, &status_ops, "p") != ENI_OK ||
        eni_fw_service_start(&svc) != ENI_OK) {
        FAIL("service did not start"); return;
    }
    static const eni_status_t polls[] = { ENI_OK, ENI_ERR_TIMEOUT, ENI_ERR_CONNECT, ENI_OK };
    static const eni_status_t want[]  = { ENI_OK, ENI_OK,          ENI_ERR_CONNECT, ENI_OK };
    eni_status_t got = ENI_OK;
    size_t i;
    for (i = 0; i < sizeof(polls) / sizeof(polls[0]); i++) {
        g_poll_status = polls[i];
        got = eni_fw_service_tick(&svc);
        if (got != want[i]) break;
    }
    eni_fw_service_shutdown(&svc);
    if (i < sizeof(polls) / sizeof(polls[0])) {
        printf("poll %s, tick %s ", eni_status_str(polls[i]), eni_status_str(got));
        FAIL("a provider error should reach the caller of tick");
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
    test_service_reports_provider_error();
    test_router_classify();
    test_fw_feedback_init_nan_max();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
