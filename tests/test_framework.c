// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "eni_fw/stream_bus.h"
#include "eni_fw/router.h"
#include "eni_fw/feedback.h"
#ifdef ENI_HAS_DSP
#include "eni_fw/signal_processor.h"
#endif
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

#ifdef ENI_HAS_DSP
/* The processor holds 256 channels of epochs and filter state: keep it off
 * the stack. */
static eni_fw_signal_processor_t g_sp;

/* artifact_threshold is an amplitude (it is what eni_dsp_artifact_detect()
 * compares |x| against); a 1000-unit spike in an epoch with threshold 100
 * trips the blink, muscle and movement detectors (severity 1.0) and must
 * be rejected. A clean 10-unit sine must not be. */
static void test_fw_sp_rejects_artifact_epoch(void)
{
    TEST(fw_sp_rejects_artifact_epoch);
    float epoch[64];
    eni_dsp_features_t feat;

    if (eni_fw_signal_processor_init(&g_sp, 1, 64, 256, 100.0f) != ENI_OK) {
        FAIL("init failed"); return;
    }
    for (int i = 0; i < 64; i++) epoch[i] = 10.0f * sinf(2.0f * 3.14159265f * 10.0f * (float)i / 256.0f);
    eni_status_t clean_rc = eni_fw_signal_processor_process(&g_sp, epoch, 64, 0, &feat);
    epoch[32] = 1000.0f;
    eni_status_t spike_rc = eni_fw_signal_processor_process(&g_sp, epoch, 64, 0, &feat);
    uint64_t rejected = g_sp.artifacts_rejected;
    eni_fw_signal_processor_shutdown(&g_sp);

    if (clean_rc != ENI_OK) { FAIL("clean epoch should produce features"); return; }
    if (spike_rc != ENI_ERR_RUNTIME || rejected != 1) {
        printf("spike rc=%s artifacts_rejected=%llu ", eni_status_str(spike_rc),
               (unsigned long long)rejected);
        FAIL("artifact epoch should be rejected");
        return;
    }
    PASS();
}
#endif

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
    test_router_classify();
#ifdef ENI_HAS_DSP
    test_fw_sp_rejects_artifact_epoch();
#endif
    test_fw_feedback_init_nan_max();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
