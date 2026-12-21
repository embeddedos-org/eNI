// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: framework/src/service.c — service lifecycle and tick pipeline

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* dup, dup2, fileno */
#endif
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define svc_dup    _dup
#define svc_dup2   _dup2
#define svc_close  _close
#define svc_fileno _fileno
#else
#include <unistd.h>
#define svc_dup    dup
#define svc_dup2   dup2
#define svc_close  close
#define svc_fileno fileno
#endif
#include "eni/common.h"
#include "eni_fw/service.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); fflush(stdout); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* The service embeds a 256-event bus and a 512-entry audit ring: keep it static. */
static eni_fw_service_t g_svc;
static eni_config_t     g_cfg;

/* ── Scripted provider: emits the queued events once each, then times out ── */
#define SCRIPT_MAX 8
static eni_event_t g_script[SCRIPT_MAX];
static int g_script_len, g_script_pos;
static int g_prov_start_calls, g_prov_stop_calls, g_prov_shutdown_calls;
static eni_status_t g_prov_start_rc;

static eni_status_t prov_start(eni_provider_t *p) { (void)p; g_prov_start_calls++; return g_prov_start_rc; }
static eni_status_t prov_stop(eni_provider_t *p) { (void)p; g_prov_stop_calls++; return ENI_OK; }
static void prov_shutdown(eni_provider_t *p) { (void)p; g_prov_shutdown_calls++; }
static eni_status_t prov_poll(eni_provider_t *p, eni_event_t *ev)
{
    (void)p;
    if (g_script_pos >= g_script_len) return ENI_ERR_TIMEOUT;
    *ev = g_script[g_script_pos++];
    return ENI_OK;
}

static const eni_provider_ops_t mock_prov_ops = {
    .name = "mock", .init = NULL, .poll = prov_poll,
    .start = prov_start, .stop = prov_stop, .shutdown = prov_shutdown,
};

static eni_status_t failing_start(eni_provider_t *p) { (void)p; return ENI_ERR_IO; }
static const eni_provider_ops_t failing_prov_ops = {
    .name = "failing", .init = NULL, .poll = prov_poll,
    .start = failing_start, .stop = NULL, .shutdown = NULL,
};

static void script_intent(const char *intent)
{
    eni_event_t *ev = &g_script[g_script_len++];
    eni_event_init(ev, ENI_EVENT_INTENT, "mockprov");
    eni_event_set_intent(ev, intent, 0.9f);
}

static void script_type(eni_event_type_t type)
{
    eni_event_init(&g_script[g_script_len++], type, "mockprov");
}

/* ── Recording connector ── */
static int g_conn_sends, g_conn_shutdowns;
static eni_event_type_t g_conn_last_type;
static eni_status_t conn_send(eni_fw_connector_t *c, const eni_event_t *ev)
{
    (void)c; g_conn_sends++; g_conn_last_type = ev->type; return ENI_OK;
}
static void conn_shutdown(eni_fw_connector_t *c) { (void)c; g_conn_shutdowns++; }
static const eni_fw_connector_ops_t mock_conn_ops = {
    .name = "rec", .init = NULL, .send = conn_send, .recv = NULL, .shutdown = conn_shutdown,
};

/* ── Tool ── */
static int g_tool_calls;
static char g_tool_last[ENI_TOOL_NAME_MAX];
static eni_status_t tool_exec(const eni_tool_call_t *call, eni_tool_result_t *result)
{
    g_tool_calls++;
    snprintf(g_tool_last, sizeof(g_tool_last), "%s", call->tool);
    result->len = 0;
    return ENI_OK;
}

static const char *g_allow[] = { "move_cursor" };
static const char *g_deny[]  = { "launch_missile" };

/* Fresh config + globals + an initialised service with the mock provider and
 * connector attached and "move_cursor" registered as a tool. */
static eni_status_t setup(bool add_provider)
{
    memset(&g_cfg, 0, sizeof(g_cfg));
    g_cfg.policy.allow[0] = g_allow[0];
    g_cfg.policy.allow_count = 1;
    g_cfg.policy.deny[0] = g_deny[0];
    g_cfg.policy.deny_count = 1;
    g_cfg.routing.max_latency_ms = 10;
    g_cfg.observability.metrics = true;
    g_cfg.observability.audit = true;

    g_script_len = g_script_pos = 0;
    g_prov_start_calls = g_prov_stop_calls = g_prov_shutdown_calls = 0;
    g_prov_start_rc = ENI_OK;
    g_conn_sends = g_conn_shutdowns = 0;
    g_conn_last_type = ENI_EVENT_RAW;
    g_tool_calls = 0;
    g_tool_last[0] = '\0';

    eni_status_t st = eni_fw_service_init(&g_svc, &g_cfg);
    if (st != ENI_OK) return st;
    if (add_provider) {
        st = eni_fw_service_add_provider(&g_svc, &mock_prov_ops, "mock");
        if (st != ENI_OK) return st;
    }
    st = eni_fw_connector_manager_add(&g_svc.connectors, &mock_conn_ops, "rec", NULL);
    if (st != ENI_OK) return st;
    eni_tool_entry_t tool;
    memset(&tool, 0, sizeof(tool));
    snprintf(tool.name, sizeof(tool.name), "move_cursor");
    tool.description = "test tool";
    tool.exec = tool_exec;
    return eni_fw_orchestrator_register_tool(&g_svc.orchestrator, &tool);
}

/* ── stdout capture for eni_fw_service_stats ── */
static FILE *cap_file;
static int   cap_saved_fd = -1;
static char  cap_buf[8192];

static int capture_begin(void)
{
    fflush(stdout);
    cap_file = tmpfile();
    if (!cap_file) return -1;
    cap_saved_fd = svc_dup(svc_fileno(stdout));
    if (cap_saved_fd < 0) { fclose(cap_file); return -1; }
    if (svc_dup2(svc_fileno(cap_file), svc_fileno(stdout)) < 0) {
        svc_close(cap_saved_fd); fclose(cap_file); return -1;
    }
    return 0;
}

static const char *capture_end(void)
{
    fflush(stdout);
    svc_dup2(cap_saved_fd, svc_fileno(stdout));
    svc_close(cap_saved_fd);
    rewind(cap_file);
    size_t n = fread(cap_buf, 1, sizeof(cap_buf) - 1, cap_file);
    cap_buf[n] = '\0';
    fclose(cap_file);
    return cap_buf;
}

static const eni_fw_audit_entry_t *last_audit(void)
{
    const eni_fw_observability_t *o = &g_svc.observability;
    if (o->audit_count == 0) return NULL;
    return &o->audit_log[(o->audit_head + o->audit_count - 1) % ENI_FW_AUDIT_LOG_MAX];
}

/* ── Functionality ── */

static void test_init_wires_config(void)
{
    TEST(init_wires_config);
    if (setup(false) != ENI_OK) { FAIL("setup failed"); return; }
    if (g_svc.state != ENI_FW_STATE_INIT) { FAIL("state should be INIT"); goto out; }
    if (eni_policy_evaluate(&g_svc.policy, "move_cursor") != ENI_POLICY_ALLOW) { FAIL("allow rule not loaded"); goto out; }
    if (eni_policy_evaluate(&g_svc.policy, "launch_missile") != ENI_POLICY_DENY) { FAIL("deny rule not loaded"); goto out; }
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_CONTROL, "t");
    if (eni_fw_router_classify(&g_svc.router, &ev) != ENI_ROUTE_CRITICAL) { FAIL("CONTROL should be CRITICAL"); goto out; }
    if (g_svc.router.rules[0].max_latency_ms != 10) { FAIL("CONTROL latency not from config"); goto out; }
    ev.type = ENI_EVENT_INTENT;
    if (eni_fw_router_classify(&g_svc.router, &ev) != ENI_ROUTE_NORMAL) { FAIL("INTENT should be NORMAL"); goto out; }
    ev.type = ENI_EVENT_FEATURES;
    if (eni_fw_router_classify(&g_svc.router, &ev) != ENI_ROUTE_LOW) { FAIL("FEATURES should be LOW"); goto out; }
    if (!g_svc.observability.metrics_enabled || !g_svc.observability.audit_enabled ||
        g_svc.observability.trace_enabled) {
        FAIL("observability flags not from config"); goto out;
    }
    if (!g_svc.stream_bus.initialized) { FAIL("stream bus not initialised"); goto out; }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

static void test_allowed_intent_dispatched(void)
{
    TEST(allowed_intent_dispatched);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    script_intent("move_cursor");
    if (eni_fw_service_start(&g_svc) != ENI_OK) { FAIL("start failed"); goto out; }
    if (g_svc.state != ENI_FW_STATE_RUNNING || g_prov_start_calls != 1) { FAIL("not running"); goto out; }
    if (eni_fw_service_tick(&g_svc) != ENI_OK) { FAIL("tick failed"); goto out; }
    if (g_tool_calls != 1 || strcmp(g_tool_last, "move_cursor") != 0) { FAIL("tool not executed with intent name"); goto out; }
    const eni_fw_metrics_t *m = &g_svc.observability.metrics;
    if (m->events_ingested != 1 || m->events_executed != 1 || m->events_denied != 0 || m->events_dropped != 0) {
        FAIL("metrics wrong"); goto out;
    }
    if (g_svc.orchestrator.exec_count != 1) { FAIL("orchestrator exec_count != 1"); goto out; }
    const eni_fw_audit_entry_t *a = last_audit();
    if (!a || strcmp(a->action, "move_cursor") != 0 || strcmp(a->source, "mockprov") != 0 || a->result != ENI_OK) {
        FAIL("audit entry wrong"); goto out;
    }
    if (g_conn_sends != 1 || g_conn_last_type != ENI_EVENT_INTENT) { FAIL("connector not broadcast to"); goto out; }
    if (!eni_fw_stream_bus_empty(&g_svc.stream_bus)) { FAIL("bus should be drained"); goto out; }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

static void test_denied_intent_not_executed(void)
{
    TEST(denied_intent_not_executed);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    script_intent("launch_missile");
    eni_fw_service_start(&g_svc);
    eni_fw_service_tick(&g_svc);
    if (g_tool_calls != 0) { FAIL("denied intent reached a tool"); goto out; }
    const eni_fw_metrics_t *m = &g_svc.observability.metrics;
    if (m->events_denied != 1 || m->events_executed != 0) { FAIL("denied/executed counts wrong"); goto out; }
    const eni_fw_audit_entry_t *a = last_audit();
    if (!a || strcmp(a->action, "launch_missile") != 0 || a->result != ENI_ERR_POLICY_DENIED) {
        FAIL("audit should record POLICY_DENIED"); goto out;
    }
    if (g_conn_sends != 1) { FAIL("denied event should still be broadcast"); goto out; }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

static void test_unknown_tool_audited_with_error(void)
{
    TEST(unknown_tool_audited_with_error);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    script_intent("no_such_tool");
    eni_fw_service_start(&g_svc);
    eni_fw_service_tick(&g_svc);
    const eni_fw_metrics_t *m = &g_svc.observability.metrics;
    if (m->events_executed != 0 || m->events_denied != 0 || m->events_ingested != 1) { FAIL("metrics wrong"); goto out; }
    const eni_fw_audit_entry_t *a = last_audit();
    if (!a || a->result != ENI_ERR_NOT_FOUND) { FAIL("audit should record NOT_FOUND"); goto out; }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

static void test_non_intent_broadcast_only(void)
{
    TEST(non_intent_broadcast_only);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    script_type(ENI_EVENT_FEATURES);
    script_type(ENI_EVENT_CONTROL);
    /* Default-deny: if a non-intent event were dispatched it would show up as denied */
    eni_policy_set_default_deny(&g_svc.policy, true);
    eni_fw_service_start(&g_svc);
    eni_fw_service_tick(&g_svc);
    if (g_conn_last_type != ENI_EVENT_FEATURES) { FAIL("features not broadcast"); goto out; }
    eni_fw_service_tick(&g_svc);
    if (g_conn_last_type != ENI_EVENT_CONTROL) { FAIL("control not broadcast"); goto out; }
    if (g_conn_sends != 2) { FAIL("expected 2 broadcasts"); goto out; }
    if (g_tool_calls != 0 || g_svc.orchestrator.exec_count != 0 || g_svc.orchestrator.denied_count != 0) {
        FAIL("non-intent events must not be dispatched"); goto out;
    }
    if (g_svc.observability.metrics.events_denied != 0) { FAIL("non-intent events must not reach policy"); goto out; }
    if (g_svc.observability.audit_count != 0) { FAIL("non-intent events must not be audited"); goto out; }
    if (g_svc.observability.metrics.events_ingested != 2) { FAIL("ingested != 2"); goto out; }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

static void test_stats_reports_state(void)
{
    TEST(stats_reports_state);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    const char *out;
    if (capture_begin() != 0) { FAIL("stdout capture failed"); goto out; }
    eni_fw_service_stats(&g_svc);
    out = capture_end();
    if (!strstr(out, "state=init")) { FAIL("init state not printed"); goto out; }

    script_intent("move_cursor");
    eni_fw_service_start(&g_svc);
    eni_fw_service_tick(&g_svc);
    if (capture_begin() != 0) { FAIL("stdout capture failed"); goto out; }
    eni_fw_service_stats(&g_svc);
    out = capture_end();
    if (!strstr(out, "state=running") || !strstr(out, "[stream_bus] pending=0 enqueued=1 dropped=0") ||
        !strstr(out, "[orchestrator] executed=1 denied=0 tools=1") || !strstr(out, "ingested=1")) {
        FAIL("running stats wrong"); printf("    got: %s", out); goto out;
    }
    eni_fw_service_stop(&g_svc);
    if (capture_begin() != 0) { FAIL("stdout capture failed"); goto out; }
    eni_fw_service_stats(&g_svc);
    out = capture_end();
    if (!strstr(out, "state=stopped")) { FAIL("stopped state not printed"); goto out; }

    g_svc.state = ENI_FW_STATE_ERROR;
    if (capture_begin() != 0) { FAIL("stdout capture failed"); goto out; }
    eni_fw_service_stats(&g_svc);
    eni_fw_service_stats(NULL);
    out = capture_end();
    const char *first = strstr(out, "state=");
    if (!first || strncmp(first, "state=error", 11) != 0 || strstr(first + 1, "state=")) {
        FAIL("error state not printed exactly once (stats(NULL) must print nothing)"); goto out;
    }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

/* ── Edge cases ── */

static void test_idle_tick(void)
{
    TEST(idle_tick);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    eni_fw_service_start(&g_svc);
    if (eni_fw_service_tick(&g_svc) != ENI_OK) { FAIL("idle tick should be OK"); goto out; }
    if (g_svc.observability.metrics.events_ingested != 0 || g_conn_sends != 0) { FAIL("idle tick did work"); goto out; }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

static void test_full_bus_counts_drop(void)
{
    TEST(full_bus_counts_drop);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    eni_fw_service_start(&g_svc);
    /* Back-log the bus to capacity, then let the provider deliver one more */
    eni_event_t filler;
    eni_event_init(&filler, ENI_EVENT_RAW, "filler");
    for (int i = 0; i < ENI_FW_STREAM_BUS_CAPACITY; i++) {
        if (eni_fw_stream_bus_push(&g_svc.stream_bus, &filler) != ENI_OK) { FAIL("fill failed"); goto out; }
    }
    script_intent("move_cursor");
    eni_fw_service_tick(&g_svc);
    const eni_fw_metrics_t *m = &g_svc.observability.metrics;
    if (m->events_ingested != 1 || m->events_dropped != 1) { FAIL("overflow should count ingest + drop"); goto out; }
    if (g_svc.stream_bus.total_dropped != 1) { FAIL("bus should count the drop"); goto out; }
    /* The tick still processed the oldest backlog event */
    if (g_conn_sends != 1 || g_conn_last_type != ENI_EVENT_RAW) { FAIL("backlog head not processed"); goto out; }
    if (eni_fw_stream_bus_pending(&g_svc.stream_bus) != ENI_FW_STREAM_BUS_CAPACITY - 1) { FAIL("pending wrong"); goto out; }
    if (g_tool_calls != 0) { FAIL("dropped intent must not execute"); goto out; }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

static void test_partial_provider_start(void)
{
    TEST(partial_provider_start);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    if (eni_fw_service_add_provider(&g_svc, &failing_prov_ops, "bad") != ENI_OK) { FAIL("add failed"); goto out; }
    if (eni_fw_service_start(&g_svc) != ENI_OK) { FAIL("one working provider should be enough"); goto out; }
    if (g_svc.state != ENI_FW_STATE_RUNNING || g_svc.providers.active_count != 1) { FAIL("state/active wrong"); goto out; }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

/* ── Error paths ── */

static void test_null_args(void)
{
    TEST(null_args);
    if (eni_fw_service_init(NULL, &g_cfg) != ENI_ERR_INVALID) { FAIL("init(NULL svc)"); return; }
    if (eni_fw_service_init(&g_svc, NULL) != ENI_ERR_INVALID) { FAIL("init(NULL cfg)"); return; }
    if (eni_fw_service_add_provider(NULL, &mock_prov_ops, "x") != ENI_ERR_INVALID) { FAIL("add_provider(NULL svc)"); return; }
    if (eni_fw_service_start(NULL) != ENI_ERR_INVALID) { FAIL("start(NULL)"); return; }
    if (eni_fw_service_tick(NULL) != ENI_ERR_INVALID) { FAIL("tick(NULL)"); return; }
    if (eni_fw_service_stop(NULL) != ENI_ERR_INVALID) { FAIL("stop(NULL)"); return; }
    eni_fw_service_shutdown(NULL);

    if (setup(false) != ENI_OK) { FAIL("setup failed"); return; }
    if (eni_fw_service_add_provider(&g_svc, NULL, "x") != ENI_ERR_INVALID) { FAIL("add_provider(NULL ops)"); goto out; }
    if (eni_fw_service_add_provider(&g_svc, &mock_prov_ops, NULL) != ENI_ERR_INVALID) { FAIL("add_provider(NULL name)"); goto out; }
    if (g_svc.providers.count != 0) { FAIL("invalid add changed provider count"); goto out; }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

static void test_tick_requires_running(void)
{
    TEST(tick_requires_running);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    script_intent("move_cursor");
    if (eni_fw_service_tick(&g_svc) != ENI_ERR_RUNTIME) { FAIL("tick before start should be RUNTIME"); goto out; }
    if (g_script_pos != 0) { FAIL("tick before start polled provider"); goto out; }
    eni_fw_service_start(&g_svc);
    if (eni_fw_service_stop(&g_svc) != ENI_OK) { FAIL("stop failed"); goto out; }
    if (g_svc.state != ENI_FW_STATE_STOPPED || g_prov_stop_calls != 1) { FAIL("stop did not stop providers"); goto out; }
    if (eni_fw_service_tick(&g_svc) != ENI_ERR_RUNTIME) { FAIL("tick after stop should be RUNTIME"); goto out; }
    if (g_tool_calls != 0) { FAIL("tool ran while not running"); goto out; }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

static void test_start_failure_sets_error(void)
{
    TEST(start_failure_sets_error);
    if (setup(false) != ENI_OK) { FAIL("setup failed"); return; }
    if (eni_fw_service_start(&g_svc) != ENI_ERR_PROVIDER) { FAIL("no providers should give ENI_ERR_PROVIDER"); goto out; }
    if (g_svc.state != ENI_FW_STATE_ERROR) { FAIL("state should be ERROR"); goto out; }
    if (eni_fw_service_tick(&g_svc) != ENI_ERR_RUNTIME) { FAIL("tick in ERROR should be RUNTIME"); goto out; }
    eni_fw_service_shutdown(&g_svc);

    if (setup(false) != ENI_OK) { FAIL("setup failed"); return; }
    eni_fw_service_add_provider(&g_svc, &failing_prov_ops, "bad");
    if (eni_fw_service_start(&g_svc) == ENI_OK || g_svc.state != ENI_FW_STATE_ERROR) {
        FAIL("all providers failing should give ERROR"); goto out;
    }
    PASS();
out:
    eni_fw_service_shutdown(&g_svc);
}

/* ── Regression / lifecycle ── */

static void test_shutdown_releases_everything(void)
{
    TEST(shutdown_releases_everything);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    eni_fw_service_start(&g_svc);
    eni_fw_service_shutdown(&g_svc);
    if (g_prov_stop_calls != 1) { FAIL("shutdown of running service should stop providers"); return; }
    if (g_svc.state != ENI_FW_STATE_STOPPED) { FAIL("state should be STOPPED"); return; }
    if (g_prov_shutdown_calls != 1 || g_svc.providers.count != 0) { FAIL("providers not shut down"); return; }
    if (g_conn_shutdowns != 1 || g_svc.connectors.count != 0) { FAIL("connectors not shut down"); return; }
    /* Regression: the stream bus owns a mutex and a condvar created in init;
     * shutdown must release them. */
    if (g_svc.stream_bus.initialized) { FAIL("stream bus not destroyed on shutdown"); return; }
    /* Second shutdown is a no-op */
    eni_fw_service_shutdown(&g_svc);
    if (g_prov_shutdown_calls != 1 || g_conn_shutdowns != 1) { FAIL("double shutdown repeated teardown"); return; }
    PASS();
}

static void test_shutdown_without_start(void)
{
    TEST(shutdown_without_start);
    if (setup(true) != ENI_OK) { FAIL("setup failed"); return; }
    eni_fw_service_shutdown(&g_svc);
    if (g_prov_stop_calls != 0) { FAIL("never-started provider was stopped"); return; }
    if (g_svc.state != ENI_FW_STATE_INIT) { FAIL("state should stay INIT"); return; }
    if (g_svc.stream_bus.initialized) { FAIL("stream bus not destroyed on shutdown"); return; }
    PASS();
}

int main(void)
{
    printf("=== ENI Framework Service Tests ===\n\n");
    test_init_wires_config();
    test_allowed_intent_dispatched();
    test_denied_intent_not_executed();
    test_unknown_tool_audited_with_error();
    test_non_intent_broadcast_only();
    test_stats_reports_state();
    test_idle_tick();
    test_full_bus_counts_drop();
    test_partial_provider_start();
    test_null_args();
    test_tick_requires_running();
    test_start_failure_sets_error();
    test_shutdown_releases_everything();
    test_shutdown_without_start();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
