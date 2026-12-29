// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: framework/src/observability.c — metrics counters and audit ring

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* dup, dup2, fileno */
#endif
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define obs_dup    _dup
#define obs_dup2   _dup2
#define obs_close  _close
#define obs_fileno _fileno
#else
#include <unistd.h>
#define obs_dup    dup
#define obs_dup2   dup2
#define obs_close  close
#define obs_fileno fileno
#endif
#include "eni/common.h"
#include "eni_fw/observability.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); fflush(stdout); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* The observability struct holds a 512-entry audit ring; keep it off the stack. */
static eni_fw_observability_t g_obs;

/* ── stdout capture: dump_* write to stdout, so redirect it into a tmpfile ── */
static FILE *cap_file;
static int   cap_saved_fd = -1;
static char  cap_buf[65536];

static int capture_begin(void)
{
    fflush(stdout);
    cap_file = tmpfile();
    if (!cap_file) return -1;
    cap_saved_fd = obs_dup(obs_fileno(stdout));
    if (cap_saved_fd < 0) { fclose(cap_file); return -1; }
    if (obs_dup2(obs_fileno(cap_file), obs_fileno(stdout)) < 0) {
        obs_close(cap_saved_fd); fclose(cap_file); return -1;
    }
    return 0;
}

static const char *capture_end(void)
{
    fflush(stdout);
    obs_dup2(cap_saved_fd, obs_fileno(stdout));
    obs_close(cap_saved_fd);
    cap_saved_fd = -1;
    rewind(cap_file);
    size_t n = fread(cap_buf, 1, sizeof(cap_buf) - 1, cap_file);
    cap_buf[n] = '\0';
    fclose(cap_file);
    cap_file = NULL;
    return cap_buf;
}

static int count_substr(const char *hay, const char *needle)
{
    int n = 0;
    size_t len = strlen(needle);
    for (const char *p = strstr(hay, needle); p; p = strstr(p + len, needle)) n++;
    return n;
}

/* ── Functionality ── */

static void test_init(void)
{
    TEST(init);
    memset(&g_obs, 0xAB, sizeof(g_obs));
    if (eni_fw_observability_init(&g_obs, true, false, true) != ENI_OK) { FAIL("init failed"); return; }
    if (!g_obs.metrics_enabled || g_obs.audit_enabled || !g_obs.trace_enabled) { FAIL("flags not stored"); return; }
    if (g_obs.metrics.events_ingested != 0 || g_obs.metrics.total_latency_ms != 0 ||
        g_obs.audit_count != 0 || g_obs.audit_head != 0) {
        FAIL("state not zeroed"); return;
    }
    PASS();
}

static void test_counters_when_enabled(void)
{
    TEST(counters_when_enabled);
    eni_fw_observability_init(&g_obs, true, false, false);
    for (int i = 0; i < 5; i++) eni_fw_observability_record_event(&g_obs);
    eni_fw_observability_record_exec(&g_obs, 10);
    eni_fw_observability_record_exec(&g_obs, 20);
    eni_fw_observability_record_exec(&g_obs, 30);
    eni_fw_observability_record_denied(&g_obs);
    eni_fw_observability_record_drop(&g_obs);
    eni_fw_observability_record_drop(&g_obs);
    const eni_fw_metrics_t *m = &g_obs.metrics;
    if (m->events_ingested != 5) { FAIL("ingested != 5"); return; }
    if (m->events_executed != 3) { FAIL("executed != 3"); return; }
    if (m->total_latency_ms != 60) { FAIL("total latency != 60"); return; }
    if (m->events_denied != 1) { FAIL("denied != 1"); return; }
    if (m->events_dropped != 2) { FAIL("dropped != 2"); return; }
    if (m->events_routed != 0) { FAIL("routed should be untouched"); return; }
    PASS();
}

static void test_counters_when_disabled(void)
{
    TEST(counters_when_disabled);
    eni_fw_observability_init(&g_obs, false, true, false);
    eni_fw_observability_record_event(&g_obs);
    eni_fw_observability_record_exec(&g_obs, 99);
    eni_fw_observability_record_denied(&g_obs);
    eni_fw_observability_record_drop(&g_obs);
    const eni_fw_metrics_t *m = &g_obs.metrics;
    if (m->events_ingested || m->events_executed || m->total_latency_ms ||
        m->events_denied || m->events_dropped) {
        FAIL("metrics disabled but counters moved"); return;
    }
    PASS();
}

static void test_audit_records_entry(void)
{
    TEST(audit_records_entry);
    eni_fw_observability_init(&g_obs, false, true, false);
    eni_fw_observability_audit(&g_obs, "move_cursor", "provider_a", ENI_OK);
    eni_fw_observability_audit(&g_obs, "click", "provider_b", ENI_ERR_POLICY_DENIED);
    if (g_obs.audit_count != 2 || g_obs.audit_head != 0) { FAIL("count/head wrong"); return; }
    const eni_fw_audit_entry_t *e0 = &g_obs.audit_log[0];
    const eni_fw_audit_entry_t *e1 = &g_obs.audit_log[1];
    if (strcmp(e0->action, "move_cursor") != 0 || strcmp(e0->source, "provider_a") != 0 || e0->result != ENI_OK) {
        FAIL("first entry wrong"); return;
    }
    if (strcmp(e1->action, "click") != 0 || strcmp(e1->source, "provider_b") != 0 ||
        e1->result != ENI_ERR_POLICY_DENIED) {
        FAIL("second entry wrong"); return;
    }
    if (e0->timestamp.sec == 0 && e0->timestamp.nsec == 0) { FAIL("timestamp not set"); return; }
    PASS();
}

static void test_audit_disabled(void)
{
    TEST(audit_disabled);
    eni_fw_observability_init(&g_obs, true, false, false);
    eni_fw_observability_audit(&g_obs, "a", "s", ENI_OK);
    if (g_obs.audit_count != 0 || g_obs.audit_log[0].action[0] != '\0') { FAIL("audit disabled but entry written"); return; }
    PASS();
}

static void test_dump_metrics_output(void)
{
    TEST(dump_metrics_output);
    eni_fw_observability_init(&g_obs, true, false, false);
    eni_fw_observability_record_event(&g_obs);
    eni_fw_observability_record_event(&g_obs);
    eni_fw_observability_record_exec(&g_obs, 10);
    eni_fw_observability_record_exec(&g_obs, 25);
    eni_fw_observability_record_drop(&g_obs);
    if (capture_begin() != 0) { FAIL("stdout capture failed"); return; }
    eni_fw_observability_dump_metrics(&g_obs);
    const char *out = capture_end();
    if (!strstr(out, "ingested=2 routed=0 executed=2 denied=0 dropped=1 avg_latency=17 ms")) {
        FAIL("metrics line wrong"); printf("    got: %s", out); return;
    }
    PASS();
}

/* ── Edge cases ── */

static void test_dump_metrics_zero_exec(void)
{
    TEST(dump_metrics_zero_exec);
    eni_fw_observability_init(&g_obs, true, false, false);
    eni_fw_observability_record_event(&g_obs);
    if (capture_begin() != 0) { FAIL("stdout capture failed"); return; }
    eni_fw_observability_dump_metrics(&g_obs);
    const char *out = capture_end();
    if (!strstr(out, "executed=0") || !strstr(out, "avg_latency=0 ms")) {
        FAIL("zero-exec average should print 0"); printf("    got: %s", out); return;
    }
    PASS();
}

static void test_audit_truncates_long_strings(void)
{
    TEST(audit_truncates_long_strings);
    char act[200], src[200];
    memset(act, 'A', sizeof(act) - 1); act[sizeof(act) - 1] = '\0';
    memset(src, 'S', sizeof(src) - 1); src[sizeof(src) - 1] = '\0';
    eni_fw_observability_init(&g_obs, false, true, false);
    eni_fw_observability_audit(&g_obs, act, src, ENI_OK);
    const eni_fw_audit_entry_t *e = &g_obs.audit_log[0];
    if (strlen(e->action) != ENI_POLICY_ACTION_MAX - 1) { FAIL("action not truncated to MAX-1"); return; }
    if (strlen(e->source) != ENI_EVENT_SOURCE_MAX - 1) { FAIL("source not truncated to MAX-1"); return; }
    if (e->action[0] != 'A' || e->source[0] != 'S') { FAIL("content wrong"); return; }

    /* Exactly MAX-1 characters fits unchanged */
    act[ENI_POLICY_ACTION_MAX - 1] = '\0';
    eni_fw_observability_audit(&g_obs, act, "x", ENI_OK);
    if (strcmp(g_obs.audit_log[1].action, act) != 0) { FAIL("MAX-1 action altered"); return; }
    PASS();
}

static void test_audit_null_strings(void)
{
    TEST(audit_null_strings);
    eni_fw_observability_init(&g_obs, false, true, false);
    /* Pre-fill slot 0 so a NULL write must actively clear it */
    memcpy(g_obs.audit_log[0].action, "stale", 6);
    memcpy(g_obs.audit_log[0].source, "stale", 6);
    eni_fw_observability_audit(&g_obs, NULL, NULL, ENI_ERR_INVALID);
    if (g_obs.audit_count != 1) { FAIL("NULL strings should still record"); return; }
    if (g_obs.audit_log[0].action[0] != '\0' || g_obs.audit_log[0].source[0] != '\0') {
        FAIL("NULL action/source should be stored empty"); return;
    }
    if (g_obs.audit_log[0].result != ENI_ERR_INVALID) { FAIL("result not stored"); return; }
    PASS();
}

static void test_audit_ring_wraps(void)
{
    TEST(audit_ring_wraps);
    eni_fw_observability_init(&g_obs, false, true, false);
    char act[32];
    const int total = ENI_FW_AUDIT_LOG_MAX + 3;
    for (int i = 0; i < total; i++) {
        snprintf(act, sizeof(act), "act%d", i);
        eni_fw_observability_audit(&g_obs, act, "src", ENI_OK);
    }
    if (g_obs.audit_count != ENI_FW_AUDIT_LOG_MAX) { FAIL("count should cap at MAX"); return; }
    if (g_obs.audit_head != 3) { FAIL("head should advance past 3 overwritten entries"); return; }
    /* Oldest surviving entry is act3; newest act514 overwrote slot 2 */
    if (strcmp(g_obs.audit_log[g_obs.audit_head].action, "act3") != 0) { FAIL("oldest entry wrong"); return; }
    if (strcmp(g_obs.audit_log[2].action, "act514") != 0) { FAIL("newest entry not in slot 2"); return; }

    if (capture_begin() != 0) { FAIL("stdout capture failed"); return; }
    eni_fw_observability_dump_audit(&g_obs, 2);
    const char *out = capture_end();
    const char *p1 = strstr(out, "act513 from src");
    const char *p2 = strstr(out, "act514 from src");
    if (!strstr(out, "[audit] last 2 entries:") || !p1 || !p2 || p1 > p2) {
        FAIL("dump of last 2 after wrap wrong"); printf("    got: %s", out); return;
    }
    if (count_substr(out, " from src") != 2) { FAIL("dump printed wrong number of entries"); return; }
    PASS();
}

static void test_dump_audit_last_n(void)
{
    TEST(dump_audit_last_n);
    eni_fw_observability_init(&g_obs, false, true, false);
    eni_fw_observability_audit(&g_obs, "first", "s", ENI_OK);
    eni_fw_observability_audit(&g_obs, "second", "s", ENI_OK);
    eni_fw_observability_audit(&g_obs, "third", "s", ENI_ERR_TIMEOUT);

    if (capture_begin() != 0) { FAIL("stdout capture failed"); return; }
    eni_fw_observability_dump_audit(&g_obs, 1);
    const char *out = capture_end();
    if (!strstr(out, "last 1 entries") || !strstr(out, "third from s") || strstr(out, "second")) {
        FAIL("last_n=1 should print only the newest"); printf("    got: %s", out); return;
    }
    if (!strstr(out, eni_status_str(ENI_ERR_TIMEOUT))) { FAIL("result string missing"); return; }

    /* last_n of 0, negative, == count and > count all print everything, oldest first */
    const int ns[] = { 0, -5, 3, 100 };
    for (size_t k = 0; k < sizeof(ns) / sizeof(ns[0]); k++) {
        if (capture_begin() != 0) { FAIL("stdout capture failed"); return; }
        eni_fw_observability_dump_audit(&g_obs, ns[k]);
        out = capture_end();
        const char *a = strstr(out, "first from");
        const char *b = strstr(out, "second from");
        const char *c = strstr(out, "third from");
        if (!strstr(out, "last 3 entries") || !a || !b || !c || !(a < b && b < c)) {
            FAIL("full dump wrong"); printf("    last_n=%d got: %s", ns[k], out); return;
        }
    }
    PASS();
}

static void test_dump_audit_empty(void)
{
    TEST(dump_audit_empty);
    eni_fw_observability_init(&g_obs, false, true, false);
    if (capture_begin() != 0) { FAIL("stdout capture failed"); return; }
    eni_fw_observability_dump_audit(&g_obs, 0);
    const char *out = capture_end();
    if (out[0] != '\0') { FAIL("empty audit log should print nothing"); return; }
    PASS();
}

/* ── Error paths ── */

static void test_null_obs(void)
{
    TEST(null_obs);
    if (eni_fw_observability_init(NULL, true, true, true) != ENI_ERR_INVALID) { FAIL("init(NULL)"); return; }
    if (capture_begin() != 0) { FAIL("stdout capture failed"); return; }
    eni_fw_observability_record_event(NULL);
    eni_fw_observability_record_exec(NULL, 5);
    eni_fw_observability_record_denied(NULL);
    eni_fw_observability_record_drop(NULL);
    eni_fw_observability_audit(NULL, "a", "s", ENI_OK);
    eni_fw_observability_dump_metrics(NULL);
    eni_fw_observability_dump_audit(NULL, 3);
    const char *out = capture_end();
    if (out[0] != '\0') { FAIL("NULL obs should print nothing"); return; }
    PASS();
}

/* ── Regression: re-init clears both metrics and the audit ring ── */

static void test_reinit_resets(void)
{
    TEST(reinit_resets);
    eni_fw_observability_init(&g_obs, true, true, false);
    eni_fw_observability_record_event(&g_obs);
    eni_fw_observability_audit(&g_obs, "a", "s", ENI_OK);
    eni_fw_observability_init(&g_obs, true, true, false);
    if (g_obs.metrics.events_ingested != 0 || g_obs.audit_count != 0) { FAIL("re-init kept state"); return; }
    PASS();
}

int main(void)
{
    printf("=== ENI Framework Observability Tests ===\n\n");
    test_init();
    test_counters_when_enabled();
    test_counters_when_disabled();
    test_audit_records_entry();
    test_audit_disabled();
    test_dump_metrics_output();
    test_dump_metrics_zero_exec();
    test_audit_truncates_long_strings();
    test_audit_null_strings();
    test_audit_ring_wraps();
    test_dump_audit_last_n();
    test_dump_audit_empty();
    test_null_obs();
    test_reinit_resets();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
