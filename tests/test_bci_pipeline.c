// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include "eeg.h"
#ifdef ENI_HAS_NEURALINK
#include "neuralink.h"
#endif
#include "eni/dsp.h"
#include "eni/decoder.h"
#include "eni/feedback.h"
#include "stimulator_sim.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

static void test_eeg_to_dsp(void) {
    /* Init EEG provider */
    eni_eeg_config_t cfg = {0};
    cfg.channels = 8;
    cfg.sample_rate = 256;
    assert(eni_eeg_init(&cfg) == 0);
    assert(eni_eeg_connect("sim:EEG-PIPELINE") == 0);

    /* Read packets and accumulate into DSP epoch */
    eni_dsp_fft_ctx_t fft_ctx;
    eni_dsp_fft_init(&fft_ctx, 256);
    eni_dsp_epoch_t epoch;
    eni_dsp_epoch_init(&epoch, 256, 256.0f);

    for (int i = 0; i < 256; i++) {
        eni_eeg_packet_t pkt;
        eni_eeg_read_packet(&pkt);
        eni_dsp_epoch_push(&epoch, pkt.channel_data[0]);
    }
    assert(eni_dsp_epoch_ready(&epoch));

    /* Extract features */
    eni_dsp_features_t features;
    assert(eni_dsp_extract_features(&fft_ctx, epoch.samples, epoch.count,
                                     epoch.sample_rate, &features) == ENI_OK);
    assert(features.total_power > 0.0f);

    eni_eeg_deinit();
    PASS("eeg_to_dsp");
}

static void test_dsp_to_decoder(void) {
    /* Create features with known alpha dominance */
    eni_dsp_features_t features = {0};
    features.band_power[0] = 0.1f; /* delta */
    features.band_power[1] = 0.1f; /* theta */
    features.band_power[2] = 0.6f; /* alpha */
    features.band_power[3] = 0.1f; /* beta */
    features.band_power[4] = 0.1f; /* gamma */
    features.total_power = 1.0f;

    /* Decode with NN decoder */
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.num_classes = 4;
    eni_decoder_init(&dec, &eni_decoder_nn_ops, &cfg);

    eni_decode_result_t result;
    assert(eni_decoder_decode(&dec, &features, &result) == ENI_OK);
    assert(result.count == 4);
    assert(result.best_idx >= 0);
    assert(result.intents[result.best_idx].confidence > 0.0f);

    eni_decoder_shutdown(&dec);
    PASS("dsp_to_decoder");
}

static void test_decoder_to_feedback(void) {
    /* Setup stimulator */
    eni_stimulator_t stim;
    memset(&stim, 0, sizeof(stim));
    stim.ops = &eni_stimulator_sim_ops;
    eni_stimulator_sim_ops.init(&stim, NULL);

    /* Setup feedback controller */
    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &stim, 1.5f, 60000);

    /* Add rule: motor_execute → haptic feedback */
    eni_stim_params_t response = {0};
    response.type = ENI_STIM_HAPTIC;
    response.amplitude = 0.5f;
    response.duration_ms = 200;
    response.frequency_hz = 50.0f;
    eni_feedback_controller_add_rule(&ctrl, "motor_execute", 0.5f, &response);

    /* Simulate intent event */
    eni_event_t intent_ev;
    memset(&intent_ev, 0, sizeof(intent_ev));
    intent_ev.type = ENI_EVENT_INTENT;
    strncpy(intent_ev.payload.intent.name, "motor_execute", ENI_EVENT_INTENT_MAX - 1);
    intent_ev.payload.intent.confidence = 0.92f;

    eni_event_t feedback_ev;
    assert(eni_feedback_controller_evaluate(&ctrl, &intent_ev, &feedback_ev, 10000) == ENI_OK);
    assert(feedback_ev.type == ENI_EVENT_FEEDBACK);
    assert(feedback_ev.payload.feedback.type == ENI_STIM_HAPTIC);

    eni_feedback_controller_shutdown(&ctrl);
    PASS("decoder_to_feedback");
}

static void test_feedback_nan_confidence_not_triggered(void) {
    /* A NaN confidence is not >= any min_confidence, so it must not
     * pass the rule's confidence gate and drive the stimulator. */
    eni_stimulator_t stim;
    memset(&stim, 0, sizeof(stim));
    stim.ops = &eni_stimulator_sim_ops;
    eni_stimulator_sim_ops.init(&stim, NULL);

    eni_feedback_controller_t ctrl;
    eni_feedback_controller_init(&ctrl, &stim, 1.5f, 60000);

    eni_stim_params_t response = {0};
    response.type = ENI_STIM_HAPTIC;
    response.amplitude = 0.5f;
    response.duration_ms = 200;
    response.frequency_hz = 50.0f;
    eni_feedback_controller_add_rule(&ctrl, "motor_execute", 0.9f, &response);

    eni_event_t intent_ev;
    memset(&intent_ev, 0, sizeof(intent_ev));
    intent_ev.type = ENI_EVENT_INTENT;
    strncpy(intent_ev.payload.intent.name, "motor_execute", ENI_EVENT_INTENT_MAX - 1);
    intent_ev.payload.intent.confidence = NAN;

    eni_event_t feedback_ev;
    memset(&feedback_ev, 0, sizeof(feedback_ev));
    assert(eni_feedback_controller_evaluate(&ctrl, &intent_ev, &feedback_ev, 10000) == ENI_ERR_NOT_FOUND);
    assert(ctrl.safety.total_count == 0);

    eni_feedback_controller_shutdown(&ctrl);
    PASS("feedback_nan_confidence_not_triggered");
}

#ifdef ENI_HAS_NEURALINK
/* Amplitude of the simulated 10 Hz rhythm (15 uV unfiltered) in the last of
 * four seconds. */
static float neuralink_alpha(uint32_t rate, float low, float high, float notch) {
    eni_nl_config_t cfg = {0};
    cfg.channels = 1;
    cfg.sample_rate = rate;
    cfg.filter_enabled = 1;
    cfg.bandpass_low_hz = low;
    cfg.bandpass_high_hz = high;
    cfg.notch_freq_hz = notch;
    assert(eni_neuralink_init(&cfg) == 0);
    assert(eni_neuralink_connect("NL-FILTER") == 0);
    double re = 0.0, im = 0.0;
    for (uint32_t i = 0; i < 4 * rate; i++) {
        eni_nl_packet_t pkt;
        assert(eni_neuralink_read_packet(&pkt) == 0);
        if (i < 3 * rate) continue;
        double w = 2.0 * 3.14159265358979 * 10.0 * (double)i / (double)rate;
        re += (double)pkt.channel_data[0] * cos(w);
        im += (double)pkt.channel_data[0] * sin(w);
    }
    eni_neuralink_deinit();
    return (float)(2.0 * sqrt(re * re + im * im) / (double)rate);
}

/* The filter must depend on frequency. It was one fixed gain (0.06 with the
 * default band), and the notch frequency was not used. */
static void test_neuralink_filter(void) {
    float in_band = neuralink_alpha(30000, 0.5f, 300.0f, 60.0f);
    float below   = neuralink_alpha(3000, 100.0f, 300.0f, 60.0f);
    float above   = neuralink_alpha(3000, 0.5f, 1.0f, 60.0f);
    float notched = neuralink_alpha(3000, 0.5f, 300.0f, 10.0f);
    printf("    10 Hz: in band %.2f, below %.2f, above %.2f, notched %.2f\n",
           (double)in_band, (double)below, (double)above, (double)notched);
    assert(in_band > 13.5f && in_band < 16.5f);
    assert(below < 1.5f);
    assert(above < 1.5f);
    assert(notched < 1.5f);
    PASS("neuralink_filter");
}
#endif

static void test_full_pipeline(void) {
    /* 1. EEG Provider → read data */
    eni_eeg_config_t eeg_cfg = {0};
    eeg_cfg.channels = 8;
    eeg_cfg.sample_rate = 256;
    eni_eeg_init(&eeg_cfg);
    eni_eeg_connect("sim:EEG-FULL");

    /* 2. DSP → extract features */
    eni_dsp_fft_ctx_t fft_ctx;
    eni_dsp_fft_init(&fft_ctx, 256);
    eni_dsp_epoch_t epoch;
    eni_dsp_epoch_init(&epoch, 256, 256.0f);
    for (int i = 0; i < 256; i++) {
        eni_eeg_packet_t pkt;
        eni_eeg_read_packet(&pkt);
        eni_dsp_epoch_push(&epoch, pkt.channel_data[0]);
    }
    eni_dsp_features_t features;
    eni_dsp_extract_features(&fft_ctx, epoch.samples, epoch.count, 256.0f, &features);

    /* 3. Decoder → classify intent */
    eni_decoder_t dec;
    eni_decoder_config_t dec_cfg = {0};
    dec_cfg.num_classes = 4;
    eni_decoder_init(&dec, &eni_decoder_nn_ops, &dec_cfg);
    eni_decode_result_t result;
    eni_decoder_decode(&dec, &features, &result);

    /* 4. Feedback → stimulate based on intent */
    eni_stimulator_t stim;
    memset(&stim, 0, sizeof(stim));
    stim.ops = &eni_stimulator_sim_ops;
    eni_stimulator_sim_ops.init(&stim, NULL);

    eni_feedback_controller_t fb;
    eni_feedback_controller_init(&fb, &stim, 1.5f, 60000);
    eni_stim_params_t resp = {0};
    resp.type = ENI_STIM_HAPTIC;
    resp.amplitude = 0.3f;
    resp.duration_ms = 100;
    /* Add rules for all possible intents */
    eni_feedback_controller_add_rule(&fb, "idle", 0.5f, &resp);
    eni_feedback_controller_add_rule(&fb, "attention", 0.5f, &resp);
    eni_feedback_controller_add_rule(&fb, "motor_intent", 0.5f, &resp);
    eni_feedback_controller_add_rule(&fb, "motor_execute", 0.5f, &resp);

    eni_event_t intent_ev;
    memset(&intent_ev, 0, sizeof(intent_ev));
    intent_ev.type = ENI_EVENT_INTENT;
    strncpy(intent_ev.payload.intent.name, result.intents[result.best_idx].name,
            ENI_EVENT_INTENT_MAX - 1);
    intent_ev.payload.intent.confidence = result.intents[result.best_idx].confidence;

    eni_event_t feedback_ev;
    eni_status_t st = eni_feedback_controller_evaluate(&fb, &intent_ev, &feedback_ev, 50000);
    assert(st == ENI_OK);
    assert(feedback_ev.type == ENI_EVENT_FEEDBACK);

    /* Cleanup */
    eni_feedback_controller_shutdown(&fb);
    eni_decoder_shutdown(&dec);
    eni_eeg_deinit();
    PASS("full_pipeline");
}

/* -- Multi-epoch, multi-channel scenarios -------------------------------- */

#define PIPE_CH    8
#define PIPE_EPOCH 256

/* One epoch of every channel of the simulated EEG device. */
static float pipe_buf[PIPE_CH][PIPE_EPOCH];

static int read_epoch(void) {
    for (int i = 0; i < PIPE_EPOCH; i++) {
        eni_eeg_packet_t pkt;
        if (eni_eeg_read_packet(&pkt) != 0) return -1;
        if (pkt.channel_count != PIPE_CH) return -1;
        for (int ch = 0; ch < PIPE_CH; ch++) pipe_buf[ch][i] = pkt.channel_data[ch];
    }
    return 0;
}

static void start_eeg(const char *addr) {
    eni_eeg_config_t cfg = {0};
    cfg.channels = PIPE_CH;
    cfg.sample_rate = 256;
    assert(eni_eeg_init(&cfg) == 0);
    assert(eni_eeg_connect(addr) == 0);
}

static void sim_stimulator(eni_stimulator_t *stim) {
    memset(stim, 0, sizeof(*stim));
    stim->ops = &eni_stimulator_sim_ops;
    assert(eni_stimulator_sim_ops.init(stim, NULL) == ENI_OK);
}

static uint32_t stim_count(eni_stimulator_t *stim) {
    eni_stim_status_t st;
    memset(&st, 0, sizeof(st));
    assert(eni_stimulator_sim_ops.get_status(stim, &st) == ENI_OK);
    return st.total_stimulations;
}

static eni_event_t intent_event(const char *name, float confidence) {
    eni_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = ENI_EVENT_INTENT;
    strncpy(ev.payload.intent.name, name, ENI_EVENT_INTENT_MAX - 1);
    ev.payload.intent.confidence = confidence;
    return ev;
}

static eni_stim_params_t haptic(float amplitude, uint32_t duration_ms) {
    eni_stim_params_t p = {0};
    p.type = ENI_STIM_HAPTIC;
    p.channel = 2;
    p.amplitude = amplitude;
    p.duration_ms = duration_ms;
    p.frequency_hz = 80.0f;
    return p;
}

/* Every channel of the simulated device yields an epoch with power, alpha
 * (40 uV) above gamma (10 uV); the frontal channels Fp1/Fp2 carry a blink in
 * the first second (one every 3 s), which the artifact detector flags there
 * and nowhere else, and not in the second epoch. */
static void test_eeg_multichannel_epochs_and_artifacts(void) {
    start_eeg("sim:EEG-MULTI");
    eni_dsp_fft_ctx_t fft_ctx;
    assert(eni_dsp_fft_init(&fft_ctx, PIPE_EPOCH) == ENI_OK);

    for (int epoch = 0; epoch < 2; epoch++) {
        assert(read_epoch() == 0);
        for (int ch = 0; ch < PIPE_CH; ch++) {
            eni_dsp_features_t f;
            assert(eni_dsp_extract_features(&fft_ctx, pipe_buf[ch], PIPE_EPOCH,
                                            256.0f, &f) == ENI_OK);
            assert(f.total_power > 0.0f);
            assert(f.band_power[2] > f.band_power[4]);

            eni_dsp_artifact_t art = eni_dsp_artifact_detect(pipe_buf[ch], PIPE_EPOCH, 60.0f);
            bool blink_expected = (epoch == 0 && ch < 2);
            assert(art.eye_blink == blink_expected);
            if (blink_expected) assert(art.severity > 0.0f);
        }
    }
    eni_eeg_deinit();
    PASS("eeg_multichannel_epochs_and_artifacts");
}

/* The NN decoder (no model loaded) on real EEG features: 4 classes in label
 * order, confidences in [0, 1] summing to 1, best_idx is the arg-max, and
 * the same features decode to the same result. */
static void test_nn_decoder_on_eeg_epochs(void) {
    start_eeg("sim:EEG-NN");
    eni_dsp_fft_ctx_t fft_ctx;
    assert(eni_dsp_fft_init(&fft_ctx, PIPE_EPOCH) == ENI_OK);
    eni_decoder_t dec;
    eni_decoder_config_t cfg = {0};
    cfg.num_classes = 4;
    assert(eni_decoder_init(&dec, &eni_decoder_nn_ops, &cfg) == ENI_OK);

    static const char *labels[4] = {"idle", "attention", "motor_intent", "motor_execute"};
    for (int epoch = 0; epoch < 3; epoch++) {
        assert(read_epoch() == 0);
        for (int ch = 0; ch < PIPE_CH; ch++) {
            eni_dsp_features_t f;
            assert(eni_dsp_extract_features(&fft_ctx, pipe_buf[ch], PIPE_EPOCH,
                                            256.0f, &f) == ENI_OK);
            eni_decode_result_t r1, r2;
            assert(eni_decoder_decode(&dec, &f, &r1) == ENI_OK);
            assert(eni_decoder_decode(&dec, &f, &r2) == ENI_OK);
            assert(r1.count == 4);
            float sum = 0.0f;
            int argmax = 0;
            for (int i = 0; i < 4; i++) {
                assert(strcmp(r1.intents[i].name, labels[i]) == 0);
                assert(r1.intents[i].confidence >= 0.0f && r1.intents[i].confidence <= 1.0f);
                assert(r1.intents[i].confidence == r2.intents[i].confidence);
                sum += r1.intents[i].confidence;
                if (r1.intents[i].confidence > r1.intents[argmax].confidence) argmax = i;
            }
            assert(fabsf(sum - 1.0f) < 1e-4f);
            assert(r1.best_idx == argmax);
            assert(r2.best_idx == r1.best_idx);
        }
    }
    eni_decoder_shutdown(&dec);
    eni_eeg_deinit();
    PASS("nn_decoder_on_eeg_epochs");
}

/* EEG -> DSP -> NN decoder -> feedback -> simulated stimulator over three
 * one-second epochs: one stimulation per epoch, with the rule's parameters,
 * and a feedback event that carries them. */
static void test_pipeline_epochs_drive_stimulator(void) {
    start_eeg("sim:EEG-STIM");
    eni_dsp_fft_ctx_t fft_ctx;
    assert(eni_dsp_fft_init(&fft_ctx, PIPE_EPOCH) == ENI_OK);
    eni_decoder_t dec;
    eni_decoder_config_t dcfg = {0};
    dcfg.num_classes = 4;
    assert(eni_decoder_init(&dec, &eni_decoder_nn_ops, &dcfg) == ENI_OK);

    eni_stimulator_t stim;
    sim_stimulator(&stim);
    eni_feedback_controller_t fb;
    assert(eni_feedback_controller_init(&fb, &stim, 1.5f, 60000) == ENI_OK);
    static const char *labels[4] = {"idle", "attention", "motor_intent", "motor_execute"};
    eni_stim_params_t resp = haptic(0.4f, 150);
    for (int i = 0; i < 4; i++)
        assert(eni_feedback_controller_add_rule(&fb, labels[i], 0.0f, &resp) == ENI_OK);

    for (int epoch = 0; epoch < 3; epoch++) {
        assert(read_epoch() == 0);
        eni_dsp_features_t f;
        assert(eni_dsp_extract_features(&fft_ctx, pipe_buf[2], PIPE_EPOCH, 256.0f, &f) == ENI_OK);
        eni_decode_result_t r;
        assert(eni_decoder_decode(&dec, &f, &r) == ENI_OK);
        eni_event_t ev = intent_event(r.intents[r.best_idx].name,
                                      r.intents[r.best_idx].confidence);
        eni_event_t out;
        memset(&out, 0, sizeof(out));
        assert(eni_feedback_controller_evaluate(&fb, &ev, &out,
                                                (uint64_t)epoch * 1000) == ENI_OK);
        assert(out.type == ENI_EVENT_FEEDBACK);
        assert(out.payload.feedback.type == ENI_STIM_HAPTIC);
        assert(out.payload.feedback.channel == 2);
        assert(out.payload.feedback.amplitude == 0.4f);
        assert(out.payload.feedback.duration_ms == 150);
        assert(out.payload.feedback.frequency_hz == 80.0f);
        assert(stim_count(&stim) == (uint32_t)epoch + 1);
    }

    eni_stim_status_t st;
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.current_type == ENI_STIM_HAPTIC);
    assert(st.current_amplitude == 0.4f);
    assert(fb.safety.total_count == 3);

    eni_feedback_controller_shutdown(&fb);
    eni_decoder_shutdown(&dec);
    eni_eeg_deinit();
    PASS("pipeline_epochs_drive_stimulator");
}

/* Intents arriving faster than the controller's 1000 ms minimum interval
 * are refused before they reach the stimulator; so are intents below the
 * rule's confidence, intents without a rule and non-intent events. */
static void test_feedback_gates_before_stimulator(void) {
    eni_stimulator_t stim;
    sim_stimulator(&stim);
    eni_feedback_controller_t fb;
    assert(eni_feedback_controller_init(&fb, &stim, 1.5f, 60000) == ENI_OK);
    eni_stim_params_t resp = haptic(0.5f, 200);
    assert(eni_feedback_controller_add_rule(&fb, "motor_execute", 0.7f, &resp) == ENI_OK);

    eni_event_t out;
    eni_event_t go = intent_event("motor_execute", 0.9f);
    assert(eni_feedback_controller_evaluate(&fb, &go, &out, 5000) == ENI_OK);
    assert(stim_count(&stim) == 1);

    /* Too soon: 500 ms and 999 ms after the last stimulation. */
    assert(eni_feedback_controller_evaluate(&fb, &go, &out, 5500) == ENI_ERR_PERMISSION);
    assert(eni_feedback_controller_evaluate(&fb, &go, &out, 5999) == ENI_ERR_PERMISSION);
    assert(stim_count(&stim) == 1);

    /* Below the rule's confidence, an intent without a rule, a raw event. */
    eni_event_t weak = intent_event("motor_execute", 0.69f);
    assert(eni_feedback_controller_evaluate(&fb, &weak, &out, 7000) == ENI_ERR_NOT_FOUND);
    eni_event_t other = intent_event("attention", 0.99f);
    assert(eni_feedback_controller_evaluate(&fb, &other, &out, 7000) == ENI_ERR_NOT_FOUND);
    eni_event_t raw;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_RAW;
    assert(eni_feedback_controller_evaluate(&fb, &raw, &out, 7000) == ENI_ERR_INVALID);
    assert(stim_count(&stim) == 1);

    /* Exactly the interval later, at exactly the minimum confidence. */
    eni_event_t edge = intent_event("motor_execute", 0.7f);
    assert(eni_feedback_controller_evaluate(&fb, &edge, &out, 6000) == ENI_OK);
    assert(stim_count(&stim) == 2);
    assert(fb.safety.total_count == 2);

    eni_feedback_controller_shutdown(&fb);
    PASS("feedback_gates_before_stimulator");
}

/* The controller allows 100 stimulations a day: the 101st is refused and
 * never reaches the stimulator; a daily reset allows the next one. */
static void test_feedback_daily_limit_reaches_stimulator(void) {
    eni_stimulator_t stim;
    sim_stimulator(&stim);
    eni_feedback_controller_t fb;
    assert(eni_feedback_controller_init(&fb, &stim, 1.5f, 60000) == ENI_OK);
    eni_stim_params_t resp = haptic(0.2f, 50);
    assert(eni_feedback_controller_add_rule(&fb, "attention", 0.5f, &resp) == ENI_OK);

    eni_event_t ev = intent_event("attention", 0.8f);
    eni_event_t out;
    for (uint64_t i = 0; i < 100; i++)
        assert(eni_feedback_controller_evaluate(&fb, &ev, &out, 10000 + i * 1000) == ENI_OK);
    assert(stim_count(&stim) == 100);
    assert(eni_feedback_controller_evaluate(&fb, &ev, &out, 10000 + 100 * 1000) == ENI_ERR_PERMISSION);
    assert(stim_count(&stim) == 100);

    eni_stim_safety_reset_daily(&fb.safety);
    assert(eni_feedback_controller_evaluate(&fb, &ev, &out, 10000 + 101 * 1000) == ENI_OK);
    assert(stim_count(&stim) == 101);

    eni_feedback_controller_shutdown(&fb);
    PASS("feedback_daily_limit_reaches_stimulator");
}

/* A rule whose response exceeds the controller's amplitude or duration
 * ceiling never stimulates, even when its intent matches. */
static void test_feedback_unsafe_rule_never_stimulates(void) {
    eni_stimulator_t stim;
    sim_stimulator(&stim);
    eni_feedback_controller_t fb;
    assert(eni_feedback_controller_init(&fb, &stim, 1.0f, 500) == ENI_OK);
    eni_stim_params_t loud = haptic(1.2f, 100);
    eni_stim_params_t lng = haptic(0.5f, 600);
    eni_stim_params_t ok = haptic(1.0f, 500);
    assert(eni_feedback_controller_add_rule(&fb, "motor_intent", 0.5f, &loud) == ENI_OK);
    assert(eni_feedback_controller_add_rule(&fb, "motor_execute", 0.5f, &lng) == ENI_OK);
    assert(eni_feedback_controller_add_rule(&fb, "attention", 0.5f, &ok) == ENI_OK);

    eni_event_t out;
    eni_event_t a = intent_event("motor_intent", 0.9f);
    eni_event_t b = intent_event("motor_execute", 0.9f);
    eni_event_t c = intent_event("attention", 0.9f);
    assert(eni_feedback_controller_evaluate(&fb, &a, &out, 1000) == ENI_ERR_PERMISSION);
    assert(eni_feedback_controller_evaluate(&fb, &b, &out, 1000) == ENI_ERR_PERMISSION);
    assert(stim_count(&stim) == 0);
    assert(fb.safety.total_count == 0);
    /* At the ceiling itself the stimulation goes through. */
    assert(eni_feedback_controller_evaluate(&fb, &c, &out, 1000) == ENI_OK);
    assert(stim_count(&stim) == 1);

    eni_feedback_controller_shutdown(&fb);
    PASS("feedback_unsafe_rule_never_stimulates");
}

/* Disconnecting the device stops the pipeline: reads fail and the epoch is
 * not completed. Reconnecting starts the stream over, so the first epoch
 * after the reconnect equals the first epoch of the first connection. */
static void test_pipeline_disconnect_and_reconnect(void) {
    static float first[PIPE_EPOCH];
    start_eeg("sim:EEG-RECONNECT");
    assert(read_epoch() == 0);
    memcpy(first, pipe_buf[3], sizeof(first));

    eni_dsp_epoch_t epoch;
    eni_dsp_epoch_init(&epoch, PIPE_EPOCH, 256.0f);
    for (int i = 0; i < 100; i++) {
        eni_eeg_packet_t pkt;
        assert(eni_eeg_read_packet(&pkt) == 0);
        eni_dsp_epoch_push(&epoch, pkt.channel_data[3]);
    }
    assert(eni_eeg_disconnect() == 0);
    eni_eeg_packet_t pkt;
    assert(eni_eeg_read_packet(&pkt) == -1);
    assert(!eni_dsp_epoch_ready(&epoch));
    assert(epoch.count == 100);

    assert(eni_eeg_connect("sim:EEG-RECONNECT-2") == 0);
    assert(read_epoch() == 0);
    assert(memcmp(first, pipe_buf[3], sizeof(first)) == 0);
    eni_eeg_deinit();
    assert(eni_eeg_read_packet(&pkt) == -1);
    PASS("pipeline_disconnect_and_reconnect");
}

/* Shutting the controller down shuts the stimulator down and refuses any
 * further evaluation. */
static void test_feedback_shutdown_stops_stimulation(void) {
    eni_stimulator_t stim;
    sim_stimulator(&stim);
    eni_feedback_controller_t fb;
    assert(eni_feedback_controller_init(&fb, &stim, 1.5f, 60000) == ENI_OK);
    /* 60 s, so the stimulation is still running when the controller stops. */
    eni_stim_params_t resp = haptic(0.5f, 60000);
    assert(eni_feedback_controller_add_rule(&fb, "idle", 0.1f, &resp) == ENI_OK);

    eni_event_t ev = intent_event("idle", 0.9f);
    eni_event_t out;
    assert(eni_feedback_controller_evaluate(&fb, &ev, &out, 0) == ENI_OK);
    assert(stim.active);

    eni_feedback_controller_shutdown(&fb);
    assert(!fb.enabled);
    assert(!stim.active);
    assert(eni_feedback_controller_evaluate(&fb, &ev, &out, 5000) == ENI_ERR_PERMISSION);
    assert(fb.safety.total_count == 1);
    PASS("feedback_shutdown_stops_stimulation");
}

int main(void) {
    printf("=== ENI BCI Pipeline Integration Tests ===\n");
    test_eeg_to_dsp();
    test_dsp_to_decoder();
    test_decoder_to_feedback();
    test_feedback_nan_confidence_not_triggered();
#ifdef ENI_HAS_NEURALINK
    test_neuralink_filter();
#endif
    test_full_pipeline();
    test_eeg_multichannel_epochs_and_artifacts();
    test_nn_decoder_on_eeg_epochs();
    test_pipeline_epochs_drive_stimulator();
    test_feedback_gates_before_stimulator();
    test_feedback_daily_limit_reaches_stimulator();
    test_feedback_unsafe_rule_never_stimulates();
    test_pipeline_disconnect_and_reconnect();
    test_feedback_shutdown_stops_stimulation();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
