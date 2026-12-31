// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the sliding-window artifact engine (common/dsp/src/artifact_removal.c).
 *
 * The per-channel running mean must be the mean of the samples in the window,
 * both while the window fills and after it is full. It used to add
 * sample / count while filling (as if the oldest slot held a real 0), so a
 * constant input settled at value * (1 + 1/2 + ... + 1/window) and a clean DC
 * offset was flagged and overwritten as an artifact on every sample.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/artifact_removal.h"

static int passed = 0;
static int failed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

/* CHECK, not assert.
 *
 * This suite is an add_test() target, so a Release configuration builds it
 * with -DNDEBUG, where assert expands to nothing -- including the
 * eni_artifact_init / eni_artifact_process calls that used to sit inside it.
 * The engine then stays zeroed, every comparison fails, and the assert that
 * was meant to report the failure is compiled away too, so the suite prints
 * [PASS] four times and exits 0 against a completely unfixed engine.
 * CHECK evaluates its condition in every configuration and records a failure
 * that main turns into a non-zero exit. */
#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failed++; \
            return; \
        } \
    } while (0)

static void config_one_channel(eni_artifact_config_t *cfg, uint32_t window)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->num_channels     = 1;
    cfg->window_size      = window;
    cfg->global_threshold = 50.0f;
    cfg->adaptive_rate    = 0.01f;
    cfg->channels[0].enabled         = true;
    cfg->channels[0].blink_threshold = 30.0f;
    cfg->channels[0].emg_threshold   = 30.0f;
}

/* xorshift32, so every run sees the same sequences. */
static uint32_t next_u32(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static float next_float(uint32_t *s, float lo, float hi)
{
    return lo + (hi - lo) * (float)(next_u32(s) & 0xFFFFFF) / 16777216.0f;
}

/* A constant input: the running mean equals it from the first sample on. */
static void test_constant_input_mean(void)
{
    const uint32_t windows[] = { 1, 2, 4, 16, 128 };
    for (size_t w = 0; w < sizeof(windows) / sizeof(windows[0]); w++) {
        eni_artifact_config_t cfg;
        eni_artifact_engine_t eng;
        config_one_channel(&cfg, windows[w]);
        cfg.channels[0].enabled = false; /* push only, no correction */
        CHECK(eni_artifact_init(&eng, &cfg) == 0);

        for (uint32_t i = 0; i < 3 * windows[w]; i++) {
            float x = 10.0f;
            CHECK(eni_artifact_process(&eng, &x, 1, NULL) == 0);
            float mean = eng.state[0].running_mean;
            if (!(fabsf(mean - 10.0f) <= 1e-4f)) {  /* NaN-safe: NaN fails */
                printf("window %u, sample %u: running mean %f, want 10\n",
                       windows[w], i + 1, (double)mean);
                CHECK(0);
            }
        }
    }
    PASS("constant_input_mean");
}

/* Random input over many seeds: the running mean tracks the true mean of the
 * last min(count, window) samples, while filling and after. */
static void test_random_input_mean_many_seeds(void)
{
    const uint32_t windows[] = { 1, 3, 8, 32, 128 };
    for (uint32_t seed = 1; seed <= 200; seed++) {
        for (size_t w = 0; w < sizeof(windows) / sizeof(windows[0]); w++) {
            const uint32_t ws = windows[w];
            eni_artifact_config_t cfg;
            eni_artifact_engine_t eng;
            config_one_channel(&cfg, ws);
            cfg.channels[0].enabled = false;
            CHECK(eni_artifact_init(&eng, &cfg) == 0);

            uint32_t rng = seed * 2654435761u;
            float offset = next_float(&rng, -200.0f, 200.0f);
            float hist[3 * 128];
            uint32_t n = 3 * ws;
            for (uint32_t i = 0; i < n; i++) {
                float x = offset + next_float(&rng, -20.0f, 20.0f);
                hist[i] = x;
                CHECK(eni_artifact_process(&eng, &x, 1, NULL) == 0);

                uint32_t len = (i + 1 < ws) ? i + 1 : ws;
                double sum = 0.0;
                for (uint32_t k = i + 1 - len; k <= i; k++) sum += (double)hist[k];
                double want = sum / (double)len;
                double got = (double)eng.state[0].running_mean;
                if (!(fabs(got - want) <= 1e-2 + 1e-4 * fabs(want))) {  /* NaN-safe */
                    printf("seed %u, window %u, sample %u: running mean %f, want %f\n",
                           seed, ws, i + 1, got, want);
                    CHECK(0);
                }
            }
        }
    }
    PASS("random_input_mean_many_seeds");
}

/* A clean signal on a DC offset (no blink, no EMG, no motion) is left alone. */
static void test_dc_offset_not_flagged(void)
{
    const float offsets[] = { 0.0f, 40.0f, 100.0f, -100.0f };
    for (size_t o = 0; o < sizeof(offsets) / sizeof(offsets[0]); o++) {
        eni_artifact_config_t cfg;
        eni_artifact_engine_t eng;
        config_one_channel(&cfg, 32);
        CHECK(eni_artifact_init(&eng, &cfg) == 0);

        uint32_t flagged = 0;
        for (uint32_t i = 0; i < 512; i++) {
            float in = offsets[o] + 2.0f * sinf(0.3f * (float)i);
            float x = in;
            eni_artifact_flag_t f = ENI_ARTIFACT_NONE;
            CHECK(eni_artifact_process(&eng, &x, 1, &f) == 0);
            if (f != ENI_ARTIFACT_NONE || x != in) flagged++;
        }
        if (flagged != 0) {
            printf("offset %.0f: %u of 512 clean samples flagged\n",
                   (double)offsets[o], flagged);
            CHECK(0);
        }
    }
    PASS("dc_offset_not_flagged");
}

/* A large step on top of the offset is still flagged as a blink. */
static void test_blink_still_flagged(void)
{
    eni_artifact_config_t cfg;
    eni_artifact_engine_t eng;
    config_one_channel(&cfg, 32);
    CHECK(eni_artifact_init(&eng, &cfg) == 0);

    for (uint32_t i = 0; i < 64; i++) {
        float x = 100.0f;
        CHECK(eni_artifact_process(&eng, &x, 1, NULL) == 0);
    }
    float x = 300.0f;
    eni_artifact_flag_t f = ENI_ARTIFACT_NONE;
    CHECK(eni_artifact_process(&eng, &x, 1, &f) == 0);
    CHECK(f & ENI_ARTIFACT_BLINK);
    /* Correction is lerp(cur, lerp(prev2, prev, 0.5), ratio) with the default
     * ratio 0.8. Both neighbours are 100, so the target is
     * 300 + 0.8 * (100 - 300) = 140. "x < 300" also accepted 0, or a large
     * negative value, which is not a correction toward the neighbours. */
    const float want_corrected = 140.0f;
    if (!(fabsf(x - want_corrected) <= 0.01f)) {  /* NaN-safe: NaN fails */
        printf("corrected sample %f, want %f (neighbours 100, input 300)\n",
               (double)x, (double)want_corrected);
        CHECK(0);
    }
    PASS("blink_still_flagged");
}

/* One channel, window 32, with a fixed threshold (adaptive_rate 0) so a
 * detector can be isolated. Thresholds of 0 disable blink/EMG. */
static void config_fixed(eni_artifact_config_t *cfg, float thresh,
                         float blink, float emg)
{
    config_one_channel(cfg, 32);
    cfg->global_threshold = thresh;
    cfg->adaptive_rate = 0.0f;
    cfg->channels[0].blink_threshold = blink;
    cfg->channels[0].emg_threshold = emg;
}

/* Feed n copies of value to channel 0, then one sample; returns its flags. */
static int settle_then(eni_artifact_engine_t *eng, float value, uint32_t n,
                       float *sample, eni_artifact_flag_t *f)
{
    for (uint32_t i = 0; i < n; i++) {
        float x = value;
        if (eni_artifact_process(eng, &x, 1, NULL) != 0) return -1;
    }
    *f = ENI_ARTIFACT_NONE;
    return eni_artifact_process(eng, sample, 1, f);
}

static void test_init_rejects_invalid_config(void)
{
    eni_artifact_config_t cfg;
    eni_artifact_engine_t eng;
    memset(&eng, 0, sizeof(eng));
    config_one_channel(&cfg, 32);

    CHECK(eni_artifact_init(NULL, &cfg) == -1);
    CHECK(eni_artifact_init(&eng, NULL) == -1);

    cfg.num_channels = 0;
    CHECK(eni_artifact_init(&eng, &cfg) == -2);
    cfg.num_channels = ENI_ARTIFACT_MAX_CHANNELS + 1;
    CHECK(eni_artifact_init(&eng, &cfg) == -2);
    cfg.num_channels = 1;
    cfg.window_size = 0;
    CHECK(eni_artifact_init(&eng, &cfg) == -2);
    cfg.window_size = ENI_ARTIFACT_WINDOW_SIZE + 1;
    CHECK(eni_artifact_init(&eng, &cfg) == -2);
    CHECK(!eng.initialised);

    /* Both maxima are accepted */
    cfg.num_channels = ENI_ARTIFACT_MAX_CHANNELS;
    cfg.window_size = ENI_ARTIFACT_WINDOW_SIZE;
    CHECK(eni_artifact_init(&eng, &cfg) == 0);
    CHECK(eng.initialised);
    PASS("init_rejects_invalid_config");
}

static void test_uninitialised_engine_refused(void)
{
    eni_artifact_engine_t eng;
    memset(&eng, 0, sizeof(eng));
    float x = 1.0f;

    CHECK(eni_artifact_process(NULL, &x, 1, NULL) == -1);
    CHECK(eni_artifact_process(&eng, NULL, 1, NULL) == -1);
    CHECK(eni_artifact_process(&eng, &x, 1, NULL) == -3);
    CHECK(eni_artifact_reset(NULL) == -1);
    CHECK(eni_artifact_reset(&eng) == -3);
    CHECK(!eni_artifact_detect_blink(NULL, 0));
    CHECK(!eni_artifact_detect_blink(&eng, 0));
    CHECK(!eni_artifact_detect_emg(NULL, 0));
    CHECK(!eni_artifact_detect_emg(&eng, 0));
    CHECK(x == 1.0f);
    PASS("uninitialised_engine_refused");
}

/* Each detector in isolation, on 64 samples of 100 then a step to 300.
 * After the step the window mean is 100 + 200/32 = 106.25, so
 * |sample - mean| = 193.75. */
static void test_detectors_in_isolation(void)
{
    eni_artifact_config_t cfg;
    eni_artifact_engine_t eng;
    eni_artifact_flag_t f;
    float x;

    /* Blink only: threshold far above the signal, EMG off */
    config_fixed(&cfg, 1e6f, 30.0f, 0.0f);
    CHECK(eni_artifact_init(&eng, &cfg) == 0);
    x = 300.0f;
    CHECK(settle_then(&eng, 100.0f, 64, &x, &f) == 0);
    CHECK(f == ENI_ARTIFACT_BLINK);

    /* EMG only: a sudden step on a flat signal is many std devs out */
    config_fixed(&cfg, 1e6f, 0.0f, 30.0f);
    CHECK(eni_artifact_init(&eng, &cfg) == 0);
    x = 300.0f;
    CHECK(settle_then(&eng, 100.0f, 64, &x, &f) == 0);
    CHECK(f == ENI_ARTIFACT_EMG);

    /* Motion only, from the per-channel threshold (160) rather than the
     * global one (1e6): 193.75 > 160, but |300| <= 2 * 160 */
    config_fixed(&cfg, 1e6f, 0.0f, 0.0f);
    cfg.channels[0].threshold = 160.0f;
    CHECK(eni_artifact_init(&eng, &cfg) == 0);
    CHECK(eng.state[0].adaptive_thresh == 160.0f);
    x = 300.0f;
    CHECK(settle_then(&eng, 100.0f, 64, &x, &f) == 0);
    CHECK(f == ENI_ARTIFACT_MOTION);

    /* Saturation only: a flat 100 against a threshold of 40 is beyond
     * 2 * 40 in magnitude while never deviating from its mean */
    config_fixed(&cfg, 40.0f, 0.0f, 0.0f);
    CHECK(eni_artifact_init(&eng, &cfg) == 0);
    x = 100.0f;
    CHECK(settle_then(&eng, 100.0f, 8, &x, &f) == 0);
    CHECK(f == ENI_ARTIFACT_SAT);

    /* Blink and EMG thresholds above the deviation: nothing flagged */
    config_fixed(&cfg, 1e6f, 250.0f, 250.0f);
    CHECK(eni_artifact_init(&eng, &cfg) == 0);
    x = 300.0f;
    CHECK(settle_then(&eng, 100.0f, 64, &x, &f) == 0);
    CHECK(f == ENI_ARTIFACT_NONE);
    CHECK(x == 300.0f);
    CHECK(eng.state[0].artifact_count == 0);
    PASS("detectors_in_isolation");
}

/* The correction blends the sample toward its two predecessors by
 * interp_ratio, clamped to [0, 1]; 0 means the default 0.8. */
static void test_interp_ratio(void)
{
    const struct { float ratio; float want; } cases[] = {
        { 0.25f, 250.0f },  /* 300 + 0.25 * (100 - 300) */
        { 1.0f,  100.0f },
        { 2.0f,  100.0f },  /* clamped to 1 */
        { 0.0f,  140.0f },  /* default 0.8 */
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        eni_artifact_config_t cfg;
        eni_artifact_engine_t eng;
        eni_artifact_flag_t f;
        config_fixed(&cfg, 1e6f, 30.0f, 0.0f);
        cfg.channels[0].interp_ratio = cases[i].ratio;
        CHECK(eni_artifact_init(&eng, &cfg) == 0);
        float x = 300.0f;
        CHECK(settle_then(&eng, 100.0f, 64, &x, &f) == 0);
        CHECK(f == ENI_ARTIFACT_BLINK);
        if (!(fabsf(x - cases[i].want) <= 0.01f)) {
            printf("ratio %.2f: corrected %f, want %f\n",
                   (double)cases[i].ratio, (double)x, (double)cases[i].want);
            CHECK(0);
        }
        CHECK(eng.state[0].artifact_count == 1);
    }
    PASS("interp_ratio");
}

/* Fewer than 3 samples in the window: no neighbours to interpolate from,
 * so a flagged sample is replaced by the window mean. */
static void test_early_artifact_uses_mean(void)
{
    eni_artifact_config_t cfg;
    eni_artifact_engine_t eng;
    config_fixed(&cfg, 1e6f, 30.0f, 0.0f);
    CHECK(eni_artifact_init(&eng, &cfg) == 0);

    float x = 300.0f;
    eni_artifact_flag_t f = ENI_ARTIFACT_NONE;
    CHECK(eni_artifact_process(&eng, &x, 1, &f) == 0);
    CHECK(f == ENI_ARTIFACT_NONE);  /* first sample is its own mean */
    x = 0.0f;
    CHECK(eni_artifact_process(&eng, &x, 1, &f) == 0);
    CHECK(f == ENI_ARTIFACT_BLINK);  /* |0 - 150| > 30 */
    CHECK(fabsf(x - 150.0f) <= 1e-3f);
    PASS("early_artifact_uses_mean");
}

/* Channels beyond the configured count are not read or written, and a
 * disabled channel passes through unflagged and uncorrected. */
static void test_channel_count_and_disabled_channel(void)
{
    eni_artifact_config_t cfg;
    eni_artifact_engine_t eng;
    config_fixed(&cfg, 1e6f, 30.0f, 0.0f);
    cfg.num_channels = 2;
    cfg.channels[1] = cfg.channels[0];
    cfg.channels[0].enabled = false;
    CHECK(eni_artifact_init(&eng, &cfg) == 0);

    const eni_artifact_flag_t sentinel = (eni_artifact_flag_t)0x40;
    for (uint32_t i = 0; i < 64; i++) {
        float s[4] = { 100.0f, 100.0f, 7.0f, 8.0f };
        CHECK(eni_artifact_process(&eng, s, 4, NULL) == 0);
    }
    float s[4] = { 300.0f, 300.0f, 7.0f, 8.0f };
    eni_artifact_flag_t f[4] = { sentinel, sentinel, sentinel, sentinel };
    CHECK(eni_artifact_process(&eng, s, 4, f) == 0);

    CHECK(f[0] == ENI_ARTIFACT_NONE && s[0] == 300.0f);   /* disabled */
    CHECK(f[1] == ENI_ARTIFACT_BLINK && s[1] < 300.0f);   /* enabled */
    CHECK(f[2] == sentinel && f[3] == sentinel);          /* beyond count */
    CHECK(s[2] == 7.0f && s[3] == 8.0f);
    CHECK(eng.state[0].artifact_count == 0 && eng.state[1].artifact_count == 1);
    /* The disabled channel still tracks its signal */
    CHECK(fabsf(eng.state[0].running_mean - 106.25f) <= 1e-3f);
    CHECK(!eni_artifact_detect_blink(&eng, 0));
    CHECK(eni_artifact_detect_blink(&eng, 1));

    /* num_channels 0: nothing processed */
    float z = 300.0f;
    eni_artifact_flag_t fz = sentinel;
    CHECK(eni_artifact_process(&eng, &z, 0, &fz) == 0);
    CHECK(fz == sentinel && z == 300.0f);
    PASS("channel_count_and_disabled_channel");
}

/* detect_blink / detect_emg report on the latest raw sample in the window. */
static void test_detect_functions(void)
{
    eni_artifact_config_t cfg;
    eni_artifact_engine_t eng;
    eni_artifact_flag_t f;
    config_fixed(&cfg, 1e6f, 30.0f, 30.0f);
    CHECK(eni_artifact_init(&eng, &cfg) == 0);

    /* Fewer than 3 samples: no verdict even for a large deviation */
    float x = 0.0f;
    CHECK(eni_artifact_process(&eng, &x, 1, NULL) == 0);
    x = 300.0f;
    CHECK(eni_artifact_process(&eng, &x, 1, NULL) == 0);
    CHECK(!eni_artifact_detect_blink(&eng, 0));
    CHECK(!eni_artifact_detect_emg(&eng, 0));

    CHECK(eni_artifact_reset(&eng) == 0);
    x = 100.0f;
    CHECK(settle_then(&eng, 100.0f, 63, &x, &f) == 0);
    CHECK(!eni_artifact_detect_blink(&eng, 0));
    CHECK(!eni_artifact_detect_emg(&eng, 0));

    x = 300.0f;
    CHECK(eni_artifact_process(&eng, &x, 1, &f) == 0);
    CHECK(f == (ENI_ARTIFACT_BLINK | ENI_ARTIFACT_EMG));
    /* x was corrected, but the window keeps the raw sample */
    CHECK(eni_artifact_detect_blink(&eng, 0));
    CHECK(eni_artifact_detect_emg(&eng, 0));
    CHECK(!eni_artifact_detect_blink(&eng, 1));  /* out of range */
    CHECK(!eni_artifact_detect_emg(&eng, 1));
    CHECK(!eni_artifact_detect_blink(&eng, ENI_ARTIFACT_MAX_CHANNELS));

    /* Same state, detectors switched off in the configuration */
    eng.config.channels[0].blink_threshold = 0.0f;
    eng.config.channels[0].emg_threshold = 0.0f;
    CHECK(!eni_artifact_detect_blink(&eng, 0));
    CHECK(!eni_artifact_detect_emg(&eng, 0));
    eng.config.channels[0].blink_threshold = 30.0f;
    eng.config.channels[0].emg_threshold = 30.0f;
    eng.config.channels[0].enabled = false;
    CHECK(!eni_artifact_detect_blink(&eng, 0));
    CHECK(!eni_artifact_detect_emg(&eng, 0));
    eng.config.channels[0].enabled = true;

    /* Threshold above the deviation (193.75) */
    eng.config.channels[0].blink_threshold = 200.0f;
    eng.config.channels[0].emg_threshold = 200.0f;
    CHECK(!eni_artifact_detect_blink(&eng, 0));
    CHECK(!eni_artifact_detect_emg(&eng, 0));
    PASS("detect_functions");
}

/* One NaN or infinite sample is replaced and flagged, and does not get into
 * the running mean, where it stayed for good: every later comparison was
 * false, so no artifact on that channel was detected again. */
static void test_non_finite_sample(void)
{
    const float bad[] = { NAN, INFINITY, -INFINITY };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        eni_artifact_config_t cfg;
        eni_artifact_engine_t eng;
        eni_artifact_flag_t f;
        config_fixed(&cfg, 1e6f, 30.0f, 0.0f);
        CHECK(eni_artifact_init(&eng, &cfg) == 0);

        float x = bad[i];
        CHECK(settle_then(&eng, 100.0f, 64, &x, &f) == 0);
        CHECK(f == ENI_ARTIFACT_SAT);
        CHECK(fabsf(x - 100.0f) <= 1e-3f);

        /* Long after it, a blink is still detected and corrected. */
        x = 300.0f;
        CHECK(settle_then(&eng, 100.0f, 64, &x, &f) == 0);
        CHECK(f == ENI_ARTIFACT_BLINK);
        CHECK(fabsf(x - 140.0f) <= 0.01f);
    }

    /* A disabled channel passes it through, but its mean stays usable. */
    eni_artifact_config_t cfg;
    eni_artifact_engine_t eng;
    config_fixed(&cfg, 1e6f, 30.0f, 0.0f);
    cfg.channels[0].enabled = false;
    CHECK(eni_artifact_init(&eng, &cfg) == 0);
    float x = NAN;
    CHECK(eni_artifact_process(&eng, &x, 1, NULL) == 0);
    CHECK(isnan(x));
    CHECK(eng.state[0].running_mean == 0.0f);
    PASS("non_finite_sample");
}

/* EMG needs the deviation to be large relative to the recent spread, not
 * only above emg_threshold: on a noisy signal the same step is not EMG. */
static void test_emg_needs_ratio_to_spread(void)
{
    eni_artifact_config_t cfg;
    eni_artifact_engine_t eng;
    eni_artifact_flag_t f = ENI_ARTIFACT_NONE;
    config_fixed(&cfg, 1e6f, 0.0f, 30.0f);
    CHECK(eni_artifact_init(&eng, &cfg) == 0);

    /* +-100 square wave around 0: spread ~100 */
    for (uint32_t i = 0; i < 512; i++) {
        float x = (i & 1) ? 100.0f : -100.0f;
        CHECK(eni_artifact_process(&eng, &x, 1, NULL) == 0);
    }
    float x = 150.0f;  /* well above emg_threshold, but < 4 spreads */
    CHECK(eni_artifact_process(&eng, &x, 1, &f) == 0);
    CHECK(f == ENI_ARTIFACT_NONE);
    CHECK(!eni_artifact_detect_emg(&eng, 0));
    PASS("emg_needs_ratio_to_spread");
}

static void test_reset_keeps_config(void)
{
    eni_artifact_config_t cfg;
    eni_artifact_engine_t eng;
    eni_artifact_flag_t f;
    config_one_channel(&cfg, 32);
    cfg.num_channels = 2;
    cfg.channels[1] = cfg.channels[0];
    cfg.channels[1].threshold = 75.0f;   /* channel 0 uses global 50 */
    CHECK(eni_artifact_init(&eng, &cfg) == 0);

    float x = 300.0f;
    CHECK(settle_then(&eng, 100.0f, 64, &x, &f) == 0);
    CHECK(f != ENI_ARTIFACT_NONE);
    CHECK(eng.state[0].artifact_count > 0);

    CHECK(eni_artifact_reset(&eng) == 0);
    for (uint32_t ch = 0; ch < 2; ch++) {
        const eni_artifact_chan_state_t *st = &eng.state[ch];
        CHECK(st->count == 0 && st->head == 0 && st->artifact_count == 0);
        CHECK(st->running_mean == 0.0f && st->running_var == 0.0f);
    }
    CHECK(eng.state[0].adaptive_thresh == 50.0f);
    CHECK(eng.state[1].adaptive_thresh == 75.0f);
    CHECK(!eni_artifact_detect_blink(&eng, 0));
    CHECK(eng.config.num_channels == 2 && eng.config.window_size == 32);

    /* Starts over as if new: the first sample is its own mean */
    x = -20.0f;
    CHECK(eni_artifact_process(&eng, &x, 1, &f) == 0);
    CHECK(eng.state[0].running_mean == -20.0f);
    PASS("reset_keeps_config");
}

int main(void)
{
    printf("=== artifact removal tests ===\n");
    test_constant_input_mean();
    test_random_input_mean_many_seeds();
    test_dc_offset_not_flagged();
    test_blink_still_flagged();
    test_init_rejects_invalid_config();
    test_uninitialised_engine_refused();
    test_detectors_in_isolation();
    test_interp_ratio();
    test_early_artifact_uses_mean();
    test_channel_count_and_disabled_channel();
    test_detect_functions();
    test_non_finite_sample();
    test_emg_needs_ratio_to_spread();
    test_reset_keeps_config();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
