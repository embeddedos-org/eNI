// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// Unit + integration tests for min/src/service.c
// Exercises: init (config wiring, policy loading, provider defaults, errors),
// start/stop/restart, tick (no event, poll error, filter, normalizer clamp,
// debounce, mapper miss, policy deny, tool failure, counters), shutdown.
//
// The provider below keeps its state in a file-static struct because
// eni_min_service_init zeroes the service (and with it provider.ctx) before
// the provider's init op runs.

#include <stdio.h>
#include <string.h>
#include "eni_min/service.h"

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

#define FAIL(msg) \
    do { \
        tests_failed++; \
        printf("[FAIL] %s\n", msg); \
    } while (0)

/* ---------- scripted test provider ---------- */

#define TP_MAX_EVENTS 16

static struct {
    int          init_calls;
    int          start_calls;
    int          stop_calls;
    int          shutdown_calls;
    int          poll_calls;
    eni_status_t init_rc;
    eni_status_t start_rc;
    eni_event_t  events[TP_MAX_EVENTS];
    eni_status_t poll_rc[TP_MAX_EVENTS];
    int          count;
    int          head;
} g_prov;

static eni_status_t tp_init(eni_provider_t *prov, const void *config)
{
    (void)prov; (void)config;
    g_prov.init_calls++;
    return g_prov.init_rc;
}

static eni_status_t tp_start(eni_provider_t *prov)
{
    (void)prov;
    g_prov.start_calls++;
    return g_prov.start_rc;
}

static eni_status_t tp_poll(eni_provider_t *prov, eni_event_t *ev)
{
    (void)prov;
    g_prov.poll_calls++;
    if (g_prov.head >= g_prov.count) return ENI_ERR_TIMEOUT;
    int i = g_prov.head++;
    if (g_prov.poll_rc[i] != ENI_OK) return g_prov.poll_rc[i];
    *ev = g_prov.events[i];
    return ENI_OK;
}

static eni_status_t tp_stop(eni_provider_t *prov)
{
    (void)prov;
    g_prov.stop_calls++;
    return ENI_OK;
}

static void tp_shutdown(eni_provider_t *prov)
{
    (void)prov;
    g_prov.shutdown_calls++;
}

static const eni_provider_ops_t tp_ops = {
    .name     = "test_provider",
    .init     = tp_init,
    .poll     = tp_poll,
    .start    = tp_start,
    .stop     = tp_stop,
    .shutdown = tp_shutdown,
};

static void tp_reset(void)
{
    memset(&g_prov, 0, sizeof(g_prov));
}

static void tp_push_intent(const char *name, float confidence)
{
    if (g_prov.count >= TP_MAX_EVENTS) return;
    eni_event_t *ev = &g_prov.events[g_prov.count];
    eni_event_init(ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(ev, name, confidence);
    g_prov.poll_rc[g_prov.count] = ENI_OK;
    g_prov.count++;
}

static void tp_push_error(eni_status_t rc)
{
    if (g_prov.count >= TP_MAX_EVENTS) return;
    g_prov.poll_rc[g_prov.count] = rc;
    g_prov.count++;
}

/* ---------- tools ---------- */

static int          g_tool_calls;
static char         g_last_tool[ENI_TOOL_NAME_MAX];
static eni_status_t g_tool_rc;

static eni_status_t tool_exec(const eni_tool_call_t *call, eni_tool_result_t *result)
{
    (void)result;
    g_tool_calls++;
    snprintf(g_last_tool, sizeof(g_last_tool), "%s", call->tool);
    return g_tool_rc;
}

/* ---------- fixtures ---------- */

static void make_cfg(eni_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->mode                  = ENI_MODE_INTENT;
    cfg->provider_count        = 1;
    cfg->providers[0].name     = "testprov";
    cfg->providers[0].transport = ENI_TRANSPORT_TCP;
    cfg->filter.min_confidence = 0.5f;
    cfg->filter.debounce_ms    = 0;
}

static void reset_all(void)
{
    tp_reset();
    g_tool_calls = 0;
    g_last_tool[0] = '\0';
    g_tool_rc = ENI_OK;
}

/* init + map move_left -> cursor_left + register cursor_left */
static eni_status_t setup(eni_min_service_t *svc, const eni_config_t *cfg)
{
    eni_status_t st = eni_min_service_init(svc, cfg, &tp_ops);
    if (st != ENI_OK) return st;
    st = eni_min_mapper_add(&svc->mapper, "move_left", "cursor_left");
    if (st != ENI_OK) return st;
    eni_tool_entry_t entry;
    memset(&entry, 0, sizeof(entry));
    snprintf(entry.name, sizeof(entry.name), "cursor_left");
    entry.description = "test tool";
    entry.exec = tool_exec;
    return eni_min_tool_bridge_register(&svc->tool_bridge, &entry);
}

static eni_status_t setup_running(eni_min_service_t *svc, const eni_config_t *cfg)
{
    eni_status_t st = setup(svc, cfg);
    if (st != ENI_OK) return st;
    return eni_min_service_start(svc);
}

/* ---------- init ---------- */

static void test_init_null_args(void)
{
    TEST(init_null_args);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (eni_min_service_init(NULL, &cfg, &tp_ops) != ENI_ERR_INVALID) { FAIL("NULL svc"); return; }
    if (eni_min_service_init(&svc, NULL, &tp_ops) != ENI_ERR_INVALID) { FAIL("NULL cfg"); return; }
    if (eni_min_service_init(&svc, &cfg, NULL) != ENI_ERR_INVALID) { FAIL("NULL ops"); return; }
    if (g_prov.init_calls != 0) { FAIL("provider init called on invalid args"); return; }
    PASS();
}

static void test_init_wires_config(void)
{
    TEST(init_wires_config);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    cfg.filter.min_confidence = 0.65f;
    cfg.filter.debounce_ms    = 250;
    cfg.policy.allow[0] = "cursor_left";
    cfg.policy.allow_count = 1;
    cfg.policy.deny[0] = "shutdown_host";
    cfg.policy.deny[1] = "format_disk";
    cfg.policy.deny_count = 2;

    if (eni_min_service_init(&svc, &cfg, &tp_ops) != ENI_OK) { FAIL("init"); return; }
    if (svc.state != ENI_MIN_STATE_INIT) { FAIL("state != INIT"); return; }
    if (svc.events_processed || svc.events_filtered || svc.events_executed) {
        FAIL("counters not zero"); return;
    }
    if (g_prov.init_calls != 1) { FAIL("provider init not called once"); return; }
    if (strcmp(svc.input.provider.name, "testprov") != 0) { FAIL("provider name"); return; }
    if (svc.input.transport != ENI_TRANSPORT_TCP) { FAIL("transport"); return; }
    if (svc.input.connected) { FAIL("connected before start"); return; }
    if (svc.filter.min_confidence != 0.65f) { FAIL("min_confidence"); return; }
    if (svc.filter.debounce_ms != 250) { FAIL("debounce_ms"); return; }
    if (svc.normalizer.mode != ENI_MODE_INTENT) { FAIL("normalizer mode"); return; }
    if (svc.policy.count != 3) { FAIL("policy rule count"); return; }
    if (eni_policy_evaluate(&svc.policy, "cursor_left") != ENI_POLICY_ALLOW) { FAIL("allow rule"); return; }
    if (eni_policy_evaluate(&svc.policy, "shutdown_host") != ENI_POLICY_DENY) { FAIL("deny rule 0"); return; }
    if (eni_policy_evaluate(&svc.policy, "format_disk") != ENI_POLICY_DENY) { FAIL("deny rule 1"); return; }
    if (svc.tool_bridge.policy != &svc.policy) { FAIL("bridge not bound to service policy"); return; }
    if (svc.mapper.count != 0) { FAIL("mapper not empty"); return; }
    PASS();
}

static void test_init_default_provider_name(void)
{
    TEST(init_default_provider_name);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    cfg.provider_count = 0;
    if (eni_min_service_init(&svc, &cfg, &tp_ops) != ENI_OK) { FAIL("init count=0"); return; }
    if (strcmp(svc.input.provider.name, "default") != 0) { FAIL("name != default (count=0)"); return; }
    if (svc.input.transport != ENI_TRANSPORT_UNIX_SOCKET) { FAIL("transport default"); return; }

    make_cfg(&cfg);
    cfg.providers[0].name = NULL;
    if (eni_min_service_init(&svc, &cfg, &tp_ops) != ENI_OK) { FAIL("init NULL name"); return; }
    if (strcmp(svc.input.provider.name, "default") != 0) { FAIL("name != default (NULL)"); return; }
    if (svc.input.transport != ENI_TRANSPORT_TCP) { FAIL("configured transport lost"); return; }
    PASS();
}

static void test_init_provider_failure(void)
{
    TEST(init_provider_failure_propagates);
    reset_all();
    g_prov.init_rc = ENI_ERR_PROVIDER;
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (eni_min_service_init(&svc, &cfg, &tp_ops) != ENI_ERR_PROVIDER) { FAIL("error not propagated"); return; }
    PASS();
}

/* ---------- start / stop ---------- */

static void test_start_success(void)
{
    TEST(start_success);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    if (eni_min_service_start(&svc) != ENI_OK) { FAIL("start"); return; }
    if (svc.state != ENI_MIN_STATE_RUNNING) { FAIL("state != RUNNING"); return; }
    if (!svc.input.connected) { FAIL("input not connected"); return; }
    if (g_prov.start_calls != 1) { FAIL("provider start not called once"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_start_failure_sets_error(void)
{
    TEST(start_failure_sets_error_state);
    reset_all();
    g_prov.start_rc = ENI_ERR_CONNECT;
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    if (eni_min_service_start(&svc) != ENI_ERR_CONNECT) { FAIL("start error not propagated"); return; }
    if (svc.state != ENI_MIN_STATE_ERROR) { FAIL("state != ERROR"); return; }
    if (svc.input.connected) { FAIL("connected after failed start"); return; }
    tp_push_intent("move_left", 0.9f);
    if (eni_min_service_tick(&svc) != ENI_ERR_RUNTIME) { FAIL("tick in ERROR state"); return; }
    if (g_prov.poll_calls != 0) { FAIL("polled in ERROR state"); return; }
    eni_min_service_shutdown(&svc);
    if (g_prov.shutdown_calls != 1) { FAIL("provider shutdown"); return; }
    PASS();
}

static void test_null_guards(void)
{
    TEST(null_guards);
    if (eni_min_service_start(NULL) != ENI_ERR_INVALID) { FAIL("start NULL"); return; }
    if (eni_min_service_stop(NULL) != ENI_ERR_INVALID) { FAIL("stop NULL"); return; }
    if (eni_min_service_tick(NULL) != ENI_ERR_INVALID) { FAIL("tick NULL"); return; }
    eni_min_service_shutdown(NULL);
    eni_min_service_stats(NULL);
    PASS();
}

static void test_stop_and_restart(void)
{
    TEST(stop_and_restart);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    if (eni_min_service_stop(&svc) != ENI_OK) { FAIL("stop"); return; }
    if (svc.state != ENI_MIN_STATE_STOPPED) { FAIL("state != STOPPED"); return; }
    if (svc.input.connected) { FAIL("still connected"); return; }
    if (g_prov.stop_calls != 1) { FAIL("provider stop not called"); return; }

    tp_push_intent("move_left", 0.9f);
    if (eni_min_service_tick(&svc) != ENI_ERR_RUNTIME) { FAIL("tick after stop"); return; }
    if (g_prov.poll_calls != 0) { FAIL("polled after stop"); return; }

    if (eni_min_service_start(&svc) != ENI_OK) { FAIL("restart"); return; }
    if (svc.state != ENI_MIN_STATE_RUNNING) { FAIL("state after restart"); return; }
    if (g_prov.start_calls != 2) { FAIL("provider not restarted"); return; }
    if (eni_min_service_tick(&svc) != ENI_OK) { FAIL("tick after restart"); return; }
    if (svc.events_executed != 1 || g_tool_calls != 1) { FAIL("event after restart not executed"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

/* ---------- tick ---------- */

static void test_tick_before_start(void)
{
    TEST(tick_before_start_rejected);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    tp_push_intent("move_left", 0.9f);
    if (eni_min_service_tick(&svc) != ENI_ERR_RUNTIME) { FAIL("tick in INIT"); return; }
    if (g_prov.poll_calls != 0 || svc.events_processed != 0) { FAIL("polled in INIT"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_no_event(void)
{
    TEST(tick_no_event_returns_ok);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    if (eni_min_service_tick(&svc) != ENI_OK) { FAIL("timeout not mapped to OK"); return; }
    if (g_prov.poll_calls != 1) { FAIL("not polled"); return; }
    if (svc.events_processed != 0) { FAIL("processed counted with no event"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_poll_error(void)
{
    TEST(tick_poll_error_propagates);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    tp_push_error(ENI_ERR_IO);
    if (eni_min_service_tick(&svc) != ENI_ERR_IO) { FAIL("poll error not propagated"); return; }
    if (svc.events_processed != 0) { FAIL("processed counted on poll error"); return; }
    if (g_tool_calls != 0) { FAIL("tool called on poll error"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_executes_mapped_tool(void)
{
    TEST(tick_executes_mapped_tool);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    tp_push_intent("move_left", 0.9f);
    if (eni_min_service_tick(&svc) != ENI_OK) { FAIL("tick"); return; }
    if (svc.events_processed != 1) { FAIL("processed != 1"); return; }
    if (svc.events_filtered != 0) { FAIL("filtered != 0"); return; }
    if (svc.events_executed != 1) { FAIL("executed != 1"); return; }
    if (g_tool_calls != 1) { FAIL("tool not called once"); return; }
    if (strcmp(g_last_tool, "cursor_left") != 0) { FAIL("wrong tool"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_filters_low_confidence(void)
{
    TEST(tick_filters_low_confidence);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    tp_push_intent("move_left", 0.49f);
    tp_push_intent("move_left", 0.5f);  /* boundary: equal to threshold passes */
    if (eni_min_service_tick(&svc) != ENI_OK) { FAIL("tick 1"); return; }
    if (svc.events_filtered != 1 || svc.events_executed != 0 || g_tool_calls != 0) {
        FAIL("below-threshold intent not filtered"); return;
    }
    if (eni_min_service_tick(&svc) != ENI_OK) { FAIL("tick 2"); return; }
    if (svc.events_filtered != 1 || svc.events_executed != 1 || g_tool_calls != 1) {
        FAIL("at-threshold intent not executed"); return;
    }
    if (svc.events_processed != 2) { FAIL("processed != 2"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_normalizer_clamps_before_filter(void)
{
    TEST(tick_normalizer_clamps_before_filter);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    cfg.filter.min_confidence = 0.0f;
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    /* -0.5 is clamped to 0.0, which meets min_confidence 0.0 */
    tp_push_intent("move_left", -0.5f);
    if (eni_min_service_tick(&svc) != ENI_OK) { FAIL("tick"); return; }
    if (svc.events_filtered != 0 || svc.events_executed != 1) {
        FAIL("negative confidence not clamped before filter"); return;
    }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_debounce(void)
{
    TEST(tick_debounce_duplicate_intent);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    /* The normalizer stamps events with the current time, so use a window
     * far longer than this test can take. */
    cfg.filter.debounce_ms = 600000;
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    if (eni_min_mapper_add(&svc.mapper, "select", "cursor_left") != ENI_OK) { FAIL("map"); return; }
    tp_push_intent("move_left", 0.9f);
    tp_push_intent("move_left", 0.9f);
    tp_push_intent("select", 0.9f);
    for (int i = 0; i < 3; i++) {
        if (eni_min_service_tick(&svc) != ENI_OK) { FAIL("tick"); return; }
    }
    if (svc.events_processed != 3) { FAIL("processed != 3"); return; }
    if (svc.events_filtered != 1) { FAIL("duplicate not debounced"); return; }
    if (svc.events_executed != 2) { FAIL("distinct intent not executed"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_unmapped_intent(void)
{
    TEST(tick_unmapped_intent_not_found);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    tp_push_intent("jump", 0.9f);
    if (eni_min_service_tick(&svc) != ENI_ERR_NOT_FOUND) { FAIL("unmapped intent"); return; }
    if (svc.events_processed != 1) { FAIL("processed != 1"); return; }
    if (svc.events_executed != 0 || g_tool_calls != 0) { FAIL("executed unmapped intent"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_unregistered_tool(void)
{
    TEST(tick_unregistered_tool_not_found);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    if (eni_min_mapper_add(&svc.mapper, "select", "no_such_tool") != ENI_OK) { FAIL("map"); return; }
    tp_push_intent("select", 0.9f);
    if (eni_min_service_tick(&svc) != ENI_ERR_NOT_FOUND) { FAIL("missing tool"); return; }
    if (svc.events_executed != 0) { FAIL("executed missing tool"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_policy_denied(void)
{
    TEST(tick_policy_deny_from_config);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    cfg.policy.deny[0] = "cursor_left";
    cfg.policy.deny_count = 1;
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    tp_push_intent("move_left", 0.9f);
    if (eni_min_service_tick(&svc) != ENI_ERR_POLICY_DENIED) { FAIL("deny not enforced"); return; }
    if (g_tool_calls != 0) { FAIL("denied tool was executed"); return; }
    if (svc.events_executed != 0) { FAIL("denied call counted as executed"); return; }
    if (svc.events_processed != 1) { FAIL("processed != 1"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_tool_failure(void)
{
    TEST(tick_tool_failure_propagates);
    reset_all();
    g_tool_rc = ENI_ERR_IO;
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    tp_push_intent("move_left", 0.9f);
    if (eni_min_service_tick(&svc) != ENI_ERR_IO) { FAIL("tool error not propagated"); return; }
    if (g_tool_calls != 1) { FAIL("tool not called"); return; }
    if (svc.events_executed != 0) { FAIL("failed call counted as executed"); return; }
    eni_min_service_shutdown(&svc);
    PASS();
}

static void test_tick_counter_sequence(void)
{
    TEST(tick_counter_sequence);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    tp_push_intent("move_left", 0.9f);   /* executed */
    tp_push_intent("move_left", 0.1f);   /* filtered */
    tp_push_error(ENI_ERR_TIMEOUT);      /* no event */
    tp_push_intent("jump", 0.9f);        /* processed, not found */
    tp_push_intent("move_left", 1.5f);   /* clamped, executed */
    for (int i = 0; i < 5; i++) eni_min_service_tick(&svc);
    if (svc.events_processed != 4) { FAIL("processed != 4"); return; }
    if (svc.events_filtered != 1) { FAIL("filtered != 1"); return; }
    if (svc.events_executed != 2) { FAIL("executed != 2"); return; }
    if (g_tool_calls != 2) { FAIL("tool calls != 2"); return; }
    eni_min_service_stats(&svc);
    eni_min_service_shutdown(&svc);
    PASS();
}

/* ---------- shutdown ---------- */

static void test_shutdown_running_stops_provider(void)
{
    TEST(shutdown_running_stops_provider);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    eni_min_service_shutdown(&svc);
    if (svc.state != ENI_MIN_STATE_STOPPED) { FAIL("state != STOPPED"); return; }
    if (g_prov.stop_calls != 1) { FAIL("provider not stopped"); return; }
    if (g_prov.shutdown_calls != 1) { FAIL("provider not shut down"); return; }
    if (svc.input.connected) { FAIL("still connected"); return; }
    PASS();
}

static void test_shutdown_after_stop(void)
{
    TEST(shutdown_after_stop_no_double_stop);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup_running(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    eni_min_service_stop(&svc);
    eni_min_service_shutdown(&svc);
    if (g_prov.stop_calls != 1) { FAIL("provider stopped twice"); return; }
    if (g_prov.shutdown_calls != 1) { FAIL("provider not shut down"); return; }
    if (svc.state != ENI_MIN_STATE_STOPPED) { FAIL("state changed"); return; }
    PASS();
}

static void test_stats_all_states(void)
{
    TEST(stats_all_states_smoke);
    reset_all();
    eni_min_service_t svc;
    eni_config_t cfg;
    make_cfg(&cfg);
    if (setup(&svc, &cfg) != ENI_OK) { FAIL("setup"); return; }
    const eni_min_state_t states[] = {
        ENI_MIN_STATE_INIT, ENI_MIN_STATE_RUNNING,
        ENI_MIN_STATE_STOPPED, ENI_MIN_STATE_ERROR, (eni_min_state_t)99,
    };
    for (size_t i = 0; i < sizeof(states) / sizeof(states[0]); i++) {
        svc.state = states[i];
        eni_min_service_stats(&svc);
    }
    svc.state = ENI_MIN_STATE_INIT;
    eni_min_service_shutdown(&svc);
    PASS();
}

/* ---------- main ---------- */

int main(void)
{
    printf("=== min/service.c Tests ===\n\n");

    test_init_null_args();
    test_init_wires_config();
    test_init_default_provider_name();
    test_init_provider_failure();

    test_start_success();
    test_start_failure_sets_error();
    test_null_guards();
    test_stop_and_restart();

    test_tick_before_start();
    test_tick_no_event();
    test_tick_poll_error();
    test_tick_executes_mapped_tool();
    test_tick_filters_low_confidence();
    test_tick_normalizer_clamps_before_filter();
    test_tick_debounce();
    test_tick_unmapped_intent();
    test_tick_unregistered_tool();
    test_tick_policy_denied();
    test_tick_tool_failure();
    test_tick_counter_sequence();

    test_shutdown_running_stops_provider();
    test_shutdown_after_stop();
    test_stats_all_states();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);

    return tests_failed > 0 ? 1 : 0;
}
