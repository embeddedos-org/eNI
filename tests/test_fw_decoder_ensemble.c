// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: framework/src/decoder.c — ensemble members that list their classes
// in different orders

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/common.h"
#include "eni/decoder.h"
#include "eni/dsp.h"
#include "eni_fw/decoder.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/*
 * Features both built-in decoders read as "motor_execute":
 *  - energy: sqrt(100) = 10 > 4 * 0.5, so motor_execute at 0.92 and 0.05
 *    for the other three classes;
 *  - nn (no model loaded, heuristic): no alpha power, so idle 0 and
 *    attention 1; motor_intent = mobility * 0.5 = 0; motor_execute =
 *    activity * 0.01 = 10. Normalised: motor_execute 10/11, attention 1/11.
 * The energy decoder lists its classes as motor_execute, motor_intent,
 * attention, idle; the nn decoder as idle, attention, motor_intent,
 * motor_execute.
 */
static void make_features(eni_dsp_features_t *f)
{
    memset(f, 0, sizeof(*f));
    f->total_power = 100.0f;
    f->hjorth_activity = 1000.0f;
}

/* Each member has weight 0.5. Per class, by name:
 *   motor_execute 0.5 * 0.92 + 0.5 * 10/11 = 0.914545
 *   attention     0.5 * 0.05 + 0.5 * 1/11  = 0.070455
 *   motor_intent  0.5 * 0.05 + 0.5 * 0     = 0.025
 *   idle          0.5 * 0.05 + 0.5 * 0     = 0.025
 * The first decode smooths from zero with EMA alpha 0.3. */
#define EXPECTED_CONF (0.3f * (0.5f * 0.92f + 0.5f * (10.0f / 11.0f)))

static int run_ensemble(const eni_decoder_ops_t *first,
                        const eni_decoder_ops_t *second,
                        eni_event_t *ev)
{
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 4;
    cfg.confidence_threshold = 0.5f;

    if (eni_fw_decoder_init(&dec, first, &cfg) != ENI_OK) return -1;
    if (eni_fw_decoder_add_ensemble(&dec, second, &cfg, 1.0f) != ENI_OK) {
        eni_fw_decoder_shutdown(&dec);
        return -1;
    }
    eni_dsp_features_t feat;
    make_features(&feat);
    eni_status_t rc = eni_fw_decoder_process(&dec, &feat, ev);
    eni_fw_decoder_shutdown(&dec);
    return rc == ENI_OK ? 0 : -1;
}

static void check_motor_execute(const eni_event_t *ev)
{
    if (strcmp(ev->payload.intent.name, "motor_execute") != 0 ||
        fabsf(ev->payload.intent.confidence - EXPECTED_CONF) > 1e-4f) {
        printf("got '%s' %.4f ", ev->payload.intent.name,
               (double)ev->payload.intent.confidence);
        printf("(expected 'motor_execute' %.4f) ", (double)EXPECTED_CONF);
        FAIL("both members decoded motor_execute");
        return;
    }
    PASS();
}

/* energy first: the class names come from the energy decoder */
static void test_ensemble_energy_then_nn(void)
{
    TEST(ensemble_energy_then_nn);
    eni_event_t ev;
    if (run_ensemble(&eni_decoder_energy_ops, &eni_decoder_nn_ops, &ev) != 0) {
        FAIL("init/process failed"); return;
    }
    check_motor_execute(&ev);
}

/* nn first: the class names come from the nn decoder */
static void test_ensemble_nn_then_energy(void)
{
    TEST(ensemble_nn_then_energy);
    eni_event_t ev;
    if (run_ensemble(&eni_decoder_nn_ops, &eni_decoder_energy_ops, &ev) != 0) {
        FAIL("init/process failed"); return;
    }
    check_motor_execute(&ev);
}

/* A single decoder is unaffected: energy alone reports motor_execute at
 * 0.3 * 0.92. */
static void test_single_decoder_unchanged(void)
{
    TEST(single_decoder_unchanged);
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 4;
    cfg.confidence_threshold = 0.5f;
    if (eni_fw_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) != ENI_OK) {
        FAIL("init failed"); return;
    }
    eni_dsp_features_t feat;
    make_features(&feat);
    eni_event_t ev;
    eni_status_t rc = eni_fw_decoder_process(&dec, &feat, &ev);
    eni_fw_decoder_shutdown(&dec);
    if (rc != ENI_OK) { FAIL("process failed"); return; }
    if (strcmp(ev.payload.intent.name, "motor_execute") != 0 ||
        fabsf(ev.payload.intent.confidence - 0.3f * 0.92f) > 1e-4f) {
        printf("got '%s' %.4f ", ev.payload.intent.name,
               (double)ev.payload.intent.confidence);
        FAIL("expected 'motor_execute' 0.2760");
        return;
    }
    PASS();
}

/* A member that reports one class the energy decoder does not list. */
static eni_status_t blink_decode(eni_decoder_t *dec,
                                 const eni_dsp_features_t *features,
                                 eni_decode_result_t *result)
{
    (void)dec;
    (void)features;
    memset(result, 0, sizeof(*result));
    strcpy(result->intents[0].name, "blink");
    result->intents[0].confidence = 1.0f;
    result->count = 1;
    return ENI_OK;
}

static const eni_decoder_ops_t blink_ops = {
    .name = "blink", .init = NULL, .decode = blink_decode, .shutdown = NULL
};

/* blink 0.5 * 1.0 beats motor_execute 0.5 * 0.92. The first member's
 * num_classes is 5, so the added fifth class is ranked. */
static void test_later_member_adds_class(void)
{
    TEST(later_member_adds_class);
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 5;
    cfg.confidence_threshold = 0.5f;
    if (eni_fw_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) != ENI_OK) {
        FAIL("init failed"); return;
    }
    if (eni_fw_decoder_add_ensemble(&dec, &blink_ops, &cfg, 1.0f) != ENI_OK) {
        eni_fw_decoder_shutdown(&dec);
        FAIL("add_ensemble failed"); return;
    }
    eni_dsp_features_t feat;
    make_features(&feat);
    eni_event_t ev;
    eni_status_t rc = eni_fw_decoder_process(&dec, &feat, &ev);
    eni_fw_decoder_shutdown(&dec);
    if (rc != ENI_OK) { FAIL("process failed"); return; }
    if (strcmp(ev.payload.intent.name, "blink") != 0 ||
        fabsf(ev.payload.intent.confidence - 0.3f * 0.5f) > 1e-4f) {
        printf("got '%s' %.4f ", ev.payload.intent.name,
               (double)ev.payload.intent.confidence);
        FAIL("expected 'blink' 0.1500");
        return;
    }
    PASS();
}

/* Reports "left" and, less likely, "right"; can be told to fail. */
static bool g_left_fails;

static eni_status_t left_decode(eni_decoder_t *dec,
                                const eni_dsp_features_t *features,
                                eni_decode_result_t *result)
{
    (void)dec;
    (void)features;
    if (g_left_fails) return ENI_ERR_IO;
    memset(result, 0, sizeof(*result));
    strcpy(result->intents[0].name, "left");
    result->intents[0].confidence = 0.9f;
    strcpy(result->intents[1].name, "right");
    result->intents[1].confidence = 0.1f;
    result->count = 2;
    return ENI_OK;
}

/* The same opinion, with the classes in the other order. */
static eni_status_t left_reversed_decode(eni_decoder_t *dec,
                                         const eni_dsp_features_t *features,
                                         eni_decode_result_t *result)
{
    (void)dec;
    (void)features;
    memset(result, 0, sizeof(*result));
    strcpy(result->intents[0].name, "right");
    result->intents[0].confidence = 0.1f;
    strcpy(result->intents[1].name, "left");
    result->intents[1].confidence = 0.9f;
    result->count = 2;
    result->best_idx = 1;
    return ENI_OK;
}

static const eni_decoder_ops_t left_ops = {
    .name = "left", .init = NULL, .decode = left_decode, .shutdown = NULL
};
static const eni_decoder_ops_t left_reversed_ops = {
    .name = "left-reversed", .init = NULL, .decode = left_reversed_decode, .shutdown = NULL
};

/* Both members say "left" throughout. The first one failing must not turn
 * the smoothed state and the votes for "left" into ones for "right". */
static void test_member_failure_keeps_classes(void)
{
    TEST(member_failure_keeps_classes);
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 2;
    if (eni_fw_decoder_init(&dec, &left_ops, &cfg) != ENI_OK) { FAIL("init failed"); return; }
    if (eni_fw_decoder_add_ensemble(&dec, &left_reversed_ops, &cfg, 1.0f) != ENI_OK) {
        eni_fw_decoder_shutdown(&dec);
        FAIL("add_ensemble failed"); return;
    }
    eni_dsp_features_t feat;
    make_features(&feat);
    eni_event_t ev;
    const char *wrong = NULL;
    for (int i = 0; i < 8 && !wrong; i++) {
        g_left_fails = (i >= 4);
        if (eni_fw_decoder_process(&dec, &feat, &ev) != ENI_OK) wrong = "process failed";
        else if (strcmp(ev.payload.intent.name, "left") != 0) wrong = "decoded 'right', every member said 'left'";
    }
    g_left_fails = false;
    eni_fw_decoder_shutdown(&dec);
    if (wrong) { FAIL(wrong); return; }
    PASS();
}

/* energy lists motor_execute first, nn lists idle first. Both decode these
 * features as motor_execute, so it must stay that after the swap. */
static void test_swap_model_keeps_classes(void)
{
    TEST(swap_model_keeps_classes);
    eni_fw_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 4;
    if (eni_fw_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) != ENI_OK) { FAIL("init failed"); return; }
    eni_dsp_features_t feat;
    make_features(&feat);
    eni_event_t ev;
    for (int i = 0; i < 8; i++) eni_fw_decoder_process(&dec, &feat, &ev);
    eni_status_t rc = eni_fw_decoder_swap_model(&dec, 0, &eni_decoder_nn_ops, &cfg);
    if (rc == ENI_OK) rc = eni_fw_decoder_process(&dec, &feat, &ev);
    eni_fw_decoder_shutdown(&dec);
    if (rc != ENI_OK) { FAIL("swap or process failed"); return; }
    if (strcmp(ev.payload.intent.name, "motor_execute") != 0) {
        printf("got '%s' ", ev.payload.intent.name);
        FAIL("expected 'motor_execute' after the swap");
        return;
    }
    PASS();
}

int main(void)
{
    printf("=== ENI Framework Decoder Ensemble Tests ===\n\n");
    test_ensemble_energy_then_nn();
    test_ensemble_nn_then_energy();
    test_single_decoder_unchanged();
    test_later_member_adds_class();
    test_member_failure_keeps_classes();
    test_swap_model_keeps_classes();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
