// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/stimulator.h"
#include "stimulator_sim.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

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

/* Each stimulator keeps its own status; they used to share one. */
static void test_sim_two_instances(void) {
    eni_stimulator_t a, b;
    eni_stim_status_t status;
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));

    eni_stim_params_t pa = {0}, pb = {0};
    pa.type = ENI_STIM_HAPTIC;
    pa.amplitude = 0.5f;
    pb.type = ENI_STIM_VISUAL;
    pb.amplitude = 0.2f;

    assert(eni_stimulator_sim_ops.init(&a, NULL) == ENI_OK);
    assert(eni_stimulator_sim_ops.stimulate(&a, &pa) == ENI_OK);
    assert(eni_stimulator_sim_ops.init(&b, NULL) == ENI_OK);
    assert(eni_stimulator_sim_ops.get_status(&a, &status) == ENI_OK);
    assert(status.active && status.total_stimulations == 1);

    assert(eni_stimulator_sim_ops.stimulate(&b, &pb) == ENI_OK);
    assert(eni_stimulator_sim_ops.stop(&b) == ENI_OK);
    eni_stimulator_sim_ops.shutdown(&b);
    assert(eni_stimulator_sim_ops.get_status(&a, &status) == ENI_OK);
    assert(status.active && status.total_stimulations == 1);
    assert(status.current_type == ENI_STIM_HAPTIC);

    /* After shutdown the calls report an error. */
    assert(eni_stimulator_sim_ops.stimulate(&b, &pb) == ENI_ERR_INVALID);
    assert(eni_stimulator_sim_ops.get_status(&b, &status) == ENI_ERR_INVALID);

    eni_stimulator_sim_ops.shutdown(&a);
    PASS("sim_two_instances");
}

int main(void) {
    printf("=== ENI Stimulator Tests ===\n");
    test_sim_init();
    test_sim_stimulate();
    test_sim_stop();
    test_sim_all_types();
    test_sim_two_instances();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
