// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: framework/src/connectors.c, orchestrator.c, provider_manager.c —
// each module on its own, then wired together as a provider -> orchestrator
// -> connector pipeline.

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* dup, dup2, fileno */
#endif
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define cn_dup    _dup
#define cn_dup2   _dup2
#define cn_close  _close
#define cn_fileno _fileno
#else
#include <unistd.h>
#define cn_dup    dup
#define cn_dup2   dup2
#define cn_close  close
#define cn_fileno fileno
#endif
#include "eni/common.h"
#include "eni_fw/connectors.h"
#include "eni_fw/orchestrator.h"
#include "eni_fw/provider_manager.h"
#include "eni_fw/router.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); fflush(stdout); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* ── stdout capture for eni_fw_orchestrator_stats ── */
static FILE *cap_file;
static int   cap_saved_fd = -1;
static char  cap_buf[4096];

static int capture_begin(void)
{
    fflush(stdout);
    cap_file = tmpfile();
    if (!cap_file) return -1;
    cap_saved_fd = cn_dup(cn_fileno(stdout));
    if (cap_saved_fd < 0) { fclose(cap_file); return -1; }
    if (cn_dup2(cn_fileno(cap_file), cn_fileno(stdout)) < 0) {
        cn_close(cap_saved_fd); fclose(cap_file); return -1;
    }
    return 0;
}

static const char *capture_end(void)
{
    fflush(stdout);
    cn_dup2(cap_saved_fd, cn_fileno(stdout));
    cn_close(cap_saved_fd);
    rewind(cap_file);
    size_t n = fread(cap_buf, 1, sizeof(cap_buf) - 1, cap_file);
    cap_buf[n] = '\0';
    fclose(cap_file);
    return cap_buf;
}

/* The add/init APIs take the per-instance config as const void *; the doubles
 * keep it as their mutable ctx. Strip const without a -Wcast-qual warning. */
static void *as_ctx(const void *p)
{
    union { const void *c; void *m; } u;
    u.c = p;
    return u.m;
}

/* ── Connector doubles: per-connector state lives in conn->ctx ── */
typedef struct {
    int              sends;
    int              shutdowns;
    eni_status_t     send_rc;
    eni_event_type_t last_type;
    char             last_intent[ENI_EVENT_INTENT_MAX];
} conn_state_t;

static eni_status_t conn_init(eni_fw_connector_t *c, const void *cfg)
{
    c->ctx = as_ctx(cfg);
    return ENI_OK;
}
static eni_status_t conn_init_fail(eni_fw_connector_t *c, const void *cfg)
{
    (void)c; (void)cfg;
    return ENI_ERR_CONNECT;
}
static eni_status_t conn_send(eni_fw_connector_t *c, const eni_event_t *ev)
{
    conn_state_t *s = (conn_state_t *)c->ctx;
    s->sends++;
    s->last_type = ev->type;
    if (ev->type == ENI_EVENT_INTENT)
        snprintf(s->last_intent, sizeof(s->last_intent), "%s", ev->payload.intent.name);
    return s->send_rc;
}
static void conn_shutdown(eni_fw_connector_t *c)
{
    ((conn_state_t *)c->ctx)->shutdowns++;
}

static const eni_fw_connector_ops_t conn_ops = {
    .name = "rec", .init = conn_init, .send = conn_send, .recv = NULL, .shutdown = conn_shutdown,
};
static const eni_fw_connector_ops_t conn_ops_fail = {
    .name = "fail", .init = conn_init_fail, .send = conn_send, .recv = NULL, .shutdown = conn_shutdown,
};
static const eni_fw_connector_ops_t conn_ops_nosend = {
    .name = "nosend", .init = NULL, .send = NULL, .recv = NULL, .shutdown = NULL,
};

/* ── Provider doubles: each provider replays its own script from ctx ── */
typedef struct {
    const char *intents[4];
    int         len, pos;
    eni_status_t start_rc;
    eni_status_t init_rc;
    int         stops, shutdowns;
} prov_state_t;

static eni_status_t prov_init(eni_provider_t *p, const void *cfg)
{
    const prov_state_t *s = (const prov_state_t *)cfg;
    p->ctx = as_ctx(cfg);
    return s ? s->init_rc : ENI_OK;
}
static eni_status_t prov_start(eni_provider_t *p) { return ((prov_state_t *)p->ctx)->start_rc; }
static eni_status_t prov_stop(eni_provider_t *p) { ((prov_state_t *)p->ctx)->stops++; return ENI_OK; }
static void prov_shutdown(eni_provider_t *p) { ((prov_state_t *)p->ctx)->shutdowns++; }
static eni_status_t prov_poll(eni_provider_t *p, eni_event_t *ev)
{
    prov_state_t *s = (prov_state_t *)p->ctx;
    if (s->pos >= s->len) return ENI_ERR_TIMEOUT;
    eni_event_init(ev, ENI_EVENT_INTENT, p->name);
    eni_event_set_intent(ev, s->intents[s->pos++], 0.9f);
    return ENI_OK;
}
static const eni_provider_ops_t prov_ops = {
    .name = "scripted", .init = prov_init, .poll = prov_poll,
    .start = prov_start, .stop = prov_stop, .shutdown = prov_shutdown,
};

/* ── Tools ── */
static int g_ok_calls, g_fail_calls;
static eni_status_t tool_ok(const eni_tool_call_t *call, eni_tool_result_t *r)
{
    (void)call; g_ok_calls++;
    r->len = (size_t)snprintf(r->data, sizeof(r->data), "done");
    return ENI_OK;
}
static eni_status_t tool_fail(const eni_tool_call_t *call, eni_tool_result_t *r)
{
    (void)call; (void)r; g_fail_calls++;
    return ENI_ERR_IO;
}

static eni_tool_entry_t make_tool(const char *name, eni_tool_exec_fn fn)
{
    eni_tool_entry_t t;
    memset(&t, 0, sizeof(t));
    snprintf(t.name, sizeof(t.name), "%s", name);
    t.description = "test";
    t.exec = fn;
    return t;
}

static eni_tool_call_t make_call(const char *tool)
{
    eni_tool_call_t c;
    memset(&c, 0, sizeof(c));
    snprintf(c.tool, sizeof(c.tool), "%s", tool);
    return c;
}

/* ════════════════════ connectors.c ════════════════════ */

static void test_connector_add_and_broadcast(void)
{
    TEST(connector_add_and_broadcast);
    eni_fw_connector_manager_t mgr;
    conn_state_t a, b;
    memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b));
    if (eni_fw_connector_manager_init(&mgr) != ENI_OK) { FAIL("init failed"); return; }
    if (eni_fw_connector_manager_add(&mgr, &conn_ops, "a", &a) != ENI_OK ||
        eni_fw_connector_manager_add(&mgr, &conn_ops, "b", &b) != ENI_OK) {
        FAIL("add failed"); return;
    }
    if (mgr.count != 2 || !mgr.connectors[0].active || strcmp(mgr.connectors[1].name, "b") != 0) {
        FAIL("manager state wrong"); return;
    }
    if (mgr.connectors[0].ctx != &a) { FAIL("init did not receive config"); return; }
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_FEATURES, "src");
    if (eni_fw_connector_broadcast(&mgr, &ev) != ENI_OK) { FAIL("broadcast failed"); return; }
    if (a.sends != 1 || b.sends != 1 || a.last_type != ENI_EVENT_FEATURES) { FAIL("not every connector got the event"); return; }
    eni_fw_connector_manager_shutdown(&mgr);
    if (a.shutdowns != 1 || b.shutdowns != 1 || mgr.count != 0) { FAIL("shutdown incomplete"); return; }
    if (mgr.connectors[0].active) { FAIL("connector still active after shutdown"); return; }
    PASS();
}

static void test_connector_send_failure_isolated(void)
{
    TEST(connector_send_failure_isolated);
    eni_fw_connector_manager_t mgr;
    conn_state_t bad, good;
    memset(&bad, 0, sizeof(bad)); memset(&good, 0, sizeof(good));
    bad.send_rc = ENI_ERR_IO;
    eni_fw_connector_manager_init(&mgr);
    eni_fw_connector_manager_add(&mgr, &conn_ops, "bad", &bad);
    eni_fw_connector_manager_add(&mgr, &conn_ops_nosend, "nosend", NULL);
    eni_fw_connector_manager_add(&mgr, &conn_ops, "good", &good);
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_RAW, "src");
    if (eni_fw_connector_broadcast(&mgr, &ev) != ENI_OK) { FAIL("one failing send should not fail broadcast"); return; }
    if (bad.sends != 1 || good.sends != 1) { FAIL("later connector skipped after failure / NULL send"); return; }
    /* Inactive connectors are skipped */
    mgr.connectors[2].active = false;
    eni_fw_connector_broadcast(&mgr, &ev);
    if (good.sends != 1 || bad.sends != 2) { FAIL("inactive connector received event"); return; }
    eni_fw_connector_manager_shutdown(&mgr); /* NULL shutdown op must be tolerated */
    if (bad.shutdowns != 1 || good.shutdowns != 1) { FAIL("shutdown counts wrong"); return; }
    PASS();
}

static void test_connector_init_failure(void)
{
    TEST(connector_init_failure);
    eni_fw_connector_manager_t mgr;
    conn_state_t s;
    memset(&s, 0, sizeof(s));
    eni_fw_connector_manager_init(&mgr);
    if (eni_fw_connector_manager_add(&mgr, &conn_ops_fail, "f", &s) != ENI_ERR_CONNECT) { FAIL("init error not propagated"); return; }
    if (mgr.count != 0) { FAIL("failed connector counted"); return; }
    /* The slot is reused by the next successful add */
    if (eni_fw_connector_manager_add(&mgr, &conn_ops, "ok", &s) != ENI_OK || mgr.count != 1 ||
        strcmp(mgr.connectors[0].name, "ok") != 0) {
        FAIL("slot not reused"); return;
    }
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_RAW, "src");
    eni_fw_connector_broadcast(&mgr, &ev);
    if (s.sends != 1) { FAIL("failed connector reached by broadcast or good one missed"); return; }
    eni_fw_connector_manager_shutdown(&mgr);
    PASS();
}

static void test_connector_bounds(void)
{
    TEST(connector_bounds);
    eni_fw_connector_manager_t mgr;
    conn_state_t s;
    memset(&s, 0, sizeof(s));
    eni_fw_connector_manager_init(&mgr);
    char longname[100];
    memset(longname, 'n', sizeof(longname) - 1);
    longname[sizeof(longname) - 1] = '\0';
    if (eni_fw_connector_manager_add(&mgr, &conn_ops, longname, &s) != ENI_OK) { FAIL("long name add failed"); return; }
    if (strlen(mgr.connectors[0].name) != ENI_FW_CONNECTOR_NAME_MAX - 1) { FAIL("name not truncated to MAX-1"); return; }
    for (int i = 1; i < ENI_FW_MAX_CONNECTORS; i++) {
        if (eni_fw_connector_manager_add(&mgr, &conn_ops, "c", &s) != ENI_OK) { FAIL("add within capacity failed"); return; }
    }
    if (eni_fw_connector_manager_add(&mgr, &conn_ops, "extra", &s) != ENI_ERR_OVERFLOW) { FAIL("17th add should overflow"); return; }
    if (mgr.count != ENI_FW_MAX_CONNECTORS) { FAIL("count changed on overflow"); return; }
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_RAW, "src");
    eni_fw_connector_broadcast(&mgr, &ev);
    if (s.sends != ENI_FW_MAX_CONNECTORS) { FAIL("broadcast should reach all 16"); return; }
    eni_fw_connector_manager_shutdown(&mgr);
    if (s.shutdowns != ENI_FW_MAX_CONNECTORS) { FAIL("all 16 should shut down"); return; }
    PASS();
}

static void test_connector_null_args(void)
{
    TEST(connector_null_args);
    eni_fw_connector_manager_t mgr;
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_RAW, "src");
    if (eni_fw_connector_manager_init(NULL) != ENI_ERR_INVALID) { FAIL("init(NULL)"); return; }
    eni_fw_connector_manager_init(&mgr);
    if (eni_fw_connector_manager_add(NULL, &conn_ops, "x", NULL) != ENI_ERR_INVALID) { FAIL("add(NULL mgr)"); return; }
    if (eni_fw_connector_manager_add(&mgr, NULL, "x", NULL) != ENI_ERR_INVALID) { FAIL("add(NULL ops)"); return; }
    if (eni_fw_connector_manager_add(&mgr, &conn_ops, NULL, NULL) != ENI_ERR_INVALID) { FAIL("add(NULL name)"); return; }
    if (mgr.count != 0) { FAIL("invalid add changed count"); return; }
    if (eni_fw_connector_broadcast(NULL, &ev) != ENI_ERR_INVALID) { FAIL("broadcast(NULL mgr)"); return; }
    if (eni_fw_connector_broadcast(&mgr, NULL) != ENI_ERR_INVALID) { FAIL("broadcast(NULL ev)"); return; }
    if (eni_fw_connector_broadcast(&mgr, &ev) != ENI_OK) { FAIL("broadcast to empty manager"); return; }
    eni_fw_connector_manager_shutdown(NULL);
    PASS();
}

/* ════════════════════ orchestrator.c ════════════════════ */

static void test_orchestrator_policy_gate(void)
{
    TEST(orchestrator_policy_gate);
    eni_policy_engine_t pol;
    eni_fw_router_t router;
    eni_fw_orchestrator_t orch;
    eni_policy_init(&pol);
    eni_policy_add_rule(&pol, "blocked", ENI_POLICY_DENY, ENI_ACTION_RESTRICTED);
    eni_fw_router_init(&router);
    eni_fw_router_add_rule(&router, ENI_EVENT_INTENT, ENI_ROUTE_CRITICAL, 5, true);
    if (eni_fw_orchestrator_init(&orch, &pol, &router) != ENI_OK) { FAIL("init failed"); return; }
    eni_tool_entry_t t1 = make_tool("allowed", tool_ok);
    eni_tool_entry_t t2 = make_tool("blocked", tool_ok);
    eni_fw_orchestrator_register_tool(&orch, &t1);
    eni_fw_orchestrator_register_tool(&orch, &t2);
    g_ok_calls = 0;

    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "src");
    eni_tool_result_t res;
    eni_tool_call_t call = make_call("allowed");
    if (eni_fw_orchestrator_dispatch(&orch, &ev, &call, &res) != ENI_OK) { FAIL("allowed dispatch failed"); return; }
    if (g_ok_calls != 1 || res.status != ENI_OK || strcmp(res.data, "done") != 0) { FAIL("tool result not returned"); return; }

    call = make_call("blocked");
    memset(&res, 0, sizeof(res));
    if (eni_fw_orchestrator_dispatch(&orch, &ev, &call, &res) != ENI_ERR_POLICY_DENIED) { FAIL("deny not enforced"); return; }
    if (g_ok_calls != 1) { FAIL("denied tool executed"); return; }
    if (res.status != ENI_ERR_POLICY_DENIED) { FAIL("result status not set on deny"); return; }
    if (orch.exec_count != 1 || orch.denied_count != 1) { FAIL("exec/denied counters wrong"); return; }

    /* Default-deny applies to tools without an explicit rule */
    eni_policy_set_default_deny(&pol, true);
    call = make_call("allowed");
    if (eni_fw_orchestrator_dispatch(&orch, &ev, &call, &res) != ENI_ERR_POLICY_DENIED) { FAIL("default deny not enforced"); return; }
    if (orch.denied_count != 2 || g_ok_calls != 1) { FAIL("default deny counters wrong"); return; }
    PASS();
}

static void test_orchestrator_exec_errors(void)
{
    TEST(orchestrator_exec_errors);
    eni_fw_orchestrator_t orch;
    /* No policy and no router: everything goes straight to the registry */
    eni_fw_orchestrator_init(&orch, NULL, NULL);
    eni_tool_entry_t t = make_tool("broken", tool_fail);
    eni_fw_orchestrator_register_tool(&orch, &t);
    g_fail_calls = 0;
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "src");
    eni_tool_result_t res;
    eni_tool_call_t call = make_call("broken");
    if (eni_fw_orchestrator_dispatch(&orch, &ev, &call, &res) != ENI_ERR_IO) { FAIL("tool error not propagated"); return; }
    if (g_fail_calls != 1 || res.status != ENI_ERR_IO) { FAIL("tool not run / status not set"); return; }
    if (orch.exec_count != 0 || orch.denied_count != 0) { FAIL("failed exec must not count"); return; }
    call = make_call("missing");
    if (eni_fw_orchestrator_dispatch(&orch, &ev, &call, &res) != ENI_ERR_NOT_FOUND) { FAIL("missing tool should be NOT_FOUND"); return; }
    if (orch.exec_count != 0) { FAIL("missing tool counted"); return; }
    PASS();
}

static void test_orchestrator_stats_and_nulls(void)
{
    TEST(orchestrator_stats_and_nulls);
    eni_fw_orchestrator_t orch;
    eni_event_t ev;
    eni_tool_call_t call = make_call("x");
    eni_tool_result_t res;
    eni_event_init(&ev, ENI_EVENT_INTENT, "src");
    if (eni_fw_orchestrator_init(NULL, NULL, NULL) != ENI_ERR_INVALID) { FAIL("init(NULL)"); return; }
    eni_fw_orchestrator_init(&orch, NULL, NULL);
    eni_tool_entry_t t = make_tool("x", tool_ok);
    if (eni_fw_orchestrator_register_tool(NULL, &t) != ENI_ERR_INVALID) { FAIL("register(NULL orch)"); return; }
    if (eni_fw_orchestrator_register_tool(&orch, NULL) != ENI_ERR_INVALID) { FAIL("register(NULL entry)"); return; }
    if (eni_fw_orchestrator_dispatch(NULL, &ev, &call, &res) != ENI_ERR_INVALID ||
        eni_fw_orchestrator_dispatch(&orch, NULL, &call, &res) != ENI_ERR_INVALID ||
        eni_fw_orchestrator_dispatch(&orch, &ev, NULL, &res) != ENI_ERR_INVALID ||
        eni_fw_orchestrator_dispatch(&orch, &ev, &call, NULL) != ENI_ERR_INVALID) {
        FAIL("dispatch NULL args"); return;
    }
    eni_fw_orchestrator_register_tool(&orch, &t);
    g_ok_calls = 0;
    eni_fw_orchestrator_dispatch(&orch, &ev, &call, &res);
    eni_fw_orchestrator_dispatch(&orch, &ev, &call, &res);
    if (capture_begin() != 0) { FAIL("stdout capture failed"); return; }
    eni_fw_orchestrator_stats(&orch);
    eni_fw_orchestrator_stats(NULL);
    const char *out = capture_end();
    if (strcmp(out, "[orchestrator] executed=2 denied=0 tools=1\n") != 0) {
        FAIL("stats line wrong"); printf("    got: %s", out); return;
    }
    PASS();
}

/* ════════════════════ provider_manager.c ════════════════════ */

static void test_provider_manager_lifecycle(void)
{
    TEST(provider_manager_lifecycle);
    eni_fw_provider_manager_t mgr;
    prov_state_t a, b;
    memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b));
    a.intents[0] = "a1"; a.len = 1;
    b.intents[0] = "b1"; b.intents[1] = "b2"; b.len = 2;
    eni_fw_provider_manager_init(&mgr);
    if (eni_fw_provider_manager_add(&mgr, &prov_ops, "pa", &a) != ENI_OK ||
        eni_fw_provider_manager_add(&mgr, &prov_ops, "pb", &b) != ENI_OK) {
        FAIL("add failed"); return;
    }
    eni_event_t ev;
    int idx = -1;
    /* Not started: nothing is polled */
    if (eni_fw_provider_manager_poll_any(&mgr, &ev, &idx) != ENI_ERR_TIMEOUT || a.pos != 0) { FAIL("polled before start"); return; }
    if (eni_fw_provider_manager_start_all(&mgr) != ENI_OK || mgr.active_count != 2) { FAIL("start_all failed"); return; }

    /* poll_any returns the first provider with data, in registration order */
    const char *want_name[] = { "a1", "b1", "b2" };
    const int   want_idx[]  = { 0, 1, 1 };
    for (int i = 0; i < 3; i++) {
        idx = -1;
        if (eni_fw_provider_manager_poll_any(&mgr, &ev, &idx) != ENI_OK) { FAIL("poll_any returned no event"); return; }
        if (idx != want_idx[i] || strcmp(ev.payload.intent.name, want_name[i]) != 0) { FAIL("wrong provider/order"); return; }
    }
    if (strcmp(ev.source, "pb") != 0) { FAIL("event source should be provider name"); return; }
    if (eni_fw_provider_manager_poll_any(&mgr, &ev, NULL) != ENI_ERR_TIMEOUT) { FAIL("drained manager should time out"); return; }

    eni_fw_provider_manager_stop_all(&mgr);
    if (a.stops != 1 || b.stops != 1 || mgr.active_count != 0) { FAIL("stop_all incomplete"); return; }
    eni_fw_provider_manager_shutdown(&mgr);
    if (a.shutdowns != 1 || b.shutdowns != 1 || mgr.count != 0) { FAIL("shutdown incomplete"); return; }
    PASS();
}

static void test_provider_manager_failures(void)
{
    TEST(provider_manager_failures);
    eni_fw_provider_manager_t mgr;
    prov_state_t bad_init, bad_start, good;
    memset(&bad_init, 0, sizeof(bad_init));
    memset(&bad_start, 0, sizeof(bad_start));
    memset(&good, 0, sizeof(good));
    bad_init.init_rc = ENI_ERR_CONFIG;
    bad_start.start_rc = ENI_ERR_IO;
    bad_start.intents[0] = "never"; bad_start.len = 1;
    good.intents[0] = "g"; good.len = 1;
    eni_fw_provider_manager_init(&mgr);
    if (eni_fw_provider_manager_add(&mgr, &prov_ops, "badinit", &bad_init) != ENI_ERR_CONFIG) { FAIL("init error not propagated"); return; }
    if (mgr.count != 0) { FAIL("failed provider counted"); return; }

    eni_fw_provider_manager_add(&mgr, &prov_ops, "badstart", &bad_start);
    if (eni_fw_provider_manager_start_all(&mgr) != ENI_ERR_PROVIDER || mgr.active_count != 0) {
        FAIL("all-failed start should be ENI_ERR_PROVIDER"); return;
    }
    eni_fw_provider_manager_add(&mgr, &prov_ops, "good", &good);
    if (eni_fw_provider_manager_start_all(&mgr) != ENI_OK || mgr.active_count != 1) { FAIL("partial start wrong"); return; }
    eni_event_t ev;
    int idx = -1;
    if (eni_fw_provider_manager_poll_any(&mgr, &ev, &idx) != ENI_OK || idx != 1 ||
        strcmp(ev.payload.intent.name, "g") != 0) {
        FAIL("non-running provider polled"); return;
    }
    if (bad_start.pos != 0) { FAIL("failed provider was polled"); return; }
    eni_fw_provider_manager_shutdown(&mgr);
    if (good.stops != 1) { FAIL("shutdown should stop running provider"); return; }
    if (bad_start.stops != 0) { FAIL("never-started provider was stopped"); return; }
    PASS();
}

static void test_provider_manager_bounds_and_nulls(void)
{
    TEST(provider_manager_bounds_and_nulls);
    eni_fw_provider_manager_t mgr;
    prov_state_t s;
    memset(&s, 0, sizeof(s));
    eni_event_t ev;
    if (eni_fw_provider_manager_init(NULL) != ENI_ERR_INVALID) { FAIL("init(NULL)"); return; }
    eni_fw_provider_manager_init(&mgr);
    if (eni_fw_provider_manager_add(NULL, &prov_ops, "x", &s) != ENI_ERR_INVALID ||
        eni_fw_provider_manager_add(&mgr, NULL, "x", &s) != ENI_ERR_INVALID ||
        eni_fw_provider_manager_add(&mgr, &prov_ops, NULL, &s) != ENI_ERR_INVALID) {
        FAIL("add NULL args"); return;
    }
    if (eni_fw_provider_manager_start_all(NULL) != ENI_ERR_INVALID ||
        eni_fw_provider_manager_stop_all(NULL) != ENI_ERR_INVALID ||
        eni_fw_provider_manager_poll_any(NULL, &ev, NULL) != ENI_ERR_INVALID ||
        eni_fw_provider_manager_poll_any(&mgr, NULL, NULL) != ENI_ERR_INVALID) {
        FAIL("NULL mgr/ev"); return;
    }
    eni_fw_provider_manager_shutdown(NULL);
    for (int i = 0; i < ENI_FW_MAX_PROVIDERS; i++) {
        if (eni_fw_provider_manager_add(&mgr, &prov_ops, "p", &s) != ENI_OK) { FAIL("add within capacity failed"); return; }
    }
    if (eni_fw_provider_manager_add(&mgr, &prov_ops, "extra", &s) != ENI_ERR_OVERFLOW) { FAIL("17th add should overflow"); return; }
    if (mgr.count != ENI_FW_MAX_PROVIDERS) { FAIL("count changed on overflow"); return; }
    eni_fw_provider_manager_shutdown(&mgr);
    if (s.shutdowns != ENI_FW_MAX_PROVIDERS) { FAIL("all 16 should shut down"); return; }
    PASS();
}

/* ════════════════════ integration ════════════════════ */

/* Two providers feed intents; the orchestrator executes allowed ones and
 * refuses denied ones; every event is broadcast to two connectors. */
static void test_pipeline_provider_orchestrator_connectors(void)
{
    TEST(pipeline_provider_orchestrator_connectors);
    eni_fw_provider_manager_t pm;
    eni_fw_connector_manager_t cm;
    eni_fw_orchestrator_t orch;
    eni_policy_engine_t pol;
    eni_fw_router_t router;
    prov_state_t p1, p2;
    conn_state_t c1, c2;
    memset(&p1, 0, sizeof(p1)); memset(&p2, 0, sizeof(p2));
    memset(&c1, 0, sizeof(c1)); memset(&c2, 0, sizeof(c2));
    p1.intents[0] = "open"; p1.intents[1] = "delete_all"; p1.len = 2;
    p2.intents[0] = "open"; p2.intents[1] = "unknown"; p2.len = 2;

    eni_policy_init(&pol);
    eni_policy_add_rule(&pol, "delete_all", ENI_POLICY_DENY, ENI_ACTION_RESTRICTED);
    eni_fw_router_init(&router);
    eni_fw_orchestrator_init(&orch, &pol, &router);
    eni_tool_entry_t open_t = make_tool("open", tool_ok);
    eni_tool_entry_t del_t  = make_tool("delete_all", tool_ok);
    eni_fw_orchestrator_register_tool(&orch, &open_t);
    eni_fw_orchestrator_register_tool(&orch, &del_t);

    eni_fw_provider_manager_init(&pm);
    eni_fw_provider_manager_add(&pm, &prov_ops, "p1", &p1);
    eni_fw_provider_manager_add(&pm, &prov_ops, "p2", &p2);
    eni_fw_connector_manager_init(&cm);
    eni_fw_connector_manager_add(&cm, &conn_ops, "c1", &c1);
    eni_fw_connector_manager_add(&cm, &conn_ops, "c2", &c2);
    eni_fw_provider_manager_start_all(&pm);

    g_ok_calls = 0;
    int ok = 0, denied = 0, missing = 0, events = 0;
    eni_event_t ev;
    while (eni_fw_provider_manager_poll_any(&pm, &ev, NULL) == ENI_OK) {
        events++;
        eni_tool_call_t call = make_call(ev.payload.intent.name);
        eni_tool_result_t res;
        eni_status_t st = eni_fw_orchestrator_dispatch(&orch, &ev, &call, &res);
        if (st == ENI_OK) ok++;
        else if (st == ENI_ERR_POLICY_DENIED) denied++;
        else if (st == ENI_ERR_NOT_FOUND) missing++;
        eni_fw_connector_broadcast(&cm, &ev);
        if (events > 10) break; /* guard against a provider that never drains */
    }
    if (events != 4) { FAIL("expected 4 events from 2 providers"); goto out; }
    if (ok != 2 || denied != 1 || missing != 1) { FAIL("dispatch outcomes wrong"); goto out; }
    if (g_ok_calls != 2) { FAIL("denied tool must not run"); goto out; }
    if (orch.exec_count != 2 || orch.denied_count != 1) { FAIL("orchestrator counters wrong"); goto out; }
    if (c1.sends != 4 || c2.sends != 4) { FAIL("connectors should see every event"); goto out; }
    if (strcmp(c1.last_intent, "unknown") != 0) { FAIL("last broadcast should be p2's last event"); goto out; }
    PASS();
out:
    eni_fw_provider_manager_shutdown(&pm);
    eni_fw_connector_manager_shutdown(&cm);
}

int main(void)
{
    printf("=== ENI Framework Connectors / Orchestrator / Provider Manager Tests ===\n\n");
    test_connector_add_and_broadcast();
    test_connector_send_failure_isolated();
    test_connector_init_failure();
    test_connector_bounds();
    test_connector_null_args();
    test_orchestrator_policy_gate();
    test_orchestrator_exec_errors();
    test_orchestrator_stats_and_nulls();
    test_provider_manager_lifecycle();
    test_provider_manager_failures();
    test_provider_manager_bounds_and_nulls();
    test_pipeline_provider_orchestrator_connectors();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
