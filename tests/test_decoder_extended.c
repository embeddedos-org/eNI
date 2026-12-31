// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Extended decoder tests: edge cases, boundary conditions, multi-decoder

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include "eni/decoder.h"
#include "eni/dsp.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

static void test_energy_decoder_motor_imagine(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.confidence_threshold = 0.5f;
    eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg);
    eni_dsp_features_t feat = {0};
    feat.total_power = 50.0f;
    feat.band_power[3] = 30.0f; /* beta dominant */
    eni_decode_result_t result = {0};
    eni_status_t rc = eni_decoder_decode(&dec, &feat, &result);
    assert(rc == ENI_OK);
    assert(result.count > 0);
    assert(result.best_idx >= 0 && result.best_idx < result.count);
    eni_decoder_shutdown(&dec);
    PASS("energy_decoder_motor_imagine");
}

static void test_energy_decoder_attention(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.confidence_threshold = 0.3f;
    eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg);
    eni_dsp_features_t feat = {0};
    feat.total_power = 30.0f;
    feat.band_power[2] = 20.0f; /* alpha */
    feat.band_power[3] = 5.0f;  /* some beta */
    eni_decode_result_t result = {0};
    eni_decoder_decode(&dec, &feat, &result);
    assert(result.count > 0);
    int found = 0;
    for (int i = 0; i < result.count; i++) {
        if (result.intents[i].confidence > 0.0f) found++;
    }
    assert(found > 0);
    eni_decoder_shutdown(&dec);
    PASS("energy_decoder_attention");
}

static void test_energy_decoder_confidence_sum(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.confidence_threshold = 0.0f;
    eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg);
    eni_dsp_features_t feat = {0};
    feat.total_power = 25.0f;
    feat.band_power[0] = 5.0f;
    feat.band_power[1] = 5.0f;
    feat.band_power[2] = 5.0f;
    feat.band_power[3] = 5.0f;
    feat.band_power[4] = 5.0f;
    eni_decode_result_t result = {0};
    eni_decoder_decode(&dec, &feat, &result);
    float sum = 0.0f;
    for (int i = 0; i < result.count; i++) sum += result.intents[i].confidence;
    assert(sum > 0.0f);
    eni_decoder_shutdown(&dec);
    PASS("energy_decoder_confidence_sum");
}

static void test_nn_decoder_zero_classes(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.num_classes = 0;
    eni_status_t rc = eni_decoder_init(&dec, &eni_decoder_nn_ops, &cfg);
    assert(rc == ENI_OK);
    eni_decoder_shutdown(&dec);
    PASS("nn_decoder_zero_classes");
}

static void test_nn_decoder_max_classes(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.num_classes = ENI_DECODE_MAX_CLASSES;
    eni_status_t rc = eni_decoder_init(&dec, &eni_decoder_nn_ops, &cfg);
    assert(rc == ENI_OK);
    eni_dsp_features_t feat = {0};
    feat.total_power = 10.0f;
    eni_decode_result_t result = {0};
    rc = eni_decoder_decode(&dec, &feat, &result);
    assert(rc == ENI_OK);
    assert(result.count <= ENI_DECODE_MAX_CLASSES);
    eni_decoder_shutdown(&dec);
    PASS("nn_decoder_max_classes");
}

static void test_decoder_reinit(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.confidence_threshold = 0.5f;
    assert(eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) == ENI_OK);
    eni_decoder_shutdown(&dec);
    cfg.confidence_threshold = 0.8f;
    assert(eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) == ENI_OK);
    eni_dsp_features_t feat = {0};
    feat.total_power = 1.0f;
    eni_decode_result_t result = {0};
    assert(eni_decoder_decode(&dec, &feat, &result) == ENI_OK);
    eni_decoder_shutdown(&dec);
    PASS("decoder_reinit");
}

/* Two decoders of one type keep their own settings. */
static void test_decoders_do_not_share_settings(void) {
    eni_dsp_features_t feat;
    memset(&feat, 0, sizeof(feat));
    feat.total_power = 1.0f;
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    eni_decoder_t a, b;
    eni_decode_result_t result;

    cfg.confidence_threshold = 0.1f;
    assert(eni_decoder_init(&a, &eni_decoder_energy_ops, &cfg) == ENI_OK);
    cfg.confidence_threshold = 5.0f;
    assert(eni_decoder_init(&b, &eni_decoder_energy_ops, &cfg) == ENI_OK);
    assert(eni_decoder_decode(&a, &feat, &result) == ENI_OK);
    assert(strcmp(result.intents[result.best_idx].name, "motor_execute") == 0);
    assert(eni_decoder_decode(&b, &feat, &result) == ENI_OK);
    assert(strcmp(result.intents[result.best_idx].name, "idle") == 0);

    cfg.num_classes = 2;
    assert(eni_decoder_init(&a, &eni_decoder_nn_ops, &cfg) == ENI_OK);
    cfg.num_classes = 8;
    assert(eni_decoder_init(&b, &eni_decoder_nn_ops, &cfg) == ENI_OK);
    assert(eni_decoder_decode(&a, &feat, &result) == ENI_OK);
    assert(result.count == 2);
    eni_decoder_shutdown(&b);
    assert(eni_decoder_decode(&a, &feat, &result) == ENI_OK);
    assert(result.count == 2);
    eni_decoder_shutdown(&a);
    PASS("decoders_do_not_share_settings");
}

static void test_decoder_name_preserved(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg);
    assert(strcmp(dec.name, "energy") == 0);
    eni_decoder_shutdown(&dec);
    eni_decoder_init(&dec, &eni_decoder_nn_ops, &cfg);
    assert(strcmp(dec.name, "nn") == 0);
    eni_decoder_shutdown(&dec);
    PASS("decoder_name_preserved");
}

static void test_energy_decoder_low_confidence_threshold(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.confidence_threshold = 0.01f;
    eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg);
    eni_dsp_features_t feat = {0};
    feat.total_power = 0.001f;
    eni_decode_result_t result = {0};
    eni_decoder_decode(&dec, &feat, &result);
    assert(result.count > 0);
    eni_decoder_shutdown(&dec);
    PASS("energy_decoder_low_confidence_threshold");
}

static void test_decoder_sequential_decodes(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.confidence_threshold = 0.5f;
    eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg);

    for (int iter = 0; iter < 10; iter++) {
        eni_dsp_features_t feat = {0};
        feat.total_power = (float)(iter * 10);
        eni_decode_result_t result = {0};
        assert(eni_decoder_decode(&dec, &feat, &result) == ENI_OK);
        assert(result.count > 0);
    }
    eni_decoder_shutdown(&dec);
    PASS("decoder_sequential_decodes");
}

/* ---- Dispatch layer: argument checks and ops without optional hooks ---- */

static const eni_decoder_config_t *g_seen_cfg;
static int g_custom_decodes;

static eni_status_t custom_init(eni_decoder_t *dec, const eni_decoder_config_t *cfg) {
    (void)dec;
    g_seen_cfg = cfg;
    return ENI_ERR_CONFIG;
}

static eni_status_t custom_decode(eni_decoder_t *dec, const eni_dsp_features_t *features,
                                  eni_decode_result_t *result) {
    (void)dec; (void)features;
    g_custom_decodes++;
    result->count = 1;
    return ENI_ERR_TIMEOUT;
}

static void test_decoder_init_invalid_args(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    assert(eni_decoder_init(NULL, &eni_decoder_energy_ops, &cfg) == ENI_ERR_INVALID);
    assert(eni_decoder_init(&dec, NULL, &cfg) == ENI_ERR_INVALID);
    PASS("decoder_init_invalid_args");
}

static void test_decoder_decode_invalid_args(void) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    eni_dsp_features_t feat = {0};
    eni_decode_result_t result = {0};
    assert(eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) == ENI_OK);
    assert(eni_decoder_decode(NULL, &feat, &result) == ENI_ERR_INVALID);
    assert(eni_decoder_decode(&dec, NULL, &result) == ENI_ERR_INVALID);
    assert(eni_decoder_decode(&dec, &feat, NULL) == ENI_ERR_INVALID);
    eni_decoder_shutdown(&dec);

    /* decoder never initialised: no ops */
    eni_decoder_t blank;
    memset(&blank, 0, sizeof(blank));
    assert(eni_decoder_decode(&blank, &feat, &result) == ENI_ERR_INVALID);
    eni_decoder_shutdown(&blank);
    eni_decoder_shutdown(NULL);

    /* ops without a decode hook */
    static const eni_decoder_ops_t no_decode = { .name = "nodecode" };
    assert(eni_decoder_init(&dec, &no_decode, &cfg) == ENI_OK);
    assert(eni_decoder_decode(&dec, &feat, &result) == ENI_ERR_INVALID);
    eni_decoder_shutdown(&dec);
    PASS("decoder_decode_invalid_args");
}

static void test_decoder_custom_ops_dispatch(void) {
    static const eni_decoder_ops_t custom = {
        .name = NULL, .init = custom_init, .decode = custom_decode, .shutdown = NULL,
    };
    eni_decoder_t dec;
    memset(&dec, 'X', sizeof(dec));
    eni_decoder_config_t cfg = {0};
    g_seen_cfg = NULL;
    g_custom_decodes = 0;
    /* init's status is returned, cfg is passed through, NULL name gives "" */
    assert(eni_decoder_init(&dec, &custom, &cfg) == ENI_ERR_CONFIG);
    assert(g_seen_cfg == &cfg);
    assert(dec.name[0] == '\0');
    assert(dec.ops == &custom);
    assert(dec.ctx == NULL);

    eni_dsp_features_t feat = {0};
    eni_decode_result_t result = {0};
    assert(eni_decoder_decode(&dec, &feat, &result) == ENI_ERR_TIMEOUT);
    assert(g_custom_decodes == 1);
    assert(result.count == 1);
    eni_decoder_shutdown(&dec); /* NULL shutdown hook */

    /* ops without an init hook */
    static const eni_decoder_ops_t no_init = { .name = "noinit", .decode = custom_decode };
    assert(eni_decoder_init(&dec, &no_init, NULL) == ENI_OK);
    assert(strcmp(dec.name, "noinit") == 0);
    PASS("decoder_custom_ops_dispatch");
}

static void test_decoder_long_name_truncated(void) {
    static char long_name[100];
    memset(long_name, 'n', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';
    eni_decoder_ops_t ops = { .name = long_name, .decode = custom_decode };
    eni_decoder_t dec;
    assert(eni_decoder_init(&dec, &ops, NULL) == ENI_OK);
    assert(strlen(dec.name) == sizeof(dec.name) - 1);
    assert(strncmp(dec.name, long_name, sizeof(dec.name) - 1) == 0);
    PASS("decoder_long_name_truncated");
}

/* ---- Energy decoder: class boundaries and defaults ---- */

static int energy_best(float threshold_cfg, const eni_decoder_config_t *cfgp,
                       float total_power, eni_decode_result_t *result) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.confidence_threshold = threshold_cfg;
    assert(eni_decoder_init(&dec, &eni_decoder_energy_ops, cfgp ? cfgp : &cfg) == ENI_OK);
    eni_dsp_features_t feat = {0};
    feat.total_power = total_power;
    assert(eni_decoder_decode(&dec, &feat, result) == ENI_OK);
    eni_decoder_shutdown(&dec);
    return result->best_idx;
}

static void test_energy_decoder_class_boundaries(void) {
    /* threshold 0.5: energy = sqrt(power); classes need energy strictly above
     * 4t (motor_execute), 2t (motor_intent), t (attention); else idle. */
    eni_decode_result_t r;
    assert(energy_best(0.5f, NULL, 4.0f,  &r) == 1);  /* energy 2.0 == 4t */
    assert(energy_best(0.5f, NULL, 4.41f, &r) == 0);  /* energy 2.1 > 4t */
    assert(energy_best(0.5f, NULL, 1.0f,  &r) == 2);  /* energy 1.0 == 2t */
    assert(energy_best(0.5f, NULL, 1.21f, &r) == 1);  /* energy 1.1 > 2t */
    assert(energy_best(0.5f, NULL, 0.25f, &r) == 3);  /* energy 0.5 == t */
    assert(energy_best(0.5f, NULL, 0.36f, &r) == 2);  /* energy 0.6 > t */
    assert(energy_best(0.5f, NULL, 0.0f,  &r) == 3);
    PASS("energy_decoder_class_boundaries");
}

static void test_energy_decoder_result_layout(void) {
    static const char *names[] = { "motor_execute", "motor_intent", "attention", "idle" };
    static const float conf[]  = { 0.92f, 0.78f, 0.65f, 0.95f };
    static const float power[] = { 100.0f, 1.21f, 0.36f, 0.0f };
    for (int c = 0; c < 4; c++) {
        eni_decode_result_t r;
        memset(&r, 'X', sizeof(r));
        assert(energy_best(0.5f, NULL, power[c], &r) == c);
        assert(r.count == 4);
        for (int i = 0; i < 4; i++) {
            assert(strcmp(r.intents[i].name, names[i]) == 0);
            float want = (i == c) ? conf[i] : 0.05f;
            assert(fabsf(r.intents[i].confidence - want) < 1e-6f);
        }
        /* unused slots are cleared, not left from a previous result */
        assert(r.intents[4].name[0] == '\0');
        assert(r.intents[4].confidence == 0.0f);
    }
    PASS("energy_decoder_result_layout");
}

static void test_energy_decoder_default_threshold(void) {
    /* NULL config, zero and negative thresholds all fall back to 0.5 */
    eni_decode_result_t r;
    eni_decoder_t dec;
    eni_dsp_features_t feat = {0};
    assert(eni_decoder_init(&dec, &eni_decoder_energy_ops, NULL) == ENI_OK);
    feat.total_power = 4.0f;
    assert(eni_decoder_decode(&dec, &feat, &r) == ENI_OK && r.best_idx == 1);
    feat.total_power = 4.41f;
    assert(eni_decoder_decode(&dec, &feat, &r) == ENI_OK && r.best_idx == 0);
    eni_decoder_shutdown(&dec);

    assert(energy_best(0.0f,  NULL, 4.0f,  &r) == 1);
    assert(energy_best(0.0f,  NULL, 4.41f, &r) == 0);
    assert(energy_best(-2.0f, NULL, 4.0f,  &r) == 1);
    assert(energy_best(-2.0f, NULL, 4.41f, &r) == 0);
    PASS("energy_decoder_default_threshold");
}

static void test_energy_decoder_invalid_power_is_idle(void) {
    /* Negative or NaN power gives a NaN energy; it must never be read as motor */
    eni_decode_result_t r;
    assert(energy_best(0.5f, NULL, -100.0f, &r) == 3);
    assert(energy_best(0.5f, NULL, NAN, &r) == 3);
    PASS("energy_decoder_invalid_power_is_idle");
}

/* ---- NN decoder (heuristic fallback, no model loaded) ---- */

static void nn_decode_with(int num_classes, const eni_decoder_config_t *cfgp,
                           const eni_dsp_features_t *feat, eni_decode_result_t *r) {
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.num_classes = num_classes;
    assert(eni_decoder_init(&dec, &eni_decoder_nn_ops, cfgp ? cfgp : &cfg) == ENI_OK);
    memset(r, 'X', sizeof(*r));
    assert(eni_decoder_decode(&dec, feat, r) == ENI_OK);
    eni_decoder_shutdown(&dec);
}

static void test_nn_decoder_class_count(void) {
    static const char *labels[] = {
        "idle", "attention", "motor_intent", "motor_execute",
        "relax", "focus", "imagine_left", "imagine_right",
        "imagine_forward", "imagine_back", "select", "reject",
        "confirm", "cancel", "scroll_up", "scroll_down"
    };
    eni_dsp_features_t feat = {0};
    eni_decode_result_t r;

    nn_decode_with(100, NULL, &feat, &r);     /* clamped to max */
    assert(r.count == ENI_DECODE_MAX_CLASSES);
    for (int i = 0; i < ENI_DECODE_MAX_CLASSES; i++)
        assert(strcmp(r.intents[i].name, labels[i]) == 0);

    nn_decode_with(0, NULL, &feat, &r);       /* default */
    assert(r.count == 4);
    nn_decode_with(-3, NULL, &feat, &r);
    assert(r.count == 4);

    eni_decoder_t dec;
    assert(eni_decoder_init(&dec, &eni_decoder_nn_ops, NULL) == ENI_OK);
    assert(eni_decoder_decode(&dec, &feat, &r) == ENI_OK);
    assert(r.count == 4);
    eni_decoder_shutdown(&dec);

    nn_decode_with(7, NULL, &feat, &r);
    assert(r.count == 7);
    assert(r.intents[7].name[0] == '\0');     /* result cleared past count */
    PASS("nn_decoder_class_count");
}

static void test_nn_decoder_heuristic_values(void) {
    eni_dsp_features_t feat = {0};
    eni_decode_result_t r;

    /* alpha ratio 0.75 -> idle 0.75, attention 0.25 */
    feat.total_power = 1.0f;
    feat.band_power[2] = 0.75f;
    nn_decode_with(4, NULL, &feat, &r);
    assert(r.best_idx == 0);
    assert(fabsf(r.intents[0].confidence - 0.75f) < 1e-5f);
    assert(fabsf(r.intents[1].confidence - 0.25f) < 1e-5f);
    assert(r.intents[2].confidence == 0.0f && r.intents[3].confidence == 0.0f);

    /* mobility and activity terms, normalised: raw 0.5, 0.5, 1.0, 0.0 */
    feat.band_power[2] = 0.5f;
    feat.hjorth_mobility = 2.0f;
    nn_decode_with(4, NULL, &feat, &r);
    assert(r.best_idx == 2);
    assert(strcmp(r.intents[2].name, "motor_intent") == 0);
    assert(fabsf(r.intents[0].confidence - 0.25f) < 1e-5f);
    assert(fabsf(r.intents[2].confidence - 0.50f) < 1e-5f);

    feat.hjorth_mobility = 0.0f;
    feat.hjorth_activity = 300.0f;            /* raw 0.5, 0.5, 0, 3.0 */
    nn_decode_with(4, NULL, &feat, &r);
    assert(r.best_idx == 3);
    assert(fabsf(r.intents[3].confidence - 0.75f) < 1e-5f);

    /* with 2 classes the mobility/activity terms are not used */
    nn_decode_with(2, NULL, &feat, &r);
    assert(r.count == 2);
    assert(fabsf(r.intents[0].confidence - 0.5f) < 1e-5f);
    assert(fabsf(r.intents[1].confidence - 0.5f) < 1e-5f);
    PASS("nn_decoder_heuristic_values");
}

static void test_nn_decoder_zero_power(void) {
    /* total_power 0: alpha ratio is defined as 0, so attention takes all */
    eni_dsp_features_t feat = {0};
    feat.band_power[2] = 5.0f;
    eni_decode_result_t r;
    nn_decode_with(4, NULL, &feat, &r);
    assert(r.best_idx == 1);
    assert(fabsf(r.intents[1].confidence - 1.0f) < 1e-6f);
    assert(r.intents[0].confidence == 0.0f);
    for (int i = 0; i < r.count; i++) assert(!isnan(r.intents[i].confidence));
    PASS("nn_decoder_zero_power");
}

static void test_nn_decoder_single_class(void) {
    eni_dsp_features_t feat = {0};
    feat.total_power = 2.0f;
    feat.band_power[2] = 0.5f;
    eni_decode_result_t r;
    nn_decode_with(1, NULL, &feat, &r);
    assert(r.count == 1);
    assert(r.best_idx == 0);
    assert(strcmp(r.intents[0].name, "idle") == 0);
    assert(fabsf(r.intents[0].confidence - 1.0f) < 1e-6f);
    PASS("nn_decoder_single_class");
}

int main(void) {
    printf("=== ENI Decoder Extended Tests ===\n");
    test_energy_decoder_motor_imagine();
    test_energy_decoder_attention();
    test_energy_decoder_confidence_sum();
    test_nn_decoder_zero_classes();
    test_nn_decoder_max_classes();
    test_decoder_reinit();
    test_decoder_name_preserved();
    test_decoders_do_not_share_settings();
    test_energy_decoder_low_confidence_threshold();
    test_decoder_sequential_decodes();
    test_decoder_init_invalid_args();
    test_decoder_decode_invalid_args();
    test_decoder_custom_ops_dispatch();
    test_decoder_long_name_truncated();
    test_energy_decoder_class_boundaries();
    test_energy_decoder_result_layout();
    test_energy_decoder_default_threshold();
    test_energy_decoder_invalid_power_is_idle();
    test_nn_decoder_class_count();
    test_nn_decoder_heuristic_values();
    test_nn_decoder_zero_power();
    test_nn_decoder_single_class();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
