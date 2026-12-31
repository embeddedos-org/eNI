// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Tests for common/feedback/src/feedback_loop.c, through eni/feedback_loop.h.
// Covers: init defaults and the 2 mA ceiling clamp, the safety interlock
//         (amplitude limits, enabled modalities), send (refusals, minimum
//         interval boundary, history ring), response latency and its average,
//         reset, and the NULL / uninitialised guards.
//
// Left out because open fix PRs change them: a NaN amplitude or ceiling
// (#460), and the minimum interval for a stimulus at time 0 or a clock that
// goes back (#446). Every send here uses a time after 0 that only moves
// forward.

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "eni/feedback_loop.h"

static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) \
    do { \
        tests_run++; \
        printf("  TEST %-44s ", #name); \
    } while (0)

#define PASS() \
    do { \
        tests_passed++; \
        printf("[PASS]\n"); \
    } while (0)

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            tests_failed++; \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return; \
        } \
    } while (0)

/* All modalities enabled, interlock on, 1.5 mA ceiling, 100 ms interval. */
static eni_fl_config_t make_config(void)
{
    eni_fl_config_t c;
    memset(&c, 0, sizeof(c));
    for (int i = 0; i < ENI_FL_MAX_MODALITIES; i++) c.enabled_modalities[i] = 1;
    c.max_electrical_ma = 1.5f;
    c.min_interval_ms = 100;
    c.safety_interlock = 1;
    return c;
}

static eni_fl_command_t visual(void)
{
    eni_fl_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.modality = ENI_FL_VISUAL;
    cmd.params.visual.duration_ms = 50;
    cmd.params.visual.intensity = 128;
    return cmd;
}

static eni_fl_command_t electrical(float ma)
{
    eni_fl_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.modality = ENI_FL_ELECTRICAL;
    cmd.params.electrical.amplitude_ma = ma;
    cmd.params.electrical.frequency_hz = 50;
    cmd.params.electrical.duration_ms = 200;
    return cmd;
}

/* ---------- init ---------- */

static void test_init_guards_and_state(void)
{
    TEST(init_guards_and_state);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();
    CHECK(eni_fl_init(NULL, &cfg) == -1);
    CHECK(eni_fl_init(&c, NULL) == -1);

    memset(&c, 0x5A, sizeof(c));                /* dirty memory */
    CHECK(eni_fl_init(&c, &cfg) == 0);
    CHECK(c.initialized == 1);
    CHECK(c.history_count == 0 && c.history_head == 0);
    CHECK(c.last_stim_time_us == 0);
    CHECK(c.avg_latency_us == 0.0f);
    CHECK(c.config.max_electrical_ma == 1.5f);
    CHECK(c.config.min_interval_ms == 100);
    CHECK(c.config.safety_interlock == 1);
    for (int i = 0; i < ENI_FL_MAX_MODALITIES; i++) CHECK(c.config.enabled_modalities[i] == 1);
    PASS();
}

/* A ceiling of 0, below 0 or above 2 mA becomes 2 mA; one in (0, 2] is kept.
 * A minimum interval of 0 becomes 100 ms. */
static void test_init_defaults_and_clamp(void)
{
    TEST(init_defaults_and_clamp);
    const float in[6]   = {0.0f, -1.0f, 2.5f, 100.0f, 2.0f, 0.25f};
    const float want[6] = {2.0f,  2.0f, 2.0f,   2.0f, 2.0f, 0.25f};
    for (int i = 0; i < 6; i++) {
        eni_fl_controller_t c;
        eni_fl_config_t cfg = make_config();
        cfg.max_electrical_ma = in[i];
        CHECK(eni_fl_init(&c, &cfg) == 0);
        CHECK(c.config.max_electrical_ma == want[i]);
    }
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();
    cfg.min_interval_ms = 0;
    CHECK(eni_fl_init(&c, &cfg) == 0);
    CHECK(c.config.min_interval_ms == 100);
    cfg.min_interval_ms = 1;
    CHECK(eni_fl_init(&c, &cfg) == 0);
    CHECK(c.config.min_interval_ms == 1);
    PASS();
}

/* ---------- safety interlock ---------- */

static void test_is_safe_guards(void)
{
    TEST(is_safe_guards);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();
    eni_fl_command_t cmd = visual();
    memset(&c, 0, sizeof(c));                   /* never initialised */
    CHECK(eni_fl_is_safe(NULL, &cmd) == 0);
    CHECK(eni_fl_is_safe(&c, &cmd) == 0);
    CHECK(eni_fl_init(&c, &cfg) == 0);
    CHECK(eni_fl_is_safe(&c, NULL) == 0);
    CHECK(eni_fl_is_safe(&c, &cmd) == 1);
    PASS();
}

/* With the interlock on, an electrical amplitude must lie in
 * [0, max_electrical_ma]; both ends are allowed. */
static void test_is_safe_amplitude_limits(void)
{
    TEST(is_safe_amplitude_limits);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();        /* 1.5 mA */
    CHECK(eni_fl_init(&c, &cfg) == 0);
    eni_fl_command_t at_max = electrical(1.5f);
    eni_fl_command_t over   = electrical(1.51f);
    eni_fl_command_t zero   = electrical(0.0f);
    eni_fl_command_t neg    = electrical(-0.01f);
    eni_fl_command_t mid    = electrical(0.75f);
    CHECK(eni_fl_is_safe(&c, &at_max) == 1);
    CHECK(eni_fl_is_safe(&c, &over) == 0);
    CHECK(eni_fl_is_safe(&c, &zero) == 1);
    CHECK(eni_fl_is_safe(&c, &neg) == 0);
    CHECK(eni_fl_is_safe(&c, &mid) == 1);

    /* A configured 5 mA is clamped to 2 mA, and the limit follows */
    cfg.max_electrical_ma = 5.0f;
    CHECK(eni_fl_init(&c, &cfg) == 0);
    eni_fl_command_t two = electrical(2.0f), above_two = electrical(2.5f);
    CHECK(eni_fl_is_safe(&c, &two) == 1);
    CHECK(eni_fl_is_safe(&c, &above_two) == 0);

    /* The amplitude limit applies to electrical commands only: the union
     * bytes of a visual command are not read as an amplitude. */
    eni_fl_command_t v = visual();
    v.params.visual.pattern[0] = 0xFF; v.params.visual.pattern[1] = 0xFF;
    v.params.visual.pattern[2] = 0x7F; v.params.visual.pattern[3] = 0x7F;
    CHECK(eni_fl_is_safe(&c, &v) == 1);
    PASS();
}

/* With the interlock on, a disabled modality is refused; with it off the
 * enabled list is not consulted. */
static void test_is_safe_enabled_modalities(void)
{
    TEST(is_safe_enabled_modalities);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();
    cfg.enabled_modalities[ENI_FL_HAPTIC] = 0;
    cfg.enabled_modalities[ENI_FL_ELECTRICAL] = 0;
    CHECK(eni_fl_init(&c, &cfg) == 0);
    eni_fl_command_t hap;
    memset(&hap, 0, sizeof(hap));
    hap.modality = ENI_FL_HAPTIC;
    eni_fl_command_t aud;
    memset(&aud, 0, sizeof(aud));
    aud.modality = ENI_FL_AUDITORY;
    eni_fl_command_t el = electrical(0.5f);     /* in range, but disabled */
    eni_fl_command_t vis = visual();
    CHECK(eni_fl_is_safe(&c, &hap) == 0);
    CHECK(eni_fl_is_safe(&c, &el) == 0);
    CHECK(eni_fl_is_safe(&c, &aud) == 1);
    CHECK(eni_fl_is_safe(&c, &vis) == 1);

    cfg.safety_interlock = 0;
    CHECK(eni_fl_init(&c, &cfg) == 0);
    CHECK(eni_fl_is_safe(&c, &hap) == 1);
    CHECK(eni_fl_send(&c, &hap, 1000) == 0);
    PASS();
}

/* ---------- send ---------- */

static void test_send_guards_and_unsafe(void)
{
    TEST(send_guards_and_unsafe);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();
    eni_fl_command_t cmd = visual();
    memset(&c, 0, sizeof(c));
    CHECK(eni_fl_send(NULL, &cmd, 1000) == -1);
    CHECK(eni_fl_send(&c, &cmd, 1000) == -1);   /* never initialised */
    CHECK(eni_fl_init(&c, &cfg) == 0);
    CHECK(eni_fl_send(&c, NULL, 1000) == -1);

    eni_fl_command_t over = electrical(1.6f);
    CHECK(eni_fl_send(&c, &over, 1000) == -2);
    /* A refused command leaves no trace: no history, no rate-limit start */
    CHECK(c.history_count == 0 && c.history_head == 0);
    CHECK(c.last_stim_time_us == 0);
    CHECK(eni_fl_send(&c, &cmd, 1001) == 0);
    CHECK(c.history_count == 1);
    PASS();
}

/* A second stimulus is refused until min_interval_ms has passed since the
 * last delivered one; exactly min_interval_ms is allowed. */
static void test_send_minimum_interval(void)
{
    TEST(send_minimum_interval);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();        /* 100 ms */
    eni_fl_command_t cmd = visual();
    CHECK(eni_fl_init(&c, &cfg) == 0);
    const uint64_t t0 = 5000000;                /* 5 s */
    CHECK(eni_fl_send(&c, &cmd, t0) == 0);
    CHECK(c.last_stim_time_us == t0);
    CHECK(eni_fl_send(&c, &cmd, t0) == -3);
    CHECK(eni_fl_send(&c, &cmd, t0 + 99999) == -3);
    CHECK(c.last_stim_time_us == t0);           /* refusals do not move it */
    CHECK(c.history_count == 1);
    CHECK(eni_fl_send(&c, &cmd, t0 + 100000) == 0);
    CHECK(c.last_stim_time_us == t0 + 100000);
    CHECK(c.history_count == 2);
    CHECK(eni_fl_send(&c, &cmd, t0 + 199999) == -3);

    /* An unsafe command is refused for safety (-2) before the interval */
    eni_fl_command_t over = electrical(3.0f);
    CHECK(eni_fl_send(&c, &over, t0 + 100001) == -2);
    PASS();
}

/* The history holds the last ENI_FL_HISTORY_SIZE stimuli: history_count
 * stops there and history_head wraps. */
static void test_send_history_ring(void)
{
    TEST(send_history_ring);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();
    cfg.min_interval_ms = 1;
    eni_fl_command_t cmd = visual();
    CHECK(eni_fl_init(&c, &cfg) == 0);
    const int total = ENI_FL_HISTORY_SIZE + 6;
    for (int i = 0; i < total; i++) {
        uint64_t t = 1000 + (uint64_t)i * 1000;
        CHECK(eni_fl_send(&c, &cmd, t) == 0);
        int idx = i % ENI_FL_HISTORY_SIZE;
        CHECK(c.history[idx].stimulus_time_us == t);
        CHECK(c.history[idx].response_time_us == 0);
        CHECK(c.history[idx].latency_us == 0);
    }
    CHECK(c.history_count == ENI_FL_HISTORY_SIZE);
    CHECK(c.history_head == total % ENI_FL_HISTORY_SIZE);
    PASS();
}

/* ---------- latency ---------- */

static void test_record_response_guards(void)
{
    TEST(record_response_guards);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();
    memset(&c, 0, sizeof(c));
    CHECK(eni_fl_record_response(NULL, 1000) == -1);
    CHECK(eni_fl_record_response(&c, 1000) == -1);      /* never initialised */
    CHECK(eni_fl_init(&c, &cfg) == 0);
    CHECK(eni_fl_record_response(&c, 1000) == -1);      /* no stimulus yet */
    CHECK(eni_fl_get_avg_latency(NULL) == 0.0f);
    CHECK(eni_fl_get_avg_latency(&c) == 0.0f);
    PASS();
}

/* A response is matched to the latest stimulus; the average covers every
 * stimulus that has a latency. */
static void test_latency_average(void)
{
    TEST(latency_average);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();
    eni_fl_command_t cmd = visual();
    CHECK(eni_fl_init(&c, &cfg) == 0);

    CHECK(eni_fl_send(&c, &cmd, 1000000) == 0);
    CHECK(eni_fl_record_response(&c, 1000300) == 0);
    CHECK(c.history[0].response_time_us == 1000300);
    CHECK(c.history[0].latency_us == 300);
    CHECK(eni_fl_get_avg_latency(&c) == 300.0f);

    CHECK(eni_fl_send(&c, &cmd, 2000000) == 0);
    CHECK(eni_fl_record_response(&c, 2000500) == 0);
    CHECK(c.history[1].latency_us == 500);
    CHECK(c.history[0].latency_us == 300);      /* earlier entry untouched */
    CHECK(eni_fl_get_avg_latency(&c) == 400.0f);

    /* A stimulus without a response does not pull the average down */
    CHECK(eni_fl_send(&c, &cmd, 3000000) == 0);
    CHECK(eni_fl_get_avg_latency(&c) == 400.0f);
    CHECK(eni_fl_record_response(&c, 3000100) == 0);
    CHECK(eni_fl_get_avg_latency(&c) == 300.0f);
    PASS();
}

/* A response time before its stimulus gives no latency: the entry keeps
 * latency 0 and the average is unchanged. */
static void test_response_before_stimulus(void)
{
    TEST(response_before_stimulus);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();
    eni_fl_command_t cmd = visual();
    CHECK(eni_fl_init(&c, &cfg) == 0);
    CHECK(eni_fl_send(&c, &cmd, 1000000) == 0);
    CHECK(eni_fl_record_response(&c, 1000200) == 0);
    CHECK(eni_fl_send(&c, &cmd, 2000000) == 0);
    CHECK(eni_fl_record_response(&c, 1999000) == 0);
    CHECK(c.history[1].response_time_us == 1999000);
    CHECK(c.history[1].latency_us == 0);
    CHECK(eni_fl_get_avg_latency(&c) == 200.0f);
    PASS();
}

/* ---------- reset ---------- */

static void test_reset(void)
{
    TEST(reset);
    eni_fl_controller_t c;
    eni_fl_config_t cfg = make_config();
    cfg.max_electrical_ma = 0.5f;
    cfg.min_interval_ms = 250;
    eni_fl_command_t cmd = visual();
    CHECK(eni_fl_init(&c, &cfg) == 0);
    CHECK(eni_fl_send(&c, &cmd, 7000000) == 0);
    CHECK(eni_fl_record_response(&c, 7000400) == 0);
    CHECK(eni_fl_send(&c, &cmd, 7000001) == -3);

    eni_fl_reset(&c);
    eni_fl_reset(NULL);                         /* no-op */
    CHECK(c.initialized == 1);
    CHECK(c.history_count == 0 && c.history_head == 0);
    CHECK(c.last_stim_time_us == 0);
    CHECK(c.avg_latency_us == 0.0f);
    CHECK(c.history[0].stimulus_time_us == 0 && c.history[0].latency_us == 0);
    CHECK(c.config.max_electrical_ma == 0.5f);
    CHECK(c.config.min_interval_ms == 250);
    CHECK(c.config.safety_interlock == 1);
    /* The interval no longer runs from the stimulus before the reset */
    CHECK(eni_fl_send(&c, &cmd, 7000002) == 0);
    /* The kept ceiling still applies */
    eni_fl_command_t over = electrical(0.6f);
    CHECK(eni_fl_send(&c, &over, 8000000) == -2);
    PASS();
}

int main(void)
{
    printf("=== Feedback loop tests ===\n");

    test_init_guards_and_state();
    test_init_defaults_and_clamp();

    test_is_safe_guards();
    test_is_safe_amplitude_limits();
    test_is_safe_enabled_modalities();

    test_send_guards_and_unsafe();
    test_send_minimum_interval();
    test_send_history_ring();

    test_record_response_guards();
    test_latency_average();
    test_response_before_stimulus();

    test_reset();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
