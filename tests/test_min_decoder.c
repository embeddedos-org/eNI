// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/**
 * @file test_min_decoder.c
 * @brief Unit and integration tests for the ENI-Min decoder wrapper
 *        (min/src/decoder.c).
 *
 * A scripted decoder backend (owned by this file) drives each branch of
 * eni_min_decoder_process(); the built-in energy decoder covers the real
 * eni_decoder_* integration.
 */
#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "eni/decoder.h"
#include "eni_min/decoder.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_fail++; \
        return; \
    } \
} while (0)

#define RUN(fn) do { \
    int fails_before_ = g_fail; \
    fn(); \
    if (g_fail == fails_before_) { g_pass++; printf("[PASS] %s\n", #fn); } \
} while (0)

/* ---- Scripted decoder backend ----------------------------------------- */

typedef struct {
    eni_status_t init_status;
    eni_status_t decode_status;
    int          count;
    int          best_idx;
    char         names[ENI_DECODE_MAX_CLASSES][ENI_EVENT_INTENT_MAX];
    float        conf[ENI_DECODE_MAX_CLASSES];
    int          init_calls;
    int          decode_calls;
    int          shutdown_calls;
    const eni_decoder_config_t *last_cfg;
    float        last_total_power;
} script_t;

static script_t g_script;

static void script_reset(void)
{
    memset(&g_script, 0, sizeof(g_script));
    g_script.init_status   = ENI_OK;
    g_script.decode_status = ENI_OK;
}

static eni_status_t script_init(eni_decoder_t *dec, const eni_decoder_config_t *cfg)
{
    (void)dec;
    g_script.init_calls++;
    g_script.last_cfg = cfg;
    return g_script.init_status;
}

static eni_status_t script_decode(eni_decoder_t *dec, const eni_dsp_features_t *features,
                                  eni_decode_result_t *result)
{
    (void)dec;
    g_script.decode_calls++;
    g_script.last_total_power = features->total_power;
    memset(result, 0, sizeof(*result));
    result->count    = g_script.count;
    result->best_idx = g_script.best_idx;
    for (int i = 0; i < ENI_DECODE_MAX_CLASSES; i++) {
        memcpy(result->intents[i].name, g_script.names[i], ENI_EVENT_INTENT_MAX);
        result->intents[i].confidence = g_script.conf[i];
    }
    return g_script.decode_status;
}

static void script_shutdown(eni_decoder_t *dec)
{
    (void)dec;
    g_script.shutdown_calls++;
}

static const eni_decoder_ops_t script_ops = {
    .name     = "script",
    .init     = script_init,
    .decode   = script_decode,
    .shutdown = script_shutdown,
};

/* Backend with no decode hook: eni_decoder_decode() refuses it. */
static const eni_decoder_ops_t no_decode_ops = {
    .name     = "no_decode",
    .init     = NULL,
    .decode   = NULL,
    .shutdown = NULL,
};

static void set_class(int i, const char *name, float conf)
{
    strncpy(g_script.names[i], name, ENI_EVENT_INTENT_MAX - 1);
    g_script.conf[i] = conf;
}

/* ---- Init ------------------------------------------------------------- */

static void test_init_null_args(void)
{
    eni_min_decoder_t dec;
    script_reset();
    CHECK(eni_min_decoder_init(NULL, &script_ops, NULL) == ENI_ERR_INVALID);
    CHECK(eni_min_decoder_init(&dec, NULL, NULL) == ENI_ERR_INVALID);
    CHECK(g_script.init_calls == 0);
}

static void test_init_ok_sets_initialized_and_passes_cfg(void)
{
    eni_min_decoder_t dec;
    eni_decoder_config_t cfg;
    memset(&dec, 0xA5, sizeof(dec));
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 4;
    script_reset();

    CHECK(eni_min_decoder_init(&dec, &script_ops, &cfg) == ENI_OK);
    CHECK(dec.initialized == true);
    CHECK(g_script.init_calls == 1);
    CHECK(g_script.last_cfg == &cfg);
    CHECK(dec.decoder.ops == &script_ops);
    CHECK(strcmp(dec.decoder.name, "script") == 0);
    eni_min_decoder_shutdown(&dec);
}

static void test_init_backend_failure_leaves_uninitialized(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    script_reset();
    g_script.init_status = ENI_ERR_RUNTIME;

    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_ERR_RUNTIME);
    CHECK(dec.initialized == false);

    /* A decoder whose backend failed to start refuses to process ... */
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_ERR_INVALID);
    CHECK(g_script.decode_calls == 0);

    /* ... and shutdown does not call the backend's shutdown. */
    eni_min_decoder_shutdown(&dec);
    CHECK(g_script.shutdown_calls == 0);
}

/* ---- Process: argument and state guards ------------------------------- */

static void test_process_null_args(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    script_reset();
    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);

    CHECK(eni_min_decoder_process(NULL, &feat, &ev) == ENI_ERR_INVALID);
    CHECK(eni_min_decoder_process(&dec, NULL, &ev) == ENI_ERR_INVALID);
    CHECK(eni_min_decoder_process(&dec, &feat, NULL) == ENI_ERR_INVALID);
    CHECK(g_script.decode_calls == 0);
    eni_min_decoder_shutdown(&dec);
}

static void test_process_after_shutdown_refused(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    script_reset();
    g_script.count = 1;
    set_class(0, "go", 0.9f);

    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    eni_min_decoder_shutdown(&dec);
    CHECK(dec.initialized == false);
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_ERR_INVALID);
    CHECK(g_script.decode_calls == 0);
}

/* ---- Process: result handling ----------------------------------------- */

static void test_process_emits_best_intent(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    feat.total_power = 3.5f;
    script_reset();
    g_script.count    = 3;
    g_script.best_idx = 2;
    set_class(0, "left",  0.10f);
    set_class(1, "right", 0.20f);
    set_class(2, "push",  0.70f);

    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    memset(&ev, 0x5A, sizeof(ev));
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_OK);
    CHECK(g_script.decode_calls == 1);
    CHECK(g_script.last_total_power == 3.5f);
    CHECK(ev.type == ENI_EVENT_INTENT);
    CHECK(strcmp(ev.payload.intent.name, "push") == 0);
    CHECK(ev.payload.intent.confidence == 0.70f);
    /* The payload is cleared before the name is copied: no stale bytes. */
    CHECK(ev.payload.intent.name[4] == '\0');
    CHECK(ev.payload.intent.name[ENI_EVENT_INTENT_MAX - 1] == '\0');
    eni_min_decoder_shutdown(&dec);
}

static void test_process_best_idx_zero_and_single_class(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    script_reset();
    g_script.count    = 1;
    g_script.best_idx = 0;
    set_class(0, "only", 0.55f);

    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_OK);
    CHECK(strcmp(ev.payload.intent.name, "only") == 0);
    CHECK(ev.payload.intent.confidence == 0.55f);
    eni_min_decoder_shutdown(&dec);
}

static void test_process_no_classes_is_not_found(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    script_reset();
    g_script.count    = 0;
    g_script.best_idx = 0;

    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    memset(&ev, 0, sizeof(ev));
    ev.type = ENI_EVENT_RAW;
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_ERR_NOT_FOUND);
    /* The output event is left alone when nothing was decoded. */
    CHECK(ev.type == ENI_EVENT_RAW);

    g_script.count = -1;
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_ERR_NOT_FOUND);
    eni_min_decoder_shutdown(&dec);
}

static void test_process_negative_best_idx_is_not_found(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    script_reset();
    g_script.count    = 2;
    g_script.best_idx = -1;
    set_class(0, "a", 0.5f);
    set_class(1, "b", 0.5f);

    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    memset(&ev, 0, sizeof(ev));
    ev.type = ENI_EVENT_RAW;
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_ERR_NOT_FOUND);
    CHECK(ev.type == ENI_EVENT_RAW);
    eni_min_decoder_shutdown(&dec);
}

static void test_process_backend_error_is_propagated(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    script_reset();
    g_script.count         = 1;
    g_script.best_idx      = 0;
    g_script.decode_status = ENI_ERR_TIMEOUT;
    set_class(0, "x", 0.9f);

    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    memset(&ev, 0, sizeof(ev));
    ev.type = ENI_EVENT_RAW;
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_ERR_TIMEOUT);
    CHECK(ev.type == ENI_EVENT_RAW);
    eni_min_decoder_shutdown(&dec);
}

static void test_process_backend_without_decode_hook(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));

    /* No init hook: eni_decoder_init() returns OK, so the wrapper is
     * initialised, but the core refuses to decode without a decode hook. */
    CHECK(eni_min_decoder_init(&dec, &no_decode_ops, NULL) == ENI_OK);
    CHECK(dec.initialized == true);
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_ERR_INVALID);
    eni_min_decoder_shutdown(&dec);
    CHECK(dec.initialized == false);
}

static void test_process_truncates_unterminated_name(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    script_reset();
    g_script.count    = 1;
    g_script.best_idx = 0;
    /* A full-width name with no terminator inside the 64-byte field. */
    memset(g_script.names[0], 'n', ENI_EVENT_INTENT_MAX);
    g_script.conf[0] = 0.8f;

    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_OK);
    CHECK(strlen(ev.payload.intent.name) == ENI_EVENT_INTENT_MAX - 1);
    CHECK(ev.payload.intent.name[ENI_EVENT_INTENT_MAX - 2] == 'n');
    CHECK(ev.payload.intent.name[ENI_EVENT_INTENT_MAX - 1] == '\0');
    eni_min_decoder_shutdown(&dec);
}

static void test_process_confidence_passed_through_unclamped(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    script_reset();
    g_script.count    = 2;
    g_script.best_idx = 1;
    set_class(0, "low",  0.0f);
    set_class(1, "high", 1.0f);

    /* Clamping is the normalizer's job; the decoder copies the value. */
    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_OK);
    CHECK(strcmp(ev.payload.intent.name, "high") == 0);
    CHECK(ev.payload.intent.confidence == 1.0f);

    g_script.best_idx = 0;
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_OK);
    CHECK(strcmp(ev.payload.intent.name, "low") == 0);
    CHECK(ev.payload.intent.confidence == 0.0f);
    eni_min_decoder_shutdown(&dec);
}

/* ---- Shutdown --------------------------------------------------------- */

static void test_shutdown_null_and_twice(void)
{
    eni_min_decoder_t dec;
    script_reset();
    eni_min_decoder_shutdown(NULL); /* must not crash */

    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    eni_min_decoder_shutdown(&dec);
    CHECK(g_script.shutdown_calls == 1);
    CHECK(dec.initialized == false);
    eni_min_decoder_shutdown(&dec);
    CHECK(g_script.shutdown_calls == 1);
}

static void test_reinit_after_shutdown(void)
{
    eni_min_decoder_t dec;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&feat, 0, sizeof(feat));
    script_reset();
    g_script.count = 1;
    set_class(0, "again", 0.6f);

    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    eni_min_decoder_shutdown(&dec);
    CHECK(eni_min_decoder_init(&dec, &script_ops, NULL) == ENI_OK);
    CHECK(g_script.init_calls == 2);
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_OK);
    CHECK(strcmp(ev.payload.intent.name, "again") == 0);
    eni_min_decoder_shutdown(&dec);
    CHECK(g_script.shutdown_calls == 2);
}

/* ---- Integration with the built-in energy decoder --------------------- */

static void test_energy_decoder_classes(void)
{
    eni_min_decoder_t dec;
    eni_decoder_config_t cfg;
    eni_dsp_features_t feat;
    eni_event_t ev;
    memset(&cfg, 0, sizeof(cfg));
    cfg.confidence_threshold = 1.0f; /* energy = sqrt(total_power) */
    memset(&feat, 0, sizeof(feat));

    CHECK(eni_min_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) == ENI_OK);
    CHECK(strcmp(dec.decoder.name, "energy") == 0);

    feat.total_power = 0.0f;   /* energy 0 -> idle */
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_OK);
    CHECK(ev.type == ENI_EVENT_INTENT);
    CHECK(strcmp(ev.payload.intent.name, "idle") == 0);
    CHECK(ev.payload.intent.confidence == 0.95f);

    feat.total_power = 2.25f;  /* energy 1.5 > 1 -> attention */
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_OK);
    CHECK(strcmp(ev.payload.intent.name, "attention") == 0);
    CHECK(ev.payload.intent.confidence == 0.65f);

    feat.total_power = 9.0f;   /* energy 3 > 2 -> motor_intent */
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_OK);
    CHECK(strcmp(ev.payload.intent.name, "motor_intent") == 0);
    CHECK(ev.payload.intent.confidence == 0.78f);

    feat.total_power = 25.0f;  /* energy 5 > 4 -> motor_execute */
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_OK);
    CHECK(strcmp(ev.payload.intent.name, "motor_execute") == 0);
    CHECK(ev.payload.intent.confidence == 0.92f);

    eni_min_decoder_shutdown(&dec);
    CHECK(dec.initialized == false);
    CHECK(eni_min_decoder_process(&dec, &feat, &ev) == ENI_ERR_INVALID);
}

int main(void)
{
    printf("=== ENI-Min Decoder Tests ===\n");

    RUN(test_init_null_args);
    RUN(test_init_ok_sets_initialized_and_passes_cfg);
    RUN(test_init_backend_failure_leaves_uninitialized);
    RUN(test_process_null_args);
    RUN(test_process_after_shutdown_refused);
    RUN(test_process_emits_best_intent);
    RUN(test_process_best_idx_zero_and_single_class);
    RUN(test_process_no_classes_is_not_found);
    RUN(test_process_negative_best_idx_is_not_found);
    RUN(test_process_backend_error_is_propagated);
    RUN(test_process_backend_without_decode_hook);
    RUN(test_process_truncates_unterminated_name);
    RUN(test_process_confidence_passed_through_unclamped);
    RUN(test_shutdown_null_and_twice);
    RUN(test_reinit_after_shutdown);
    RUN(test_energy_decoder_classes);

    printf("\n=== %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
