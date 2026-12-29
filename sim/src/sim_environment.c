/**
 * @file sim_environment.c
 * @brief Simulation environment engine implementation.
 *
 * SPDX-License-Identifier: MIT
 */

#include "eni/sim.h"
#include "eni_platform/platform.h"
#include <string.h>

/* ---- Public API --------------------------------------------------------- */

int eni_sim_init(eni_sim_env_t *env, uint32_t sample_rate_hz,
                 eni_sim_clock_mode_t clock_mode)
{
    if (!env) return -1;
    if (sample_rate_hz == 0) return -2;

    memset(env, 0, sizeof(*env));
    env->clock_mode     = clock_mode;
    env->sample_rate_hz = sample_rate_hz;
    env->tick_step      = 1000000ULL / (uint64_t)sample_rate_hz;
    env->initialised    = true;
    return 0;
}

int eni_sim_step(eni_sim_env_t *env)
{
    if (!env) return -1;
    if (!env->initialised) return -3;

    env->tick += env->tick_step;

    /* Generate EEG samples if attached */
    if (env->eeg_gen && env->eeg_gen->initialised) {
        float buf[ENI_SIM_MAX_CHANNELS];
        eni_sim_eeg_generate(env->eeg_gen, buf,
                             env->eeg_gen->config.num_channels);
    }

    /* Generate BCI samples if attached */
    if (env->bci_gen && env->bci_gen->initialised) {
        float buf[ENI_SIM_MAX_CHANNELS];
        eni_sim_bci_generate(env->bci_gen, buf,
                             env->bci_gen->config.num_channels);
    }

    return 0;
}

/* ENI_SIM_CLOCK_REALTIME: wait until the wall clock has caught up with the
 * given number of steps. Measured from the start of the run, so that rounding
 * and late wake-ups do not add up. */
static void sim_pace(const eni_sim_env_t *env, uint64_t start_ms, uint32_t steps)
{
    uint64_t due_ms = (uint64_t)steps * 1000ULL / env->sample_rate_hz;
    uint64_t elapsed_ms = eni_platform_monotonic_ms() - start_ms;
    if (due_ms > elapsed_ms)
        eni_platform_sleep_ms((uint32_t)(due_ms - elapsed_ms));
}

int eni_sim_run(eni_sim_env_t *env, uint32_t num_steps)
{
    if (!env) return -1;
    if (!env->initialised) return -3;

    bool realtime = (env->clock_mode == ENI_SIM_CLOCK_REALTIME);
    uint64_t start_ms = realtime ? eni_platform_monotonic_ms() : 0;

    env->running = true;
    for (uint32_t i = 0; i < num_steps && env->running; i++) {
        int rc = eni_sim_step(env);
        if (rc != 0) return rc;
        if (realtime) sim_pace(env, start_ms, i + 1);
    }
    env->running = false;
    return 0;
}

int eni_sim_stop(eni_sim_env_t *env)
{
    if (!env) return -1;
    env->running = false;
    return 0;
}

int eni_sim_reset(eni_sim_env_t *env)
{
    if (!env) return -1;
    if (!env->initialised) return -3;

    env->tick    = 0;
    env->running = false;

    if (env->eeg_gen) eni_sim_eeg_reset(env->eeg_gen);
    if (env->bci_gen) eni_sim_bci_reset(env->bci_gen);

    return 0;
}

uint64_t eni_sim_get_tick(const eni_sim_env_t *env)
{
    if (!env || !env->initialised) return 0;
    return env->tick;
}
