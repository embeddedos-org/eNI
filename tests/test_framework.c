// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "eni_fw/stream_bus.h"
#include "eni_fw/router.h"
#include "eni_fw/feedback.h"
#ifdef ENI_HAS_DECODER
#include "eni_fw/decoder.h"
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

#ifdef ENI_HAS_DECODER
/* eni_config_init() leaves decoder.num_classes at 0, which the built-in
 * decoders read as "use your own class count". With zero total power the
 * energy decoder picks "idle" (index 3, confidence 0.95), so the first
 * framework decode must report "idle" at 0.3 * 0.95 (EMA alpha 0.3 from
 * zero), not class 0 at confidence 0. */
static void test_fw_decoder_default_num_classes(void)
{
    TEST(fw_decoder_default_num_classes);
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    if (eni_fw_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) != ENI_OK) {
        FAIL("init failed"); return;
    }
    eni_dsp_features_t feat;
    memset(&feat, 0, sizeof(feat));
    eni_event_t ev;
    eni_status_t rc = eni_fw_decoder_process(&dec, &feat, &ev);
    eni_fw_decoder_shutdown(&dec);
    if (rc != ENI_OK) { FAIL("process failed"); return; }
    if (strcmp(ev.payload.intent.name, "idle") != 0 ||
        fabsf(ev.payload.intent.confidence - 0.285f) > 1e-5f) {
        printf("got '%s' %.4f ", ev.payload.intent.name, ev.payload.intent.confidence);
        FAIL("expected 'idle' 0.2850");
        return;
    }
    PASS();
}
#endif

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
#ifdef ENI_HAS_DECODER
    test_fw_decoder_default_num_classes();
#endif
    test_router_classify();
    test_fw_feedback_init_nan_max();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
