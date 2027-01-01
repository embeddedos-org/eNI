// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// sim/src/sim_environment.c: eni_sim_run() in the real-time clock mode.
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/sim.h"
#include "eni_platform/platform.h"

static uint64_t run_ms(eni_sim_clock_mode_t mode, uint32_t rate, uint32_t steps)
{
    eni_sim_env_t env;
    assert(eni_sim_init(&env, rate, mode) == 0);
    uint64_t t0 = eni_platform_monotonic_ms();
    assert(eni_sim_run(&env, steps) == 0);
    return eni_platform_monotonic_ms() - t0;
}

int main(void)
{
    /* 50 steps at 250 Hz are 200 ms of simulated time. */
    uint64_t realtime = run_ms(ENI_SIM_CLOCK_REALTIME, 250, 50);
    /* 1000 s of simulated time: the fast mode must not wait for it. */
    uint64_t fast = run_ms(ENI_SIM_CLOCK_FAST, 100, 100000);
    printf("realtime %llu ms, fast %llu ms\n",
           (unsigned long long)realtime, (unsigned long long)fast);
    assert(realtime >= 199);
    assert(fast < 30000);
    printf("[PASS] sim_realtime\n");
    return 0;
}
