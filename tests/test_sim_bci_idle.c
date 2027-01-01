// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// sim/src/sim_bci_generator.c: idle and rest events leave the signal alone.
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include "eni/sim.h"

#define CHANNELS 4

/* First sample of every channel, with one event of full strength scheduled. */
static void first_sample(eni_sim_bci_intent_t intent, bool with_event, float *out)
{
    eni_sim_bci_gen_t gen;
    eni_sim_bci_config_t cfg;
    memset(&cfg, 0, sizeof(cfg)); /* no noise */
    cfg.num_channels = CHANNELS;
    cfg.sample_rate_hz = 250;
    assert(eni_sim_bci_init(&gen, &cfg) == 0);
    if (with_event) {
        eni_sim_bci_event_t ev = { intent, 0, 100, 1.0f };
        assert(eni_sim_bci_add_event(&gen, &ev) == 0);
    }
    assert(eni_sim_bci_generate(&gen, out, CHANNELS) == 0);
}

int main(void)
{
    float base[CHANNELS], idle[CHANNELS], rest[CHANNELS], left[CHANNELS];
    first_sample(ENI_SIM_BCI_IDLE, false, base);
    first_sample(ENI_SIM_BCI_IDLE, true, idle);
    first_sample(ENI_SIM_BCI_REST, true, rest);
    first_sample(ENI_SIM_BCI_LEFT_HAND, true, left);

    for (int ch = 0; ch < CHANNELS; ch++) {
        printf("ch%d base %.3f idle %.3f rest %.3f left %.3f\n", ch,
               (double)base[ch], (double)idle[ch], (double)rest[ch], (double)left[ch]);
        assert(idle[ch] == base[ch]);
        assert(rest[ch] == base[ch]);
        /* Motor imagery still modulates: 0.3x on even channels, 1.3x on odd. */
        assert(fabsf(left[ch] - base[ch] * (ch % 2 == 0 ? 0.3f : 1.3f)) < 1e-3f);
    }
    printf("[PASS] sim_bci_idle\n");
    return 0;
}
