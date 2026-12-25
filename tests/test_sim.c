// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the simulation environment clock (sim/src/sim_environment.c).
 *
 * env->tick is the simulated time in microseconds. After sample_rate_hz
 * steps exactly one second has been simulated, whatever the rate.
 */
#include <stdio.h>
#include "eni/sim.h"

static int passed = 0;
static int failed = 0;

/* One second of steps must advance the clock by exactly 1 000 000 us, also
 * at rates that do not divide 1 000 000 (256 Hz: 3906.25 us per sample). */
static void test_sim_tick_one_second(void)
{
    static const uint32_t rates[] = { 250, 256, 300, 500, 512, 1000 };
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
        eni_sim_env_t env;
        if (eni_sim_init(&env, rates[i], ENI_SIM_CLOCK_STEPPED) != 0) {
            printf("  FAIL: init at %u Hz\n", rates[i]);
            failed++;
            return;
        }
        for (uint32_t s = 0; s < rates[i]; s++) eni_sim_step(&env);
        uint64_t tick = eni_sim_get_tick(&env);
        if (tick != 1000000ULL) {
            printf("  FAIL: %u steps at %u Hz -> tick %llu us, expected 1000000\n",
                   rates[i], rates[i], (unsigned long long)tick);
            failed++;
            return;
        }
    }
    printf("[PASS] sim_tick_one_second\n");
    passed++;
}

/* reset() restarts the clock from zero. */
static void test_sim_tick_reset(void)
{
    eni_sim_env_t env;
    eni_sim_init(&env, 256, ENI_SIM_CLOCK_STEPPED);
    eni_sim_run(&env, 100);
    eni_sim_reset(&env);
    for (uint32_t s = 0; s < 256; s++) eni_sim_step(&env);
    if (eni_sim_get_tick(&env) != 1000000ULL) {
        printf("  FAIL: after reset, 256 steps at 256 Hz -> tick %llu us\n",
               (unsigned long long)eni_sim_get_tick(&env));
        failed++;
        return;
    }
    printf("[PASS] sim_tick_reset\n");
    passed++;
}

int main(void)
{
    printf("=== ENI Simulation Environment Tests ===\n");
    test_sim_tick_one_second();
    test_sim_tick_reset();
    printf("\nResults: %d passed, %d failed\n", passed, failed);
    return failed > 0 ? 1 : 0;
}
