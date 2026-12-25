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
/* The processors hold 256 channels of epochs and filter state: keep them
 * off the stack. */
static eni_fw_signal_processor_t g_sp, g_sp_ref;

/* Samples past the end of the current epoch in one process() call belong
 * to the next epoch. Feeding 96 samples then 32 must complete a second
 * epoch made of samples 64..127, with the same features as feeding those
 * 64 samples to a fresh processor. */
static void test_fw_sp_keeps_samples_past_epoch(void)
{
    TEST(fw_sp_keeps_samples_past_epoch);
    float x[128];
    eni_dsp_features_t feat, ref;
    for (int i = 0; i < 128; i++)
        x[i] = 10.0f * sinf(2.0f * 3.14159265f * 10.0f * (float)i / 256.0f) +
               (i >= 64 ? 5.0f * sinf(2.0f * 3.14159265f * 40.0f * (float)i / 256.0f) : 0.0f);

    if (eni_fw_signal_processor_init(&g_sp, 1, 64, 256, 1e9f) != ENI_OK ||
        eni_fw_signal_processor_init(&g_sp_ref, 1, 64, 256, 1e9f) != ENI_OK) {
        FAIL("init failed"); return;
    }
    eni_status_t rc1 = eni_fw_signal_processor_process(&g_sp, x, 96, 0, &feat);
    eni_status_t rc2 = eni_fw_signal_processor_process(&g_sp, x + 96, 32, 0, &feat);
    eni_status_t rc_ref = eni_fw_signal_processor_process(&g_sp_ref, x + 64, 64, 0, &ref);
    eni_fw_signal_processor_shutdown(&g_sp);
    eni_fw_signal_processor_shutdown(&g_sp_ref);

    if (rc1 != ENI_OK || rc_ref != ENI_OK) { FAIL("first epoch should complete"); return; }
    if (rc2 != ENI_OK) {
        printf("second call rc=%s ", eni_status_str(rc2));
        FAIL("samples 64..95 were dropped, second epoch did not complete");
        return;
    }
    for (int b = 0; b < ENI_DSP_NUM_BANDS; b++) {
        if (fabsf(feat.band_power[b] - ref.band_power[b]) > 1e-4f * (fabsf(ref.band_power[b]) + 1.0f)) {
            FAIL("second epoch is not samples 64..127"); return;
        }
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
    test_fw_sp_keeps_samples_past_epoch();
#endif
    test_fw_feedback_init_nan_max();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
