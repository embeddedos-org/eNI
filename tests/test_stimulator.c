// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/stimulator.h"
#include "stimulator_sim.h"
#include "eni/feedback.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

/* ---- ops table and init ---- */

static void sim_open(eni_stimulator_t *stim) {
    memset(stim, 0, sizeof(*stim));
    stim->ops = &eni_stimulator_sim_ops;
    assert(eni_stimulator_sim_ops.init(stim, NULL) == ENI_OK);
}

static eni_stim_params_t sim_params(eni_stim_type_t type, uint8_t ch, float amp) {
    eni_stim_params_t p;
    memset(&p, 0, sizeof(p));
    p.type = type;
    p.channel = ch;
    p.amplitude = amp;
    p.duration_ms = 0;   /* no duration: stays active until stop() */
    return p;
}

static void test_sim_ops_table(void) {
    assert(eni_stimulator_sim_ops.name != NULL);
    assert(strcmp(eni_stimulator_sim_ops.name, "simulator") == 0);
    assert(eni_stimulator_sim_ops.init != NULL);
    assert(eni_stimulator_sim_ops.stimulate != NULL);
    assert(eni_stimulator_sim_ops.stop != NULL);
    assert(eni_stimulator_sim_ops.get_status != NULL);
    assert(eni_stimulator_sim_ops.shutdown != NULL);
    PASS("sim_ops_table");
}

static void test_sim_init_supported_types(void) {
    eni_stimulator_t stim;
    sim_open(&stim);
    uint32_t want = (1u << ENI_STIM_VISUAL) | (1u << ENI_STIM_AUDITORY) |
                    (1u << ENI_STIM_HAPTIC) | (1u << ENI_STIM_NEURAL) |
                    (1u << ENI_STIM_TACS) | (1u << ENI_STIM_TDCS);
    assert(stim.supported_types == want);
    assert(stim.active == false);

    eni_stim_status_t st;
    memset(&st, 0xA5, sizeof(st));
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.active == false);
    assert(st.total_stimulations == 0);
    assert(st.current_amplitude == 0.0f);
    assert(st.elapsed_ms == 0);
    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_init_supported_types");
}

/* ---- status tracking ---- */

static void test_sim_status_tracks_last_stimulation(void) {
    eni_stimulator_t stim;
    eni_stim_status_t st;
    sim_open(&stim);

    eni_stim_params_t a = sim_params(ENI_STIM_AUDITORY, 3, 0.25f);
    assert(eni_stimulator_sim_ops.stimulate(&stim, &a) == ENI_OK);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.active == true);
    assert(st.current_type == ENI_STIM_AUDITORY);
    assert(st.current_amplitude == 0.25f);
    assert(st.total_stimulations == 1);

    /* a second stimulation replaces type and amplitude and counts once more */
    eni_stim_params_t b = sim_params(ENI_STIM_TDCS, 0, 1.5f);
    assert(eni_stimulator_sim_ops.stimulate(&stim, &b) == ENI_OK);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.current_type == ENI_STIM_TDCS);
    assert(st.current_amplitude == 1.5f);
    assert(st.total_stimulations == 2);
    assert(stim.active == true);

    /* get_status is a read: calling it again changes nothing */
    eni_stim_status_t again;
    assert(eni_stimulator_sim_ops.get_status(&stim, &again) == ENI_OK);
    assert(again.total_stimulations == 2 && again.current_type == ENI_STIM_TDCS);
    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_status_tracks_last_stimulation");
}

static void test_sim_stop_and_restart(void) {
    eni_stimulator_t stim;
    eni_stim_status_t st;
    sim_open(&stim);

    /* stop while idle is accepted and changes nothing */
    assert(eni_stimulator_sim_ops.stop(&stim) == ENI_OK);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.active == false && st.total_stimulations == 0);

    eni_stim_params_t p = sim_params(ENI_STIM_NEURAL, 1, 0.5f);
    assert(eni_stimulator_sim_ops.stimulate(&stim, &p) == ENI_OK);
    assert(eni_stimulator_sim_ops.stop(&stim) == ENI_OK);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.active == false);
    assert(stim.active == false);
    assert(st.total_stimulations == 1);       /* stop does not uncount */

    /* stop twice: still stopped */
    assert(eni_stimulator_sim_ops.stop(&stim) == ENI_OK);
    assert(stim.active == false);

    /* a new stimulation after stop is active again */
    assert(eni_stimulator_sim_ops.stimulate(&stim, &p) == ENI_OK);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.active == true && stim.active == true);
    assert(st.total_stimulations == 2);
    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_stop_and_restart");
}

static void test_sim_amplitude_boundaries(void) {
    eni_stimulator_t stim;
    eni_stim_status_t st;
    sim_open(&stim);
    eni_stim_params_t zero = sim_params(ENI_STIM_VISUAL, 0, 0.0f);
    assert(eni_stimulator_sim_ops.stimulate(&stim, &zero) == ENI_OK);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.current_amplitude == 0.0f && st.active == true);

    eni_stim_params_t top = sim_params(ENI_STIM_TACS, 255, ENI_STIM_ABSOLUTE_MAX_AMPLITUDE);
    assert(eni_stimulator_sim_ops.stimulate(&stim, &top) == ENI_OK);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.current_amplitude == ENI_STIM_ABSOLUTE_MAX_AMPLITUDE);
    assert(st.current_type == ENI_STIM_TACS);
    assert(st.total_stimulations == 2);
    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_amplitude_boundaries");
}

/* ---- error paths ---- */

static void test_sim_null_args(void) {
    eni_stimulator_t stim;
    eni_stim_status_t st;
    sim_open(&stim);
    eni_stim_params_t p = sim_params(ENI_STIM_HAPTIC, 0, 0.5f);

    assert(eni_stimulator_sim_ops.stimulate(NULL, &p) == ENI_ERR_INVALID);
    assert(eni_stimulator_sim_ops.stimulate(&stim, NULL) == ENI_ERR_INVALID);
    assert(eni_stimulator_sim_ops.stop(NULL) == ENI_ERR_INVALID);
    assert(eni_stimulator_sim_ops.get_status(NULL, &st) == ENI_ERR_INVALID);
    assert(eni_stimulator_sim_ops.get_status(&stim, NULL) == ENI_ERR_INVALID);
    eni_stimulator_sim_ops.shutdown(NULL);     /* must not crash */

    /* the rejected calls did not stimulate */
    assert(stim.active == false);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.total_stimulations == 0 && st.active == false);
    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_null_args");
}

static void test_sim_shutdown_and_reinit(void) {
    eni_stimulator_t stim;
    eni_stim_status_t st;
    sim_open(&stim);
    eni_stim_params_t p = sim_params(ENI_STIM_HAPTIC, 2, 0.7f);
    assert(eni_stimulator_sim_ops.stimulate(&stim, &p) == ENI_OK);
    assert(stim.active == true);

    eni_stimulator_sim_ops.shutdown(&stim);
    assert(stim.ctx == NULL);
    assert(stim.active == false);
    assert(stim.ops == &eni_stimulator_sim_ops);   /* caller's fields kept */

    /* init again: a fresh stimulator with no history */
    assert(eni_stimulator_sim_ops.init(&stim, NULL) == ENI_OK);
    assert(stim.ctx != NULL);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.total_stimulations == 0);
    assert(st.active == false);
    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_shutdown_and_reinit");
}

/* ---- integration: feedback controller driving the simulator ---- */

static eni_event_t intent_event(const char *name, float conf) {
    eni_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = ENI_EVENT_INTENT;
    strncpy(ev.payload.intent.name, name, sizeof(ev.payload.intent.name) - 1);
    ev.payload.intent.confidence = conf;
    return ev;
}

static void test_sim_driven_by_feedback_controller(void) {
    eni_stimulator_t stim;
    eni_stim_status_t st;
    eni_feedback_controller_t ctrl;
    eni_event_t fb;
    sim_open(&stim);
    assert(eni_feedback_controller_init(&ctrl, &stim, 1.0f, 1000) == ENI_OK);

    eni_stim_params_t ok = sim_params(ENI_STIM_HAPTIC, 4, 0.6f);
    ok.duration_ms = 100;
    ok.frequency_hz = 40.0f;
    eni_stim_params_t too_strong = sim_params(ENI_STIM_NEURAL, 1, 1.5f);
    too_strong.duration_ms = 100;
    assert(eni_feedback_controller_add_rule(&ctrl, "grip", 0.8f, &ok) == ENI_OK);
    assert(eni_feedback_controller_add_rule(&ctrl, "zap", 0.5f, &too_strong) == ENI_OK);

    /* below the rule's confidence: no stimulation */
    eni_event_t low = intent_event("grip", 0.5f);
    assert(eni_feedback_controller_evaluate(&ctrl, &low, &fb, 0) == ENI_ERR_NOT_FOUND);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.total_stimulations == 0);

    /* matching intent: the simulator receives the rule's parameters */
    eni_event_t hit = intent_event("grip", 0.9f);
    assert(eni_feedback_controller_evaluate(&ctrl, &hit, &fb, 10000) == ENI_OK);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.total_stimulations == 1);
    assert(st.current_type == ENI_STIM_HAPTIC);
    assert(st.current_amplitude == 0.6f);
    assert(fb.type == ENI_EVENT_FEEDBACK);
    assert(fb.payload.feedback.channel == 4);
    assert(fb.payload.feedback.amplitude == 0.6f);

    /* above the 1.0 mA ceiling: refused before it reaches the simulator */
    eni_event_t zap = intent_event("zap", 0.9f);
    assert(eni_feedback_controller_evaluate(&ctrl, &zap, &fb, 20000) == ENI_ERR_PERMISSION);
    assert(eni_stimulator_sim_ops.get_status(&stim, &st) == ENI_OK);
    assert(st.total_stimulations == 1);
    assert(st.current_type == ENI_STIM_HAPTIC);

    /* shutting the controller down shuts the simulator down */
    eni_feedback_controller_shutdown(&ctrl);
    assert(stim.ctx == NULL);
    assert(stim.active == false);
    PASS("sim_driven_by_feedback_controller");
}

static void test_sim_init(void) {
    eni_stimulator_t stim;
    memset(&stim, 0, sizeof(stim));
    stim.ops = &eni_stimulator_sim_ops;
    assert(eni_stimulator_sim_ops.init(&stim, NULL) == ENI_OK);
    assert(stim.ctx != NULL);
    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_init");
}

static void test_sim_stimulate(void) {
    eni_stimulator_t stim;
    memset(&stim, 0, sizeof(stim));
    stim.ops = &eni_stimulator_sim_ops;
    eni_stimulator_sim_ops.init(&stim, NULL);

    eni_stim_params_t params = {0};
    params.type = ENI_STIM_HAPTIC;
    params.channel = 1;
    params.amplitude = 0.5f;
    params.duration_ms = 200;
    params.frequency_hz = 50.0f;
    assert(eni_stimulator_sim_ops.stimulate(&stim, &params) == ENI_OK);
    assert(stim.active == true);

    eni_stim_status_t status;
    assert(eni_stimulator_sim_ops.get_status(&stim, &status) == ENI_OK);
    assert(status.active == true);
    assert(status.total_stimulations == 1);

    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_stimulate");
}

static void test_sim_stop(void) {
    eni_stimulator_t stim;
    memset(&stim, 0, sizeof(stim));
    stim.ops = &eni_stimulator_sim_ops;
    eni_stimulator_sim_ops.init(&stim, NULL);

    eni_stim_params_t params = {0};
    params.type = ENI_STIM_VISUAL;
    params.amplitude = 1.0f;
    eni_stimulator_sim_ops.stimulate(&stim, &params);
    assert(stim.active == true);

    assert(eni_stimulator_sim_ops.stop(&stim) == ENI_OK);
    assert(stim.active == false);

    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_stop");
}

static void wait_ms(int64_t ms) {
    eni_timestamp_t t0 = eni_timestamp_now(), t;
    do {
        t = eni_timestamp_now();
    } while (((int64_t)t.sec - (int64_t)t0.sec) * 1000 +
             ((int64_t)t.nsec - (int64_t)t0.nsec) / 1000000 < ms);
}

/* A stimulation ends when its duration has passed; it used to stay active. */
static void test_sim_duration(void) {
    eni_stimulator_t stim;
    eni_stim_status_t status;
    memset(&stim, 0, sizeof(stim));
    eni_stimulator_sim_ops.init(&stim, NULL);

    eni_stim_params_t params = {0};
    params.type = ENI_STIM_HAPTIC;
    params.amplitude = 0.5f;
    params.duration_ms = 20;
    assert(eni_stimulator_sim_ops.stimulate(&stim, &params) == ENI_OK);
    wait_ms(40);
    assert(eni_stimulator_sim_ops.get_status(&stim, &status) == ENI_OK);
    assert(status.active == false);
    assert(status.elapsed_ms == 20);
    assert(stim.active == false);

    /* No duration: active until stop(), with the elapsed time counted. */
    params.duration_ms = 0;
    assert(eni_stimulator_sim_ops.stimulate(&stim, &params) == ENI_OK);
    wait_ms(20);
    assert(eni_stimulator_sim_ops.get_status(&stim, &status) == ENI_OK);
    assert(status.active == true);
    assert(status.elapsed_ms >= 19);
    assert(eni_stimulator_sim_ops.stop(&stim) == ENI_OK);
    assert(stim.active == false);

    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_duration");
}

static void test_sim_all_types(void) {
    eni_stimulator_t stim;
    memset(&stim, 0, sizeof(stim));
    stim.ops = &eni_stimulator_sim_ops;
    eni_stimulator_sim_ops.init(&stim, NULL);

    eni_stim_type_t types[] = {
        ENI_STIM_VISUAL, ENI_STIM_AUDITORY, ENI_STIM_HAPTIC,
        ENI_STIM_NEURAL, ENI_STIM_TACS, ENI_STIM_TDCS
    };
    for (int i = 0; i < 6; i++) {
        eni_stim_params_t p = {0};
        p.type = types[i];
        p.amplitude = 0.1f;
        assert(eni_stimulator_sim_ops.stimulate(&stim, &p) == ENI_OK);
    }
    eni_stim_status_t status;
    eni_stimulator_sim_ops.get_status(&stim, &status);
    assert(status.total_stimulations == 6);

    eni_stimulator_sim_ops.shutdown(&stim);
    PASS("sim_all_types");
}

int main(void) {
    printf("=== ENI Stimulator Tests ===\n");
    test_sim_ops_table();
    test_sim_init_supported_types();
    test_sim_status_tracks_last_stimulation();
    test_sim_stop_and_restart();
    test_sim_amplitude_boundaries();
    test_sim_null_args();
    test_sim_shutdown_and_reinit();
    test_sim_driven_by_feedback_controller();
    test_sim_init();
    test_sim_stimulate();
    test_sim_stop();
    test_sim_duration();
    test_sim_all_types();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
