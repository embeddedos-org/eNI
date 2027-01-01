// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* dup, dup2, fileno */
#endif
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define fw_dup    _dup
#define fw_dup2   _dup2
#define fw_close  _close
#define fw_fileno _fileno
#else
#include <unistd.h>
#define fw_dup    dup
#define fw_dup2   dup2
#define fw_close  close
#define fw_fileno fileno
#endif
#include "eni/common.h"
#include "eni_fw/stream_bus.h"
#include "eni_fw/router.h"
#include "eni_fw/feedback.h"
#include "eni_fw/observability.h"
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

/* The part after the dot is nanoseconds: 5 ms must print as .005000000. */
static void test_audit_dump_timestamp(void)
{
    TEST(audit_dump_timestamp);
    static eni_fw_observability_t obs;
    eni_fw_observability_init(&obs, true, true, false);
    eni_fw_observability_audit(&obs, "select", "test", ENI_OK);
    obs.audit_log[0].timestamp.sec  = 1700000000u;
    obs.audit_log[0].timestamp.nsec = 5000000u;

    /* dump_audit() prints to stdout: send that to a file for the call. */
    FILE *out = tmpfile();
    if (!out) { FAIL("tmpfile failed"); return; }
    fflush(stdout);
    int saved = fw_dup(fw_fileno(stdout));
    if (saved < 0 || fw_dup2(fw_fileno(out), fw_fileno(stdout)) < 0) {
        fclose(out); FAIL("cannot redirect stdout"); return;
    }
    eni_fw_observability_dump_audit(&obs, 0);
    fflush(stdout);
    fw_dup2(saved, fw_fileno(stdout));
    fw_close(saved);

    char text[512];
    rewind(out);
    size_t n = fread(text, 1, sizeof(text) - 1, out);
    text[n] = '\0';
    fclose(out);
    if (!strstr(text, "[1700000000.005000000] select from test")) {
        printf("got: %s", text);
        FAIL("expected [1700000000.005000000]");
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
    test_audit_dump_timestamp();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
