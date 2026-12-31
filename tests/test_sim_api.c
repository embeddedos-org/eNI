// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the simulation library (sim/): the environment clock
 * (sim_environment.c), the synthetic EEG generator (sim_eeg_generator.c)
 * and the motor-imagery BCI generator (sim_bci_generator.c), through the
 * public header eni/sim.h.
 *
 * Both generators seed their own xorshift PRNG with a fixed constant at
 * init and reset, so every stream here is deterministic.
 *
 * Left out on purpose, because open pull requests change that behaviour:
 *   - idle and rest events (#406),
 *   - events whose start + duration overflows 64 bits (#514),
 *   - eni_sim_run() in ENI_SIM_CLOCK_REALTIME (#408),
 *   - the clock at rates that do not divide 1 000 000 us (#228).
 * Every rate used below (250, 500, 1000 Hz) divides 1 000 000.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/sim.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int passed = 0;
static int failed = 0;

#define CHECK(cond)                                                  \
    do {                                                             \
        if (!(cond)) {                                               \
            printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failed++;                                                \
            return;                                                  \
        }                                                            \
    } while (0)

#define RUN(fn)                                                      \
    do {                                                             \
        int before = failed;                                         \
        fn();                                                        \
        if (failed == before) {                                      \
            printf("[PASS] %s\n", #fn);                              \
            passed++;                                                \
        }                                                            \
    } while (0)

/* The generator states hold 64-channel arrays: keep them off the stack. */
static eni_sim_eeg_gen_t eeg_a, eeg_b;
static eni_sim_bci_gen_t bci_a, bci_b;
static eni_sim_eeg_config_t eeg_cfg;

/* One enabled channel with a single band of the given amplitude. */
static void eeg_one_band(uint32_t channels, eni_sim_eeg_band_t band, float amp)
{
    memset(&eeg_cfg, 0, sizeof(eeg_cfg));
    eeg_cfg.num_channels = channels;
    eeg_cfg.sample_rate_hz = 1000;
    for (uint32_t ch = 0; ch < channels; ch++) {
        eeg_cfg.channels[ch].enabled = true;
        eeg_cfg.channels[ch].amplitude[band] = amp;
    }
}

static eni_sim_bci_config_t bci_config(uint32_t channels, float noise)
{
    eni_sim_bci_config_t c;
    memset(&c, 0, sizeof(c));
    c.num_channels = channels;
    c.sample_rate_hz = 250;
    c.noise_amplitude = noise;
    return c;
}

/* Sign changes over n samples of channel 0 of a single-channel generator. */
static int eeg_sign_changes(eni_sim_eeg_gen_t *g, int n)
{
    float prev = 0.0f, s = 0.0f;
    int changes = 0;
    for (int i = 0; i < n; i++) {
        if (eni_sim_eeg_generate(g, &s, 1) != 0) return -1;
        if (i > 0 && ((prev < 0.0f) != (s < 0.0f))) changes++;
        prev = s;
    }
    return changes;
}

/* ======================================================================
 * Environment
 * ==================================================================== */

static void test_env_init_errors(void)
{
    eni_sim_env_t env;
    CHECK(eni_sim_init(NULL, 250, ENI_SIM_CLOCK_STEPPED) == -1);
    CHECK(eni_sim_init(&env, 0, ENI_SIM_CLOCK_STEPPED) == -2);
}

static void test_env_init_fields(void)
{
    eni_sim_env_t env;
    memset(&env, 0xAB, sizeof(env));
    CHECK(eni_sim_init(&env, 250, ENI_SIM_CLOCK_FAST) == 0);
    CHECK(env.initialised);
    CHECK(env.clock_mode == ENI_SIM_CLOCK_FAST);
    CHECK(env.sample_rate_hz == 250);
    CHECK(env.tick_step == 4000);
    CHECK(env.tick == 0);
    CHECK(!env.running);
    CHECK(env.eeg_gen == NULL && env.bci_gen == NULL);
    CHECK(eni_sim_get_tick(&env) == 0);
}

static void test_env_uninitialised(void)
{
    eni_sim_env_t env;
    memset(&env, 0, sizeof(env));
    env.tick = 1234; /* must not be reported while uninitialised */
    CHECK(eni_sim_step(&env) == -3);
    CHECK(eni_sim_run(&env, 3) == -3);
    CHECK(eni_sim_reset(&env) == -3);
    CHECK(eni_sim_get_tick(&env) == 0);
    CHECK(env.tick == 1234);
}

static void test_env_null(void)
{
    CHECK(eni_sim_step(NULL) == -1);
    CHECK(eni_sim_run(NULL, 1) == -1);
    CHECK(eni_sim_stop(NULL) == -1);
    CHECK(eni_sim_reset(NULL) == -1);
    CHECK(eni_sim_get_tick(NULL) == 0);
}

static void test_env_step_and_run(void)
{
    eni_sim_env_t env;
    CHECK(eni_sim_init(&env, 1000, ENI_SIM_CLOCK_STEPPED) == 0);
    CHECK(eni_sim_step(&env) == 0);
    CHECK(eni_sim_get_tick(&env) == 1000);
    CHECK(eni_sim_step(&env) == 0);
    CHECK(eni_sim_get_tick(&env) == 2000);

    CHECK(eni_sim_run(&env, 0) == 0);
    CHECK(eni_sim_get_tick(&env) == 2000);

    CHECK(eni_sim_run(&env, 10) == 0);
    CHECK(eni_sim_get_tick(&env) == 12000);
    CHECK(!env.running);
}

static void test_env_one_second(void)
{
    static const uint32_t rates[] = { 250, 500, 1000 };
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
        eni_sim_env_t env;
        CHECK(eni_sim_init(&env, rates[i], ENI_SIM_CLOCK_FAST) == 0);
        CHECK(eni_sim_run(&env, rates[i]) == 0);
        CHECK(eni_sim_get_tick(&env) == 1000000ULL);
    }
}

static void test_env_stop_and_reset(void)
{
    eni_sim_env_t env;
    CHECK(eni_sim_init(&env, 500, ENI_SIM_CLOCK_STEPPED) == 0);
    env.running = true;
    CHECK(eni_sim_stop(&env) == 0);
    CHECK(!env.running);

    CHECK(eni_sim_run(&env, 7) == 0);
    CHECK(eni_sim_get_tick(&env) == 14000);
    CHECK(eni_sim_reset(&env) == 0);
    CHECK(eni_sim_get_tick(&env) == 0);
    CHECK(!env.running);
    /* Configuration survives a reset. */
    CHECK(env.tick_step == 2000);
    CHECK(env.sample_rate_hz == 500);
    CHECK(eni_sim_step(&env) == 0);
    CHECK(eni_sim_get_tick(&env) == 2000);
}

/* ======================================================================
 * EEG generator
 * ==================================================================== */

static void test_eeg_init_errors(void)
{
    eeg_one_band(1, ENI_SIM_BAND_ALPHA, 10.0f);
    CHECK(eni_sim_eeg_init(NULL, &eeg_cfg) == -1);
    CHECK(eni_sim_eeg_init(&eeg_a, NULL) == -1);

    eeg_cfg.num_channels = 0;
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == -2);
    eeg_cfg.num_channels = ENI_SIM_MAX_CHANNELS + 1;
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == -2);
    eeg_cfg.num_channels = ENI_SIM_MAX_CHANNELS;
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    CHECK(eeg_a.initialised);
    CHECK(eeg_a.sample_count == 0);

    eeg_cfg.num_channels = 1;
    eeg_cfg.sample_rate_hz = 0;
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == -2);
}

static void test_eeg_generate_errors(void)
{
    float s[1];
    memset(&eeg_a, 0, sizeof(eeg_a));
    CHECK(eni_sim_eeg_generate(&eeg_a, s, 1) == -3);
    CHECK(eni_sim_eeg_reset(&eeg_a) == -3);
    CHECK(eni_sim_eeg_reset(NULL) == -1);

    eeg_one_band(1, ENI_SIM_BAND_ALPHA, 10.0f);
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    CHECK(eni_sim_eeg_generate(NULL, s, 1) == -1);
    CHECK(eni_sim_eeg_generate(&eeg_a, NULL, 1) == -1);
    CHECK(eeg_a.sample_count == 0);
}

static void test_eeg_disabled_and_silent_channels(void)
{
    float s[3] = { 99.0f, 99.0f, 99.0f };
    eeg_one_band(3, ENI_SIM_BAND_BETA, 20.0f);
    eeg_cfg.channels[1].enabled = false;      /* disabled: always 0 */
    eeg_cfg.channels[2].amplitude[ENI_SIM_BAND_BETA] = 0.0f; /* silent */
    eeg_cfg.channels[1].noise_amplitude = 5.0f;
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    for (int i = 0; i < 200; i++) {
        CHECK(eni_sim_eeg_generate(&eeg_a, s, 3) == 0);
        CHECK(s[1] == 0.0f);
        CHECK(s[2] == 0.0f);
    }
    CHECK(eeg_a.sample_count == 200);
}

/* A single band of amplitude A is a sinusoid bounded by A that reaches it. */
static void test_eeg_band_amplitude(void)
{
    eeg_one_band(1, ENI_SIM_BAND_ALPHA, 25.0f);
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    float peak = 0.0f, s = 0.0f;
    for (int i = 0; i < 1000; i++) {
        CHECK(eni_sim_eeg_generate(&eeg_a, &s, 1) == 0);
        CHECK(fabsf(s) <= 25.0f + 1e-3f);
        if (fabsf(s) > peak) peak = fabsf(s);
    }
    CHECK(peak > 24.5f);
}

/* Each band oscillates at the centre of its range: alpha (8-13 Hz) at
 * 10.5 Hz, beta (13-30 Hz) at 21.5 Hz, theta (4-8 Hz) at 6 Hz. One second
 * at 1000 Hz has two sign changes per cycle. */
static void test_eeg_band_frequencies(void)
{
    static const struct { eni_sim_eeg_band_t band; int changes; } cases[] = {
        { ENI_SIM_BAND_THETA, 12 },
        { ENI_SIM_BAND_ALPHA, 21 },
        { ENI_SIM_BAND_BETA,  43 },
        { ENI_SIM_BAND_GAMMA, 130 },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        eeg_one_band(1, cases[i].band, 10.0f);
        CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
        int n = eeg_sign_changes(&eeg_a, 1000);
        if (n < cases[i].changes - 1 || n > cases[i].changes + 1)
            printf("  band %d: %d sign changes, expected %d\n",
                   (int)cases[i].band, n, cases[i].changes);
        CHECK(n >= cases[i].changes - 1 && n <= cases[i].changes + 1);
    }
}

/* The phase is wrapped every sample, so it stays within one turn. */
static void test_eeg_phase_wraps(void)
{
    eeg_one_band(1, ENI_SIM_BAND_GAMMA, 1.0f);
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    float s;
    for (int i = 0; i < 5000; i++) {
        CHECK(eni_sim_eeg_generate(&eeg_a, &s, 1) == 0);
        for (int b = 0; b < ENI_SIM_BAND_COUNT; b++)
            CHECK(eeg_a.phase[0][b] >= 0.0f &&
                  eeg_a.phase[0][b] <= 2.0f * (float)M_PI + 1e-4f);
    }
}

/* Gaussian noise alone: mean near 0, standard deviation near the amplitude. */
static void test_eeg_noise_statistics(void)
{
    memset(&eeg_cfg, 0, sizeof(eeg_cfg));
    eeg_cfg.num_channels = 1;
    eeg_cfg.sample_rate_hz = 1000;
    eeg_cfg.channels[0].enabled = true;
    eeg_cfg.channels[0].noise_amplitude = 2.0f;
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    double sum = 0.0, sq = 0.0;
    const int n = 8000;
    for (int i = 0; i < n; i++) {
        float s;
        CHECK(eni_sim_eeg_generate(&eeg_a, &s, 1) == 0);
        sum += (double)s;
        sq += (double)s * (double)s;
    }
    double mean = sum / n;
    double sd = sqrt(sq / n - mean * mean);
    CHECK(fabs(mean) < 0.15);
    CHECK(sd > 1.8 && sd < 2.2);
}

/* A blink adds A * exp(-x^2/2) for x in [0, pi): with probability 1 every
 * sample is a blink in (A * exp(-pi^2/2), A]. Either knob at 0 means none. */
static void test_eeg_blink(void)
{
    const float a = 50.0f;
    const float lo = a * expf(-0.5f * (float)(M_PI * M_PI));
    memset(&eeg_cfg, 0, sizeof(eeg_cfg));
    eeg_cfg.num_channels = 3;
    eeg_cfg.sample_rate_hz = 1000;
    for (int ch = 0; ch < 3; ch++) eeg_cfg.channels[ch].enabled = true;
    eeg_cfg.channels[0].blink_probability = 1.0f;
    eeg_cfg.channels[0].blink_amplitude = a;
    eeg_cfg.channels[1].blink_probability = 0.0f;
    eeg_cfg.channels[1].blink_amplitude = a;
    eeg_cfg.channels[2].blink_probability = 1.0f;
    eeg_cfg.channels[2].blink_amplitude = 0.0f;
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    for (int i = 0; i < 500; i++) {
        float s[3];
        CHECK(eni_sim_eeg_generate(&eeg_a, s, 3) == 0);
        CHECK(s[0] >= lo - 1e-4f && s[0] <= a + 1e-4f);
        CHECK(s[1] == 0.0f);
        CHECK(s[2] == 0.0f);
    }
}

/* A blink probability of 0.25 fires on about a quarter of the samples. */
static void test_eeg_blink_rate(void)
{
    memset(&eeg_cfg, 0, sizeof(eeg_cfg));
    eeg_cfg.num_channels = 1;
    eeg_cfg.sample_rate_hz = 1000;
    eeg_cfg.channels[0].enabled = true;
    eeg_cfg.channels[0].blink_probability = 0.25f;
    eeg_cfg.channels[0].blink_amplitude = 10.0f;
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    int blinks = 0;
    for (int i = 0; i < 4000; i++) {
        float s;
        CHECK(eni_sim_eeg_generate(&eeg_a, &s, 1) == 0);
        if (s > 0.0f) blinks++;
    }
    CHECK(blinks > 850 && blinks < 1150);
}

static void eeg_full_config(void)
{
    memset(&eeg_cfg, 0, sizeof(eeg_cfg));
    eeg_cfg.num_channels = 4;
    eeg_cfg.sample_rate_hz = 250;
    for (int ch = 0; ch < 4; ch++) {
        eeg_cfg.channels[ch].enabled = true;
        for (int b = 0; b < ENI_SIM_BAND_COUNT; b++)
            eeg_cfg.channels[ch].amplitude[b] = 2.0f + (float)(ch + b);
        eeg_cfg.channels[ch].noise_amplitude = 1.5f;
        eeg_cfg.channels[ch].blink_probability = 0.05f;
        eeg_cfg.channels[ch].blink_amplitude = 80.0f;
    }
}

/* Two generators with one config give the same stream; reset replays it. */
static void test_eeg_deterministic_and_reset(void)
{
    eeg_full_config();
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    CHECK(eni_sim_eeg_init(&eeg_b, &eeg_cfg) == 0);
    float first[300][4];
    for (int i = 0; i < 300; i++) {
        float b[4];
        CHECK(eni_sim_eeg_generate(&eeg_a, first[i], 4) == 0);
        CHECK(eni_sim_eeg_generate(&eeg_b, b, 4) == 0);
        CHECK(memcmp(first[i], b, sizeof(b)) == 0);
    }
    CHECK(eeg_a.sample_count == 300);

    CHECK(eni_sim_eeg_reset(&eeg_a) == 0);
    CHECK(eeg_a.sample_count == 0);
    CHECK(eeg_a.initialised);
    for (int i = 0; i < 300; i++) {
        float s[4];
        CHECK(eni_sim_eeg_generate(&eeg_a, s, 4) == 0);
        CHECK(memcmp(first[i], s, sizeof(s)) == 0);
    }
}

/* Asking for more channels than configured writes only the configured ones;
 * asking for fewer writes only those. */
static void test_eeg_channel_clamp(void)
{
    eeg_one_band(2, ENI_SIM_BAND_ALPHA, 10.0f);
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    float s[4] = { 0.0f, 0.0f, 777.0f, 777.0f };
    CHECK(eni_sim_eeg_generate(&eeg_a, s, 4) == 0);
    CHECK(s[2] == 777.0f && s[3] == 777.0f);
    CHECK(s[0] != 0.0f || s[1] != 0.0f);

    float t[2] = { 0.0f, 555.0f };
    CHECK(eni_sim_eeg_generate(&eeg_a, t, 1) == 0);
    CHECK(t[1] == 555.0f);

    /* Zero channels requested: nothing written, but a sample still passes. */
    float u = 333.0f;
    CHECK(eni_sim_eeg_generate(&eeg_a, &u, 0) == 0);
    CHECK(u == 333.0f);
    CHECK(eeg_a.sample_count == 3);
}

/* ======================================================================
 * BCI generator
 * ==================================================================== */

static void test_bci_init_errors_and_defaults(void)
{
    eni_sim_bci_config_t c = bci_config(4, 0.0f);
    CHECK(eni_sim_bci_init(NULL, &c) == -1);
    CHECK(eni_sim_bci_init(&bci_a, NULL) == -1);
    c.num_channels = 0;
    CHECK(eni_sim_bci_init(&bci_a, &c) == -2);
    c.num_channels = ENI_SIM_MAX_CHANNELS + 1;
    CHECK(eni_sim_bci_init(&bci_a, &c) == -2);
    c.num_channels = ENI_SIM_MAX_CHANNELS;
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    c.num_channels = 4;
    c.sample_rate_hz = 0;
    CHECK(eni_sim_bci_init(&bci_a, &c) == -2);

    /* Zero and negative values fall back to the documented defaults. */
    c = bci_config(4, 0.0f);
    c.mu_frequency = -1.0f;
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    CHECK(bci_a.initialised);
    CHECK(bci_a.config.mu_frequency == 10.0f);
    CHECK(bci_a.config.beta_frequency == 22.0f);
    CHECK(bci_a.config.base_amplitude == 10.0f);
    CHECK(bci_a.num_events == 0);
    CHECK(bci_a.sample_count == 0);

    c.mu_frequency = 11.0f;
    c.beta_frequency = 20.0f;
    c.base_amplitude = 3.0f;
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    CHECK(bci_a.config.mu_frequency == 11.0f);
    CHECK(bci_a.config.beta_frequency == 20.0f);
    CHECK(bci_a.config.base_amplitude == 3.0f);
}

static void test_bci_errors(void)
{
    float s[4];
    eni_sim_bci_event_t ev = { ENI_SIM_BCI_LEFT_HAND, 0, 10, 1.0f };
    memset(&bci_a, 0, sizeof(bci_a));
    CHECK(eni_sim_bci_add_event(&bci_a, &ev) == -3);
    CHECK(eni_sim_bci_generate(&bci_a, s, 4) == -3);
    CHECK(eni_sim_bci_reset(&bci_a) == -3);
    CHECK(eni_sim_bci_reset(NULL) == -1);

    eni_sim_bci_config_t c = bci_config(4, 0.0f);
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    CHECK(eni_sim_bci_add_event(NULL, &ev) == -1);
    CHECK(eni_sim_bci_add_event(&bci_a, NULL) == -1);
    CHECK(eni_sim_bci_generate(NULL, s, 4) == -1);
    CHECK(eni_sim_bci_generate(&bci_a, NULL, 4) == -1);
    CHECK(bci_a.num_events == 0);
    CHECK(bci_a.sample_count == 0);
}

static void test_bci_event_capacity(void)
{
    eni_sim_bci_config_t c = bci_config(2, 0.0f);
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    for (uint32_t i = 0; i < ENI_SIM_MAX_EVENTS; i++) {
        eni_sim_bci_event_t ev = { ENI_SIM_BCI_FEET, i * 10, 5, 0.5f };
        CHECK(eni_sim_bci_add_event(&bci_a, &ev) == 0);
    }
    CHECK(bci_a.num_events == ENI_SIM_MAX_EVENTS);
    eni_sim_bci_event_t extra = { ENI_SIM_BCI_TONGUE, 0, 1, 1.0f };
    CHECK(eni_sim_bci_add_event(&bci_a, &extra) == -2);
    CHECK(bci_a.num_events == ENI_SIM_MAX_EVENTS);
    /* The stored copy is the caller's event. */
    CHECK(bci_a.events[3].intent == ENI_SIM_BCI_FEET);
    CHECK(bci_a.events[3].start_tick == 30);
    CHECK(bci_a.events[3].duration_ticks == 5);
    CHECK(bci_a.events[3].strength == 0.5f);
}

/* Without noise, mu (amplitude A) plus beta (A/2) stays within 1.5 A. */
static void test_bci_baseline_bounded(void)
{
    eni_sim_bci_config_t c = bci_config(8, 0.0f);
    c.base_amplitude = 4.0f;
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    float peak = 0.0f;
    for (int i = 0; i < 500; i++) {
        float s[8];
        CHECK(eni_sim_bci_generate(&bci_a, s, 8) == 0);
        for (int ch = 0; ch < 8; ch++) {
            CHECK(fabsf(s[ch]) <= 6.0f + 1e-3f);
            if (fabsf(s[ch]) > peak) peak = fabsf(s[ch]);
        }
    }
    CHECK(peak > 4.0f);
    CHECK(bci_a.sample_count == 500);
}

/* Without noise the event-free stream is the baseline; an event of strength
 * s scales suppressed channels by 1 - 0.7 s (ERD) and the others by
 * 1 + 0.3 s (ERS). */
static void check_modulation(eni_sim_bci_intent_t intent, float strength,
                             const int suppressed[4], int *ok)
{
    eni_sim_bci_config_t c = bci_config(4, 0.0f);
    *ok = 0;
    if (eni_sim_bci_init(&bci_a, &c) != 0) return;
    if (eni_sim_bci_init(&bci_b, &c) != 0) return;
    eni_sim_bci_event_t ev = { intent, 0, 1000, strength };
    if (eni_sim_bci_add_event(&bci_b, &ev) != 0) return;
    for (int i = 0; i < 50; i++) {
        float base[4], got[4];
        eni_sim_bci_generate(&bci_a, base, 4);
        eni_sim_bci_generate(&bci_b, got, 4);
        for (int ch = 0; ch < 4; ch++) {
            float k = suppressed[ch] ? 1.0f - 0.7f * strength
                                     : 1.0f + 0.3f * strength;
            if (fabsf(got[ch] - base[ch] * k) > 1e-4f) {
                printf("  intent %d ch %d sample %d: %f, expected %f\n",
                       (int)intent, ch, i, (double)got[ch],
                       (double)(base[ch] * k));
                return;
            }
        }
    }
    *ok = 1;
}

static void test_bci_modulation_by_intent(void)
{
    static const int even[4] = { 1, 0, 1, 0 };
    static const int odd[4] = { 0, 1, 0, 1 };
    static const int low[4] = { 1, 1, 0, 0 };
    int ok;
    check_modulation(ENI_SIM_BCI_LEFT_HAND, 1.0f, even, &ok);
    CHECK(ok);
    check_modulation(ENI_SIM_BCI_RIGHT_HAND, 1.0f, odd, &ok);
    CHECK(ok);
    check_modulation(ENI_SIM_BCI_FEET, 1.0f, low, &ok);
    CHECK(ok);
    check_modulation(ENI_SIM_BCI_TONGUE, 1.0f, low, &ok);
    CHECK(ok);
    check_modulation(ENI_SIM_BCI_LEFT_HAND, 0.5f, even, &ok);
    CHECK(ok);
    check_modulation(ENI_SIM_BCI_RIGHT_HAND, 0.0f, odd, &ok);
    CHECK(ok);
}

/* An event starting at sample 5 lasting 10 changes samples 5..14 only. */
static void test_bci_event_window(void)
{
    eni_sim_bci_config_t c = bci_config(2, 0.0f);
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    CHECK(eni_sim_bci_init(&bci_b, &c) == 0);
    eni_sim_bci_event_t ev = { ENI_SIM_BCI_RIGHT_HAND, 5, 10, 1.0f };
    CHECK(eni_sim_bci_add_event(&bci_b, &ev) == 0);
    for (int i = 0; i < 25; i++) {
        float base[2], got[2];
        CHECK(eni_sim_bci_generate(&bci_a, base, 2) == 0);
        CHECK(eni_sim_bci_generate(&bci_b, got, 2) == 0);
        int active = (i >= 5 && i < 15);
        /* channel 1 (odd) is suppressed by a right-hand event */
        if (active) {
            CHECK(fabsf(got[1] - base[1] * 0.3f) < 1e-4f);
            CHECK(fabsf(got[0] - base[0] * 1.3f) < 1e-4f);
        } else {
            CHECK(got[0] == base[0] && got[1] == base[1]);
        }
    }
}

/* Two back-to-back events: each applies only within its own window. */
static void test_bci_sequential_events(void)
{
    eni_sim_bci_config_t c = bci_config(2, 0.0f);
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    CHECK(eni_sim_bci_init(&bci_b, &c) == 0);
    eni_sim_bci_event_t l = { ENI_SIM_BCI_LEFT_HAND, 0, 4, 1.0f };
    eni_sim_bci_event_t r = { ENI_SIM_BCI_RIGHT_HAND, 4, 4, 1.0f };
    CHECK(eni_sim_bci_add_event(&bci_b, &l) == 0);
    CHECK(eni_sim_bci_add_event(&bci_b, &r) == 0);
    for (int i = 0; i < 10; i++) {
        float base[2], got[2];
        CHECK(eni_sim_bci_generate(&bci_a, base, 2) == 0);
        CHECK(eni_sim_bci_generate(&bci_b, got, 2) == 0);
        float k0 = 1.0f, k1 = 1.0f;
        if (i < 4)      { k0 = 0.3f; k1 = 1.3f; }
        else if (i < 8) { k0 = 1.3f; k1 = 0.3f; }
        CHECK(fabsf(got[0] - base[0] * k0) < 1e-4f);
        CHECK(fabsf(got[1] - base[1] * k1) < 1e-4f);
    }
}

/* With noise the stream is still reproducible, and reset replays it. */
static void test_bci_deterministic_and_reset(void)
{
    eni_sim_bci_config_t c = bci_config(3, 2.0f);
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    CHECK(eni_sim_bci_init(&bci_b, &c) == 0);
    float first[100][3];
    for (int i = 0; i < 100; i++) {
        float b[3];
        CHECK(eni_sim_bci_generate(&bci_a, first[i], 3) == 0);
        CHECK(eni_sim_bci_generate(&bci_b, b, 3) == 0);
        CHECK(memcmp(first[i], b, sizeof(b)) == 0);
    }
    CHECK(eni_sim_bci_reset(&bci_a) == 0);
    CHECK(bci_a.sample_count == 0);
    CHECK(bci_a.current_event == 0);
    for (int i = 0; i < 100; i++) {
        float s[3];
        CHECK(eni_sim_bci_generate(&bci_a, s, 3) == 0);
        CHECK(memcmp(first[i], s, sizeof(s)) == 0);
    }
}

/* Noise makes the stream differ from the noiseless one. */
static void test_bci_noise_changes_signal(void)
{
    eni_sim_bci_config_t quiet = bci_config(1, 0.0f);
    eni_sim_bci_config_t noisy = bci_config(1, 1.0f);
    CHECK(eni_sim_bci_init(&bci_a, &quiet) == 0);
    CHECK(eni_sim_bci_init(&bci_b, &noisy) == 0);
    double diff2 = 0.0;
    for (int i = 0; i < 2000; i++) {
        float a, b;
        CHECK(eni_sim_bci_generate(&bci_a, &a, 1) == 0);
        CHECK(eni_sim_bci_generate(&bci_b, &b, 1) == 0);
        diff2 += (double)(b - a) * (double)(b - a);
    }
    double rms = sqrt(diff2 / 2000.0);
    CHECK(rms > 0.9 && rms < 1.1);
}

static void test_bci_channel_clamp(void)
{
    eni_sim_bci_config_t c = bci_config(2, 0.0f);
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    float s[4] = { 0.0f, 0.0f, 777.0f, 777.0f };
    CHECK(eni_sim_bci_generate(&bci_a, s, 4) == 0);
    CHECK(s[2] == 777.0f && s[3] == 777.0f);
    float t[2] = { 0.0f, 555.0f };
    CHECK(eni_sim_bci_generate(&bci_a, t, 1) == 0);
    CHECK(t[1] == 555.0f);
    CHECK(bci_a.sample_count == 2);
}

/* ======================================================================
 * Environment driving the generators
 * ==================================================================== */

static void test_env_drives_generators(void)
{
    eni_sim_env_t env;
    eeg_full_config();
    eni_sim_bci_config_t c = bci_config(4, 1.0f);
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    CHECK(eni_sim_init(&env, 250, ENI_SIM_CLOCK_STEPPED) == 0);
    env.eeg_gen = &eeg_a;
    env.bci_gen = &bci_a;

    CHECK(eni_sim_run(&env, 250) == 0);
    CHECK(eni_sim_get_tick(&env) == 1000000ULL);
    CHECK(eeg_a.sample_count == 250);
    CHECK(bci_a.sample_count == 250);

    /* The environment consumed exactly 250 samples of each stream: the
     * next sample matches sample 251 of a generator run on its own. */
    CHECK(eni_sim_eeg_init(&eeg_b, &eeg_cfg) == 0);
    CHECK(eni_sim_bci_init(&bci_b, &c) == 0);
    float e1[4], e2[4], b1[4], b2[4];
    for (int i = 0; i < 250; i++) {
        CHECK(eni_sim_eeg_generate(&eeg_b, e2, 4) == 0);
        CHECK(eni_sim_bci_generate(&bci_b, b2, 4) == 0);
    }
    CHECK(eni_sim_eeg_generate(&eeg_a, e1, 4) == 0);
    CHECK(eni_sim_eeg_generate(&eeg_b, e2, 4) == 0);
    CHECK(eni_sim_bci_generate(&bci_a, b1, 4) == 0);
    CHECK(eni_sim_bci_generate(&bci_b, b2, 4) == 0);
    CHECK(memcmp(e1, e2, sizeof(e1)) == 0);
    CHECK(memcmp(b1, b2, sizeof(b1)) == 0);
}

static void test_env_reset_resets_generators(void)
{
    eni_sim_env_t env;
    eeg_full_config();
    eni_sim_bci_config_t c = bci_config(4, 1.0f);
    CHECK(eni_sim_eeg_init(&eeg_a, &eeg_cfg) == 0);
    CHECK(eni_sim_bci_init(&bci_a, &c) == 0);
    CHECK(eni_sim_eeg_init(&eeg_b, &eeg_cfg) == 0);
    CHECK(eni_sim_bci_init(&bci_b, &c) == 0);
    CHECK(eni_sim_init(&env, 500, ENI_SIM_CLOCK_FAST) == 0);
    env.eeg_gen = &eeg_a;
    env.bci_gen = &bci_a;

    CHECK(eni_sim_run(&env, 37) == 0);
    CHECK(eni_sim_reset(&env) == 0);
    CHECK(eni_sim_get_tick(&env) == 0);
    CHECK(eeg_a.sample_count == 0);
    CHECK(bci_a.sample_count == 0);

    /* After the reset both streams start over from their first sample. */
    float e1[4], e2[4], b1[4], b2[4];
    CHECK(eni_sim_eeg_generate(&eeg_a, e1, 4) == 0);
    CHECK(eni_sim_eeg_generate(&eeg_b, e2, 4) == 0);
    CHECK(eni_sim_bci_generate(&bci_a, b1, 4) == 0);
    CHECK(eni_sim_bci_generate(&bci_b, b2, 4) == 0);
    CHECK(memcmp(e1, e2, sizeof(e1)) == 0);
    CHECK(memcmp(b1, b2, sizeof(b1)) == 0);
}

/* A generator that is attached but not initialised is skipped. */
static void test_env_skips_uninitialised_generators(void)
{
    eni_sim_env_t env;
    memset(&eeg_a, 0, sizeof(eeg_a));
    memset(&bci_a, 0, sizeof(bci_a));
    CHECK(eni_sim_init(&env, 1000, ENI_SIM_CLOCK_STEPPED) == 0);
    env.eeg_gen = &eeg_a;
    env.bci_gen = &bci_a;
    CHECK(eni_sim_run(&env, 5) == 0);
    CHECK(eni_sim_get_tick(&env) == 5000);
    CHECK(eeg_a.sample_count == 0);
    CHECK(bci_a.sample_count == 0);
    CHECK(eni_sim_reset(&env) == 0);
}

int main(void)
{
    printf("=== eNI simulation library tests ===\n");

    RUN(test_env_init_errors);
    RUN(test_env_init_fields);
    RUN(test_env_uninitialised);
    RUN(test_env_null);
    RUN(test_env_step_and_run);
    RUN(test_env_one_second);
    RUN(test_env_stop_and_reset);

    RUN(test_eeg_init_errors);
    RUN(test_eeg_generate_errors);
    RUN(test_eeg_disabled_and_silent_channels);
    RUN(test_eeg_band_amplitude);
    RUN(test_eeg_band_frequencies);
    RUN(test_eeg_phase_wraps);
    RUN(test_eeg_noise_statistics);
    RUN(test_eeg_blink);
    RUN(test_eeg_blink_rate);
    RUN(test_eeg_deterministic_and_reset);
    RUN(test_eeg_channel_clamp);

    RUN(test_bci_init_errors_and_defaults);
    RUN(test_bci_errors);
    RUN(test_bci_event_capacity);
    RUN(test_bci_baseline_bounded);
    RUN(test_bci_modulation_by_intent);
    RUN(test_bci_event_window);
    RUN(test_bci_sequential_events);
    RUN(test_bci_deterministic_and_reset);
    RUN(test_bci_noise_changes_signal);
    RUN(test_bci_channel_clamp);

    RUN(test_env_drives_generators);
    RUN(test_env_reset_resets_generators);
    RUN(test_env_skips_uninitialised_generators);

    printf("\n=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
