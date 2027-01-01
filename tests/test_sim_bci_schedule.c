// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// sim/src/sim_bci_generator.c: start and end of scheduled events.
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/sim.h"

#define SAMPLES 20

static void run(const eni_sim_bci_event_t *ev, float *out)
{
    eni_sim_bci_gen_t gen;
    eni_sim_bci_config_t cfg;
    memset(&cfg, 0, sizeof(cfg)); /* no noise */
    cfg.num_channels = 1;
    cfg.sample_rate_hz = 250;
    assert(eni_sim_bci_init(&gen, &cfg) == 0);
    if (ev) assert(eni_sim_bci_add_event(&gen, ev) == 0);
    for (int i = 0; i < SAMPLES; i++)
        assert(eni_sim_bci_generate(&gen, &out[i], 1) == 0);
}

/* The event must change exactly the samples from start up to end. */
static void check(uint64_t start, uint64_t duration, uint64_t end)
{
    float base[SAMPLES], got[SAMPLES];
    eni_sim_bci_event_t ev = { ENI_SIM_BCI_LEFT_HAND, start, duration, 1.0f };
    run(NULL, base);
    run(&ev, got);
    for (uint64_t i = 0; i < SAMPLES; i++)
        assert((got[i] != base[i]) == (i >= start && i < end));
}

int main(void)
{
    check(5, 10, 15);
    check(0, UINT64_MAX, SAMPLES);
    /* start + duration does not fit in 64 bits: active from start onwards */
    check(5, UINT64_MAX, SAMPLES);
    printf("[PASS] sim_bci_schedule\n");
    return 0;
}
