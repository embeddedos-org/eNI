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

#ifdef ENI_HAS_DECODER
/* The primary decoder has weight 1. Adding two more with weights 1 and 2
 * makes raw weights 1:1:2, normalised 0.25, 0.25, 0.5. */
static void test_fw_decoder_ensemble_weights(void)
{
    TEST(fw_decoder_ensemble_weights);
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 4;
    if (eni_fw_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) != ENI_OK) {
        FAIL("init failed"); return;
    }
    eni_fw_decoder_add_ensemble(&dec, &eni_decoder_energy_ops, &cfg, 1.0f);
    eni_fw_decoder_add_ensemble(&dec, &eni_decoder_energy_ops, &cfg, 2.0f);
    float w0 = dec.weights[0], w1 = dec.weights[1], w2 = dec.weights[2];
    eni_fw_decoder_shutdown(&dec);
    if (fabsf(w0 - 0.25f) > 1e-6f || fabsf(w1 - 0.25f) > 1e-6f || fabsf(w2 - 0.5f) > 1e-6f) {
        printf("weights %.4f %.4f %.4f ", w0, w1, w2);
        FAIL("expected 0.25 0.25 0.50");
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
#ifdef ENI_HAS_DECODER
    test_fw_decoder_ensemble_weights();
#endif
    test_fw_feedback_init_nan_max();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
