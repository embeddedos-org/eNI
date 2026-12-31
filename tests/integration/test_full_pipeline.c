// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Full integration pipeline test: Provider → DSP → Decoder → Feedback → Safety

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include "eni/common.h"
#include "eni/dsp.h"
#include "eni/nn.h"
#include "eni/decoder.h"
#include "eni/feedback.h"
#include "eni/stim_safety.h"
#include "eni/stimulator.h"
#include "eni/provider_contract.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

extern const eni_provider_ops_t eni_provider_simulator_ops;
extern const eni_stimulator_ops_t eni_stimulator_sim_ops;

/* ── Pipeline stage tests ─────────────────────────────────────────── */

static void test_pipeline_provider_to_dsp(void) {
    /* Initialize provider */
    eni_provider_t prov;
    eni_status_t rc = eni_provider_init(&prov, &eni_provider_simulator_ops, "pipe_sim", NULL);
    assert(rc == ENI_OK);
    rc = eni_provider_start(&prov);
    assert(rc == ENI_OK);
    assert(prov.running == true);

    /* Generate synthetic signal as if from provider */
    eni_dsp_fft_ctx_t fft_ctx;
    rc = eni_dsp_fft_init(&fft_ctx, 256);
    assert(rc == ENI_OK);

    float signal[256];
    for (int i = 0; i < 256; i++) {
        signal[i] = 40.0f * sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f)
                  + 20.0f * sinf(2.0f * (float)M_PI * 22.0f * (float)i / 256.0f);
    }

    eni_dsp_features_t features;
    rc = eni_dsp_extract_features(&fft_ctx, signal, 256, 256.0f, &features);
    assert(rc == ENI_OK);
    assert(features.total_power > 0.0f);
    assert(features.band_power[2] > 0.0f); /* alpha from 10 Hz */

    eni_provider_stop(&prov);
    eni_provider_shutdown(&prov);
    PASS("pipeline_provider_to_dsp");
}

static void test_pipeline_dsp_to_decoder(void) {
    /* DSP stage */
    eni_dsp_fft_ctx_t fft_ctx;
    eni_dsp_fft_init(&fft_ctx, 256);
    float signal[256];
    for (int i = 0; i < 256; i++) {
        signal[i] = 50.0f * sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f);
    }
    eni_dsp_features_t features;
    eni_dsp_extract_features(&fft_ctx, signal, 256, 256.0f, &features);

    /* Decoder stage */
    eni_decoder_t dec;
    eni_decoder_config_t dec_cfg = {0};
    dec_cfg.confidence_threshold = 0.3f;
    eni_status_t rc = eni_decoder_init(&dec, &eni_decoder_energy_ops, &dec_cfg);
    assert(rc == ENI_OK);

    eni_decode_result_t result = {0};
    rc = eni_decoder_decode(&dec, &features, &result);
    assert(rc == ENI_OK);
    assert(result.count > 0);
    assert(result.best_idx >= 0);
    assert(result.intents[result.best_idx].confidence > 0.0f);
    assert(strlen(result.intents[result.best_idx].name) > 0);

    eni_decoder_shutdown(&dec);
    PASS("pipeline_dsp_to_decoder");
}

static void test_pipeline_decoder_to_event(void) {
    /* Decoder */
    eni_decoder_t dec;
    eni_decoder_config_t dec_cfg = {0};
    dec_cfg.confidence_threshold = 0.3f;
    eni_decoder_init(&dec, &eni_decoder_energy_ops, &dec_cfg);

    eni_dsp_features_t features = {0};
    features.total_power = 80.0f;
    features.band_power[2] = 40.0f;

    eni_decode_result_t result = {0};
    eni_decoder_decode(&dec, &features, &result);

    /* Convert decode result to event */
    eni_event_t ev;
    eni_status_t rc = eni_event_init(&ev, ENI_EVENT_INTENT, "decoder");
    assert(rc == ENI_OK);
    rc = eni_event_set_intent(&ev, result.intents[result.best_idx].name,
                              result.intents[result.best_idx].confidence);
    assert(rc == ENI_OK);
    assert(ev.type == ENI_EVENT_INTENT);
    assert(ev.payload.intent.confidence > 0.0f);

    eni_decoder_shutdown(&dec);
    PASS("pipeline_decoder_to_event");
}

static void test_pipeline_safety_check(void) {
    /* Safety subsystem */
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.5f, 300000, 1000, 50);

    eni_stim_params_t params = {0};
    params.type = ENI_STIM_HAPTIC;
    params.amplitude = 0.8f;
    params.duration_ms = 200;
    params.frequency_hz = 100.0f;

    /* Safety check should pass */
    assert(eni_stim_safety_check(&safety, &params, 0) == ENI_OK);
    eni_stim_safety_record(&safety, 0);

    /* Rate limited */
    assert(eni_stim_safety_check(&safety, &params, 500) == ENI_ERR_PERMISSION);

    /* After interval */
    assert(eni_stim_safety_check(&safety, &params, 1500) == ENI_OK);

    PASS("pipeline_safety_check");
}

static void test_pipeline_full_signal_to_intent(void) {
    /* Stage 1: Simulate provider producing neural data */
    eni_provider_t prov;
    eni_provider_init(&prov, &eni_provider_simulator_ops, "full_pipe", NULL);
    eni_provider_start(&prov);

    /* Stage 2: DSP feature extraction */
    eni_dsp_fft_ctx_t fft_ctx;
    eni_dsp_fft_init(&fft_ctx, 256);

    float signal[256];
    for (int i = 0; i < 256; i++) {
        signal[i] = 60.0f * sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f)
                  + 30.0f * sinf(2.0f * (float)M_PI * 22.0f * (float)i / 256.0f)
                  + 10.0f * sinf(2.0f * (float)M_PI * 40.0f * (float)i / 256.0f);
    }

    eni_dsp_features_t features;
    eni_dsp_extract_features(&fft_ctx, signal, 256, 256.0f, &features);
    assert(features.total_power > 0.0f);

    /* Stage 3: Decode intent */
    eni_decoder_t dec;
    eni_decoder_config_t dec_cfg = {0};
    dec_cfg.confidence_threshold = 0.3f;
    eni_decoder_init(&dec, &eni_decoder_energy_ops, &dec_cfg);

    eni_decode_result_t result = {0};
    eni_decoder_decode(&dec, &features, &result);
    assert(result.count > 0);

    /* Stage 4: Create intent event */
    eni_event_t intent_ev;
    eni_event_init(&intent_ev, ENI_EVENT_INTENT, "pipeline");
    eni_event_set_intent(&intent_ev,
                         result.intents[result.best_idx].name,
                         result.intents[result.best_idx].confidence);

    /* Stage 5: Safety check before potential feedback */
    eni_stim_safety_t safety;
    eni_stim_safety_init(&safety, 1.5f, 300000, 1000, 50);
    eni_stim_params_t stim_params = {0};
    stim_params.type = ENI_STIM_HAPTIC;
    stim_params.amplitude = 0.5f;
    stim_params.duration_ms = 100;
    assert(eni_stim_safety_check(&safety, &stim_params, 0) == ENI_OK);

    /* Verify full pipeline data flow */
    assert(intent_ev.type == ENI_EVENT_INTENT);
    assert(strlen(intent_ev.payload.intent.name) > 0);
    assert(intent_ev.payload.intent.confidence > 0.0f);

    eni_decoder_shutdown(&dec);
    eni_provider_stop(&prov);
    eni_provider_shutdown(&prov);
    PASS("pipeline_full_signal_to_intent");
}

static void test_pipeline_epoch_accumulation(void) {
    /* Simulate epoch-based processing as in real BCI */
    eni_dsp_epoch_t epoch;
    eni_dsp_epoch_init(&epoch, 256, 256.0f);

    /* Push samples one at a time (like streaming from provider) */
    for (int i = 0; i < 256; i++) {
        float sample = 40.0f * sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f);
        eni_dsp_epoch_push(&epoch, sample);
    }
    assert(eni_dsp_epoch_ready(&epoch));

    /* Process complete epoch */
    eni_dsp_fft_ctx_t fft_ctx;
    eni_dsp_fft_init(&fft_ctx, 256);
    eni_dsp_features_t features;
    eni_dsp_extract_features(&fft_ctx, epoch.samples, epoch.count, epoch.sample_rate, &features);
    assert(features.total_power > 0.0f);

    /* Reset for next epoch */
    eni_dsp_epoch_reset(&epoch);
    assert(!eni_dsp_epoch_ready(&epoch));

    PASS("pipeline_epoch_accumulation");
}

static void test_pipeline_multi_epoch_decode(void) {
    eni_dsp_fft_ctx_t fft_ctx;
    eni_dsp_fft_init(&fft_ctx, 256);

    eni_decoder_t dec;
    eni_decoder_config_t dec_cfg = {0};
    dec_cfg.confidence_threshold = 0.3f;
    eni_decoder_init(&dec, &eni_decoder_energy_ops, &dec_cfg);

    /* Process 5 epochs with different signal characteristics */
    float frequencies[] = {3.0f, 8.0f, 10.0f, 22.0f, 45.0f};
    for (int epoch = 0; epoch < 5; epoch++) {
        float signal[256];
        for (int i = 0; i < 256; i++) {
            signal[i] = 50.0f * sinf(2.0f * (float)M_PI * frequencies[epoch] * (float)i / 256.0f);
        }

        eni_dsp_features_t features;
        eni_dsp_extract_features(&fft_ctx, signal, 256, 256.0f, &features);

        eni_decode_result_t result = {0};
        assert(eni_decoder_decode(&dec, &features, &result) == ENI_OK);
        assert(result.count > 0);
    }

    eni_decoder_shutdown(&dec);
    PASS("pipeline_multi_epoch_decode");
}

static void test_pipeline_config_driven(void) {
    /* Initialize config */
    eni_config_t cfg;
    eni_status_t rc = eni_config_init(&cfg);
    assert(rc == ENI_OK);

    cfg.variant = ENI_VARIANT_FRAMEWORK;
    cfg.mode = ENI_MODE_FEATURES_INTENT;
    cfg.dsp.epoch_size = 256;
    cfg.dsp.sample_rate = 256;
    cfg.dsp.artifact_threshold = 50.0f;
    cfg.decoder.num_classes = 4;
    cfg.decoder.confidence_threshold = 0.5f;

    /* Use config to drive pipeline setup */
    eni_dsp_fft_ctx_t fft_ctx;
    rc = eni_dsp_fft_init(&fft_ctx, (int)cfg.dsp.epoch_size);
    assert(rc == ENI_OK);

    eni_decoder_t dec;
    rc = eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg.decoder);
    assert(rc == ENI_OK);

    /* Process with config-driven parameters */
    float signal[256];
    for (int i = 0; i < 256; i++) {
        signal[i] = 40.0f * sinf(2.0f * (float)M_PI * 10.0f * (float)i / (float)cfg.dsp.sample_rate);
    }

    eni_dsp_features_t features;
    eni_dsp_extract_features(&fft_ctx, signal, (int)cfg.dsp.epoch_size,
                             (float)cfg.dsp.sample_rate, &features);

    eni_decode_result_t result = {0};
    rc = eni_decoder_decode(&dec, &features, &result);
    assert(rc == ENI_OK);

    eni_decoder_shutdown(&dec);
    PASS("pipeline_config_driven");
}

static void test_pipeline_artifact_rejection(void) {
    /* Signal with artifact */
    float signal[256];
    for (int i = 0; i < 256; i++) {
        signal[i] = 40.0f * sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f);
    }
    signal[64] = 500.0f; /* eye blink artifact */

    /* Detect artifact */
    eni_dsp_artifact_t artifact = eni_dsp_artifact_detect(signal, 256, 50.0f);

    if (artifact.eye_blink || artifact.muscle || artifact.movement) {
        /* In real pipeline, we'd reject this epoch */
        assert(artifact.severity > 0.0f);
    }

    /* Clean signal should pass */
    float clean[256];
    for (int i = 0; i < 256; i++) {
        clean[i] = 40.0f * sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f);
    }
    eni_dsp_artifact_t clean_art = eni_dsp_artifact_detect(clean, 256, 100.0f);
    assert(clean_art.eye_blink == false);

    PASS("pipeline_artifact_rejection");
}

/* -- Scenarios across several epochs ------------------------------------- */

/* One epoch of a 10 Hz sine of the given amplitude at 256 Hz. Through the
 * DSP its energy (sqrt of total power) is about 0.306 x amplitude, so with
 * an energy decoder threshold of 1.0 amplitudes 2, 5, 10 and 30 land well
 * inside the idle, attention, motor_intent and motor_execute ranges
 * (energy <= 1, > 1, > 2, > 4). */
static void sine_epoch(float *buf, float amplitude) {
    for (int i = 0; i < 256; i++)
        buf[i] = amplitude * sinf(2.0f * (float)M_PI * 10.0f * (float)i / 256.0f);
}

static void decode_signal(eni_decoder_t *dec, eni_dsp_fft_ctx_t *fft_ctx,
                          const float *signal, eni_decode_result_t *result) {
    eni_dsp_features_t features;
    assert(eni_dsp_extract_features(fft_ctx, signal, 256, 256.0f, &features) == ENI_OK);
    assert(eni_decoder_decode(dec, &features, result) == ENI_OK);
}

static const char *best_name(const eni_decode_result_t *r) {
    return r->intents[r->best_idx].name;
}

/* Signal amplitude -> DSP -> energy decoder: louder signals escalate the
 * intent from idle to motor_execute, each with its own confidence, and the
 * other classes stay at 0.05. */
static void test_pipeline_energy_levels_escalate(void) {
    eni_dsp_fft_ctx_t fft_ctx;
    assert(eni_dsp_fft_init(&fft_ctx, 256) == ENI_OK);
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.confidence_threshold = 1.0f;
    assert(eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) == ENI_OK);

    static const struct { float amp; const char *intent; float conf; } levels[] = {
        { 2.0f,  "idle",          0.95f },
        { 5.0f,  "attention",     0.65f },
        { 10.0f, "motor_intent",  0.78f },
        { 30.0f, "motor_execute", 0.92f },
    };
    float signal[256];
    for (int k = 0; k < 4; k++) {
        sine_epoch(signal, levels[k].amp);
        eni_decode_result_t r;
        decode_signal(&dec, &fft_ctx, signal, &r);
        assert(r.count == 4);
        assert(strcmp(best_name(&r), levels[k].intent) == 0);
        for (int i = 0; i < r.count; i++)
            assert(r.intents[i].confidence == (i == r.best_idx ? levels[k].conf : 0.05f));
    }
    eni_decoder_shutdown(&dec);
    PASS("pipeline_energy_levels_escalate");
}

/* Samples streamed one at a time into an epoch buffer: every full epoch is
 * decoded and the buffer reset, so four seconds of signal whose amplitude
 * changes every second give four decodes that follow the amplitude. */
static void test_pipeline_streamed_epochs_follow_signal(void) {
    eni_dsp_fft_ctx_t fft_ctx;
    assert(eni_dsp_fft_init(&fft_ctx, 256) == ENI_OK);
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.confidence_threshold = 1.0f;
    assert(eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) == ENI_OK);

    eni_dsp_epoch_t epoch;
    eni_dsp_epoch_init(&epoch, 256, 256.0f);
    static const float amp[4] = { 30.0f, 2.0f, 10.0f, 5.0f };
    static const char *expect[4] = { "motor_execute", "idle", "motor_intent", "attention" };
    int decoded = 0;
    for (int n = 0; n < 4 * 256; n++) {
        int second = n / 256;
        float t = (float)(n % 256) / 256.0f;
        eni_dsp_epoch_push(&epoch, amp[second] * sinf(2.0f * (float)M_PI * 10.0f * t));
        if (eni_dsp_epoch_ready(&epoch)) {
            assert(epoch.count == 256);
            eni_decode_result_t r;
            decode_signal(&dec, &fft_ctx, epoch.samples, &r);
            assert(decoded < 4);
            assert(strcmp(best_name(&r), expect[decoded]) == 0);
            decoded++;
            eni_dsp_epoch_reset(&epoch);
        } else {
            assert(epoch.count == (n % 256) + 1);
        }
    }
    assert(decoded == 4);

    /* A full epoch that is not reset ignores further samples. */
    sine_epoch(epoch.samples, 1.0f);
    epoch.count = 256;
    float last = epoch.samples[255];
    eni_dsp_epoch_push(&epoch, 1000.0f);
    assert(epoch.count == 256);
    assert(epoch.samples[255] == last);

    eni_decoder_shutdown(&dec);
    PASS("pipeline_streamed_epochs_follow_signal");
}

/* Artifact gate in front of the decoder: epochs with a 500 uV spike are
 * flagged (blink, muscle and movement at threshold 50) and skipped; the clean
 * epochs decode exactly as they would without the gate. */
static void test_pipeline_artifact_gate_skips_epochs(void) {
    eni_dsp_fft_ctx_t fft_ctx;
    assert(eni_dsp_fft_init(&fft_ctx, 256) == ENI_OK);
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.confidence_threshold = 1.0f;
    assert(eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg) == ENI_OK);

    static const float amp[5] = { 10.0f, 10.0f, 30.0f, 5.0f, 30.0f };
    static const bool spike[5] = { false, true, false, true, false };
    static const char *expect_clean[3] = { "motor_intent", "motor_execute", "motor_execute" };
    int decoded = 0, rejected = 0;
    float signal[256];
    for (int e = 0; e < 5; e++) {
        sine_epoch(signal, amp[e]);
        if (spike[e]) signal[100] = 500.0f;
        eni_dsp_artifact_t art = eni_dsp_artifact_detect(signal, 256, 50.0f);
        bool flagged = art.eye_blink || art.muscle || art.movement;
        assert(flagged == spike[e]);
        if (flagged) {
            assert(art.eye_blink && art.muscle && art.movement);
            assert(art.severity == 1.0f);
            rejected++;
            continue;
        }
        assert(art.severity == 0.0f);
        eni_decode_result_t r;
        decode_signal(&dec, &fft_ctx, signal, &r);
        assert(strcmp(best_name(&r), expect_clean[decoded]) == 0);
        decoded++;
    }
    assert(decoded == 3);
    assert(rejected == 2);
    eni_decoder_shutdown(&dec);
    PASS("pipeline_artifact_gate_skips_epochs");
}

/* The decoder threshold taken from the configuration decides the intent for
 * one and the same epoch (energy ~3.06): 0 falls back to the default 0.5. */
static void test_pipeline_config_threshold_selects_intent(void) {
    eni_dsp_fft_ctx_t fft_ctx;
    assert(eni_dsp_fft_init(&fft_ctx, 256) == ENI_OK);
    float signal[256];
    sine_epoch(signal, 10.0f);

    static const struct { float threshold; const char *intent; } cases[] = {
        { 0.0f, "motor_execute" }, /* default 0.5: 3.06 > 4 x 0.5 */
        { 0.5f, "motor_execute" },
        { 1.0f, "motor_intent" },  /* 3.06 > 2 x 1.0 */
        { 2.0f, "attention" },     /* 3.06 > 1 x 2.0 */
        { 4.0f, "idle" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        eni_config_t cfg;
        assert(eni_config_init(&cfg) == ENI_OK);
        cfg.decoder.confidence_threshold = cases[i].threshold;
        eni_decoder_t dec;
        assert(eni_decoder_init(&dec, &eni_decoder_energy_ops, &cfg.decoder) == ENI_OK);
        eni_decode_result_t r;
        decode_signal(&dec, &fft_ctx, signal, &r);
        assert(strcmp(best_name(&r), cases[i].intent) == 0);
        eni_decoder_shutdown(&dec);
    }
    PASS("pipeline_config_threshold_selects_intent");
}

/* Simulator provider -> intent events -> feedback controller (event-only,
 * no stimulator attached). The provider yields an intent on every third
 * poll, cycling through its 7 intents; rules for move_left (haptic) and
 * select (visual) fire for exactly those intents and nothing else. */
static void test_pipeline_provider_intents_to_feedback(void) {
    eni_provider_t prov;
    assert(eni_provider_init(&prov, &eni_provider_simulator_ops, "fb_sim", NULL) == ENI_OK);

    eni_event_t ev;
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME); /* not started */
    assert(eni_provider_start(&prov) == ENI_OK);

    eni_feedback_controller_t fb;
    assert(eni_feedback_controller_init(&fb, NULL, 1.5f, 60000) == ENI_OK);
    eni_stim_params_t haptic = {0};
    haptic.type = ENI_STIM_HAPTIC;
    haptic.amplitude = 0.3f;
    haptic.duration_ms = 100;
    eni_stim_params_t visual = haptic;
    visual.type = ENI_STIM_VISUAL;
    visual.amplitude = 0.6f;
    assert(eni_feedback_controller_add_rule(&fb, "move_left", 0.75f, &haptic) == ENI_OK);
    assert(eni_feedback_controller_add_rule(&fb, "select", 0.75f, &visual) == ENI_OK);

    int intents = 0, timeouts = 0, haptics = 0, visuals = 0, unmatched = 0;
    uint64_t now_ms = 0;
    for (int poll = 1; poll <= 30; poll++) {
        memset(&ev, 0, sizeof(ev));
        eni_status_t st = eni_provider_poll(&prov, &ev);
        if (st == ENI_ERR_TIMEOUT) { timeouts++; continue; }
        assert(st == ENI_OK);
        assert(poll % 3 == 0);
        assert(ev.type == ENI_EVENT_INTENT);
        intents++;

        now_ms += 1000; /* one intent per second: never rate limited */
        eni_event_t out;
        memset(&out, 0, sizeof(out));
        st = eni_feedback_controller_evaluate(&fb, &ev, &out, now_ms);
        if (st == ENI_ERR_NOT_FOUND) { unmatched++; continue; }
        assert(st == ENI_OK);
        assert(out.type == ENI_EVENT_FEEDBACK);
        if (strcmp(ev.payload.intent.name, "move_left") == 0) {
            assert(out.payload.feedback.type == ENI_STIM_HAPTIC);
            assert(out.payload.feedback.amplitude == 0.3f);
            haptics++;
        } else {
            assert(strcmp(ev.payload.intent.name, "select") == 0);
            assert(out.payload.feedback.type == ENI_STIM_VISUAL);
            assert(out.payload.feedback.amplitude == 0.6f);
            visuals++;
        }
    }
    /* 10 intents: cycles 0..9 -> move_left at 0 and 7, select at 2 and 9. */
    assert(intents == 10 && timeouts == 20);
    assert(haptics == 2 && visuals == 2 && unmatched == 6);
    assert(fb.safety.total_count == 4);

    eni_feedback_controller_shutdown(&fb);
    eni_provider_stop(&prov);
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME); /* stopped */
    eni_provider_shutdown(&prov);
    PASS("pipeline_provider_intents_to_feedback");
}

int main(void) {
    printf("=== ENI Full Pipeline Integration Tests ===\n");
    test_pipeline_provider_to_dsp();
    test_pipeline_dsp_to_decoder();
    test_pipeline_decoder_to_event();
    test_pipeline_safety_check();
    test_pipeline_full_signal_to_intent();
    test_pipeline_epoch_accumulation();
    test_pipeline_multi_epoch_decode();
    test_pipeline_config_driven();
    test_pipeline_artifact_rejection();
    test_pipeline_energy_levels_escalate();
    test_pipeline_streamed_epochs_follow_signal();
    test_pipeline_artifact_gate_skips_epochs();
    test_pipeline_config_threshold_selects_intent();
    test_pipeline_provider_intents_to_feedback();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
