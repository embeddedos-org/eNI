// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: framework/src/health.c — health monitor and watchdog

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "eni_fw/health.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* ── Scripted health check: returns a programmable status, counts calls ── */
typedef struct {
    eni_health_status_t next;
    int                 calls;
} probe_t;

static eni_health_status_t probe_check(void *ctx)
{
    probe_t *p = (probe_t *)ctx;
    p->calls++;
    return p->next;
}

/* ── Functionality ── */

static void test_init_sets_state(void)
{
    TEST(init_sets_state);
    eni_health_monitor_t hm;
    memset(&hm, 0xAB, sizeof(hm));
    if (eni_health_monitor_init(&hm, 250) != ENI_OK) { FAIL("init failed"); return; }
    if (!hm.initialized) { FAIL("not initialized"); eni_health_monitor_destroy(&hm); return; }
    if (hm.check_count != 0) { FAIL("check_count not reset"); eni_health_monitor_destroy(&hm); return; }
    if (hm.watchdog_timeout_ms != 250) { FAIL("timeout not stored"); eni_health_monitor_destroy(&hm); return; }
    eni_health_monitor_destroy(&hm);
    PASS();
}

static void test_register_and_tick_runs_check(void)
{
    TEST(register_and_tick_runs_check);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    probe_t p = { ENI_HEALTH_HEALTHY, 0 };
    if (eni_health_monitor_register(&hm, "probe", probe_check, &p, 0) != ENI_OK) {
        FAIL("register failed"); eni_health_monitor_destroy(&hm); return;
    }
    if (p.calls != 0) { FAIL("check ran during register"); eni_health_monitor_destroy(&hm); return; }
    if (eni_health_monitor_tick(&hm) != ENI_OK) { FAIL("tick failed"); eni_health_monitor_destroy(&hm); return; }
    if (p.calls != 1) { FAIL("interval 0 check should run on tick"); eni_health_monitor_destroy(&hm); return; }
    eni_health_monitor_tick(&hm);
    if (p.calls != 2) { FAIL("interval 0 check should run on every tick"); eni_health_monitor_destroy(&hm); return; }
    if (eni_health_monitor_get_status(&hm) != ENI_HEALTH_HEALTHY) {
        FAIL("status should be HEALTHY"); eni_health_monitor_destroy(&hm); return;
    }
    eni_health_monitor_destroy(&hm);
    PASS();
}

static void test_status_is_worst_of_checks(void)
{
    TEST(status_is_worst_of_checks);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    probe_t a = { ENI_HEALTH_HEALTHY, 0 };
    probe_t b = { ENI_HEALTH_HEALTHY, 0 };
    eni_health_monitor_register(&hm, "a", probe_check, &a, 0);
    eni_health_monitor_register(&hm, "b", probe_check, &b, 0);

    eni_health_monitor_tick(&hm);
    if (eni_health_monitor_get_status(&hm) != ENI_HEALTH_HEALTHY) {
        FAIL("expected HEALTHY"); eni_health_monitor_destroy(&hm); return;
    }
    b.next = ENI_HEALTH_DEGRADED;
    eni_health_monitor_tick(&hm);
    if (eni_health_monitor_get_status(&hm) != ENI_HEALTH_DEGRADED) {
        FAIL("expected DEGRADED"); eni_health_monitor_destroy(&hm); return;
    }
    a.next = ENI_HEALTH_UNHEALTHY;
    eni_health_monitor_tick(&hm);
    if (eni_health_monitor_get_status(&hm) != ENI_HEALTH_UNHEALTHY) {
        FAIL("expected UNHEALTHY"); eni_health_monitor_destroy(&hm); return;
    }
    a.next = ENI_HEALTH_HEALTHY;
    b.next = ENI_HEALTH_HEALTHY;
    eni_health_monitor_tick(&hm);
    if (eni_health_monitor_get_status(&hm) != ENI_HEALTH_HEALTHY) {
        FAIL("expected recovery to HEALTHY"); eni_health_monitor_destroy(&hm); return;
    }
    eni_health_monitor_destroy(&hm);
    PASS();
}

static void test_consecutive_failures_count_and_reset(void)
{
    TEST(consecutive_failures_count_and_reset);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    probe_t p = { ENI_HEALTH_UNHEALTHY, 0 };
    eni_health_monitor_register(&hm, "flaky", probe_check, &p, 0);

    eni_health_report_t r;
    for (int i = 1; i <= 4; i++) {
        eni_health_monitor_tick(&hm);
        eni_health_monitor_get_report(&hm, &r);
        if (r.entries[0].failures != i) {
            FAIL("failures should increment on each UNHEALTHY tick");
            eni_health_monitor_destroy(&hm); return;
        }
    }
    /* DEGRADED is not a failure: counter resets */
    p.next = ENI_HEALTH_DEGRADED;
    eni_health_monitor_tick(&hm);
    eni_health_monitor_get_report(&hm, &r);
    if (r.entries[0].failures != 0) { FAIL("DEGRADED should reset failures"); eni_health_monitor_destroy(&hm); return; }

    p.next = ENI_HEALTH_UNHEALTHY;
    eni_health_monitor_tick(&hm);
    p.next = ENI_HEALTH_HEALTHY;
    eni_health_monitor_tick(&hm);
    eni_health_monitor_get_report(&hm, &r);
    if (r.entries[0].failures != 0) { FAIL("HEALTHY should reset failures"); eni_health_monitor_destroy(&hm); return; }
    eni_health_monitor_destroy(&hm);
    PASS();
}

static void test_report_contents(void)
{
    TEST(report_contents);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    probe_t a = { ENI_HEALTH_HEALTHY, 0 };
    probe_t b = { ENI_HEALTH_DEGRADED, 0 };
    probe_t c = { ENI_HEALTH_UNHEALTHY, 0 };
    eni_health_monitor_register(&hm, "alpha", probe_check, &a, 0);
    eni_health_monitor_register(&hm, "beta", probe_check, &b, 0);
    eni_health_monitor_register(&hm, "gamma", probe_check, &c, 0);
    eni_health_monitor_tick(&hm);

    eni_health_report_t r;
    memset(&r, 0xCD, sizeof(r));
    if (eni_health_monitor_get_report(&hm, &r) != ENI_OK) { FAIL("get_report failed"); eni_health_monitor_destroy(&hm); return; }
    if (r.count != 3) { FAIL("count should be 3"); eni_health_monitor_destroy(&hm); return; }
    if (strcmp(r.entries[0].name, "alpha") != 0 || strcmp(r.entries[1].name, "beta") != 0 ||
        strcmp(r.entries[2].name, "gamma") != 0) {
        FAIL("entry names wrong or out of order"); eni_health_monitor_destroy(&hm); return;
    }
    if (r.entries[0].status != ENI_HEALTH_HEALTHY || r.entries[1].status != ENI_HEALTH_DEGRADED ||
        r.entries[2].status != ENI_HEALTH_UNHEALTHY) {
        FAIL("entry statuses wrong"); eni_health_monitor_destroy(&hm); return;
    }
    if (r.entries[2].failures != 1 || r.entries[0].failures != 0) {
        FAIL("entry failure counts wrong"); eni_health_monitor_destroy(&hm); return;
    }
    if (r.overall != ENI_HEALTH_UNHEALTHY) { FAIL("overall should be worst (UNHEALTHY)"); eni_health_monitor_destroy(&hm); return; }
    /* Unused slots are cleared, not left with caller garbage */
    if (r.entries[3].name[0] != '\0' || r.entries[3].failures != 0) {
        FAIL("unused report slot not cleared"); eni_health_monitor_destroy(&hm); return;
    }
    if (r.overall != eni_health_monitor_get_status(&hm)) {
        FAIL("report overall disagrees with get_status"); eni_health_monitor_destroy(&hm); return;
    }
    eni_health_monitor_destroy(&hm);
    PASS();
}

static void test_ctx_passed_through(void)
{
    TEST(ctx_passed_through);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    probe_t a = { ENI_HEALTH_HEALTHY, 0 };
    probe_t b = { ENI_HEALTH_HEALTHY, 0 };
    eni_health_monitor_register(&hm, "a", probe_check, &a, 0);
    eni_health_monitor_register(&hm, "b", probe_check, &b, 0);
    eni_health_monitor_tick(&hm);
    eni_health_monitor_tick(&hm);
    if (a.calls != 2 || b.calls != 2) { FAIL("each check must get its own ctx"); eni_health_monitor_destroy(&hm); return; }
    eni_health_monitor_destroy(&hm);
    PASS();
}

static void test_interval_gates_rerun(void)
{
    TEST(interval_gates_rerun);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    probe_t fast = { ENI_HEALTH_HEALTHY, 0 };
    probe_t slow = { ENI_HEALTH_HEALTHY, 0 };
    eni_health_monitor_register(&hm, "fast", probe_check, &fast, 0);
    /* One-hour interval: whether or not the first tick runs it, back-to-back
     * ticks must not run it again. */
    eni_health_monitor_register(&hm, "slow", probe_check, &slow, 3600000u);
    eni_health_monitor_tick(&hm);
    int after_first = slow.calls;
    eni_health_monitor_tick(&hm);
    eni_health_monitor_tick(&hm);
    if (fast.calls != 3) { FAIL("interval 0 check should run every tick"); eni_health_monitor_destroy(&hm); return; }
    if (after_first > 1) { FAIL("slow check ran more than once in one tick"); eni_health_monitor_destroy(&hm); return; }
    if (slow.calls != after_first) { FAIL("slow check re-ran before its interval"); eni_health_monitor_destroy(&hm); return; }
    eni_health_monitor_destroy(&hm);
    PASS();
}

static void test_watchdog_and_heartbeat(void)
{
    TEST(watchdog_and_heartbeat);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 1);
    uint64_t before = hm.last_heartbeat_ms;
    eni_platform_sleep_ms(5);
    /* Watchdog expired: tick logs a warning but must still succeed and run checks */
    probe_t p = { ENI_HEALTH_HEALTHY, 0 };
    eni_health_monitor_register(&hm, "p", probe_check, &p, 0);
    if (eni_health_monitor_tick(&hm) != ENI_OK || p.calls != 1) {
        FAIL("tick must still run checks after watchdog timeout"); eni_health_monitor_destroy(&hm); return;
    }
    eni_health_monitor_heartbeat(&hm);
    if (hm.last_heartbeat_ms <= before) {
        FAIL("heartbeat did not refresh timestamp"); eni_health_monitor_destroy(&hm); return;
    }
    eni_health_monitor_destroy(&hm);
    PASS();
}

/* ── Edge cases ── */

static void test_no_checks_is_healthy(void)
{
    TEST(no_checks_is_healthy);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    if (eni_health_monitor_tick(&hm) != ENI_OK) { FAIL("tick on empty monitor failed"); eni_health_monitor_destroy(&hm); return; }
    if (eni_health_monitor_get_status(&hm) != ENI_HEALTH_HEALTHY) { FAIL("empty monitor should be HEALTHY"); eni_health_monitor_destroy(&hm); return; }
    eni_health_report_t r;
    eni_health_monitor_get_report(&hm, &r);
    if (r.count != 0 || r.overall != ENI_HEALTH_HEALTHY) { FAIL("empty report wrong"); eni_health_monitor_destroy(&hm); return; }
    eni_health_monitor_destroy(&hm);
    PASS();
}

static void test_register_overflow(void)
{
    TEST(register_overflow);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    probe_t p = { ENI_HEALTH_HEALTHY, 0 };
    char name[16];
    for (int i = 0; i < ENI_HEALTH_MAX_CHECKS; i++) {
        snprintf(name, sizeof(name), "c%d", i);
        if (eni_health_monitor_register(&hm, name, probe_check, &p, 0) != ENI_OK) {
            FAIL("register within capacity failed"); eni_health_monitor_destroy(&hm); return;
        }
    }
    if (eni_health_monitor_register(&hm, "extra", probe_check, &p, 0) != ENI_ERR_OVERFLOW) {
        FAIL("17th register should return ENI_ERR_OVERFLOW"); eni_health_monitor_destroy(&hm); return;
    }
    if (hm.check_count != ENI_HEALTH_MAX_CHECKS) { FAIL("check_count changed on overflow"); eni_health_monitor_destroy(&hm); return; }
    eni_health_monitor_tick(&hm);
    if (p.calls != ENI_HEALTH_MAX_CHECKS) { FAIL("all registered checks should run"); eni_health_monitor_destroy(&hm); return; }
    eni_health_report_t r;
    eni_health_monitor_get_report(&hm, &r);
    if (r.count != ENI_HEALTH_MAX_CHECKS || strcmp(r.entries[ENI_HEALTH_MAX_CHECKS - 1].name, "c15") != 0) {
        FAIL("full report wrong"); eni_health_monitor_destroy(&hm); return;
    }
    eni_health_monitor_destroy(&hm);
    PASS();
}

static void test_long_name_truncated(void)
{
    TEST(long_name_truncated);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    probe_t p = { ENI_HEALTH_HEALTHY, 0 };
    const char *longname = "abcdefghijklmnopqrstuvwxyz0123456789ABCDEF"; /* 42 chars */
    if (eni_health_monitor_register(&hm, longname, probe_check, &p, 0) != ENI_OK) {
        FAIL("register long name failed"); eni_health_monitor_destroy(&hm); return;
    }
    eni_health_report_t r;
    eni_health_monitor_get_report(&hm, &r);
    if (strlen(r.entries[0].name) != sizeof(r.entries[0].name) - 1 ||
        strncmp(r.entries[0].name, longname, sizeof(r.entries[0].name) - 1) != 0) {
        FAIL("name not truncated to 31 chars + NUL"); eni_health_monitor_destroy(&hm); return;
    }
    eni_health_monitor_destroy(&hm);
    PASS();
}

/* ── Error paths ── */

static void test_null_and_uninitialized(void)
{
    TEST(null_and_uninitialized);
    probe_t p = { ENI_HEALTH_HEALTHY, 0 };
    eni_health_report_t r;
    if (eni_health_monitor_init(NULL, 0) != ENI_ERR_INVALID) { FAIL("init(NULL)"); return; }
    if (eni_health_monitor_register(NULL, "x", probe_check, &p, 0) != ENI_ERR_INVALID) { FAIL("register(NULL hm)"); return; }
    if (eni_health_monitor_tick(NULL) != ENI_ERR_INVALID) { FAIL("tick(NULL)"); return; }
    if (eni_health_monitor_get_status(NULL) != ENI_HEALTH_UNKNOWN) { FAIL("get_status(NULL)"); return; }
    if (eni_health_monitor_get_report(NULL, &r) != ENI_ERR_INVALID) { FAIL("get_report(NULL hm)"); return; }
    eni_health_monitor_heartbeat(NULL);
    eni_health_monitor_destroy(NULL);

    eni_health_monitor_t zero;
    memset(&zero, 0, sizeof(zero));
    if (eni_health_monitor_register(&zero, "x", probe_check, &p, 0) != ENI_ERR_INVALID) { FAIL("register(uninit)"); return; }
    if (eni_health_monitor_tick(&zero) != ENI_ERR_INVALID) { FAIL("tick(uninit)"); return; }
    if (eni_health_monitor_get_status(&zero) != ENI_HEALTH_UNKNOWN) { FAIL("get_status(uninit)"); return; }
    if (eni_health_monitor_get_report(&zero, &r) != ENI_ERR_INVALID) { FAIL("get_report(uninit)"); return; }
    eni_health_monitor_heartbeat(&zero);
    if (zero.last_heartbeat_ms != 0) { FAIL("heartbeat on uninit monitor wrote state"); return; }

    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    if (eni_health_monitor_register(&hm, NULL, probe_check, &p, 0) != ENI_ERR_INVALID) { FAIL("register(NULL name)"); eni_health_monitor_destroy(&hm); return; }
    if (eni_health_monitor_register(&hm, "x", NULL, &p, 0) != ENI_ERR_INVALID) { FAIL("register(NULL fn)"); eni_health_monitor_destroy(&hm); return; }
    if (hm.check_count != 0) { FAIL("invalid register changed check_count"); eni_health_monitor_destroy(&hm); return; }
    if (eni_health_monitor_get_report(&hm, NULL) != ENI_ERR_INVALID) { FAIL("get_report(NULL report)"); eni_health_monitor_destroy(&hm); return; }
    /* NULL ctx is legal: it is handed to the check unchanged */
    eni_health_monitor_destroy(&hm);
    PASS();
}

static void test_use_after_destroy_rejected(void)
{
    TEST(use_after_destroy_rejected);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    probe_t p = { ENI_HEALTH_UNHEALTHY, 0 };
    eni_health_monitor_register(&hm, "p", probe_check, &p, 0);
    eni_health_monitor_tick(&hm);
    eni_health_monitor_destroy(&hm);
    if (hm.initialized) { FAIL("destroy should clear initialized"); return; }
    if (eni_health_monitor_tick(&hm) != ENI_ERR_INVALID) { FAIL("tick after destroy"); return; }
    if (p.calls != 1) { FAIL("check ran after destroy"); return; }
    if (eni_health_monitor_get_status(&hm) != ENI_HEALTH_UNKNOWN) { FAIL("get_status after destroy"); return; }
    if (eni_health_monitor_register(&hm, "q", probe_check, &p, 0) != ENI_ERR_INVALID) { FAIL("register after destroy"); return; }
    eni_health_monitor_destroy(&hm); /* double destroy is a no-op */
    PASS();
}

/* ── Regression: re-init wipes previous registrations ── */

static void test_reinit_clears_checks(void)
{
    TEST(reinit_clears_checks);
    eni_health_monitor_t hm;
    eni_health_monitor_init(&hm, 0);
    probe_t p = { ENI_HEALTH_UNHEALTHY, 0 };
    eni_health_monitor_register(&hm, "p", probe_check, &p, 0);
    eni_health_monitor_tick(&hm);
    eni_health_monitor_destroy(&hm);
    eni_health_monitor_init(&hm, 0);
    if (hm.check_count != 0) { FAIL("re-init kept old checks"); eni_health_monitor_destroy(&hm); return; }
    eni_health_monitor_tick(&hm);
    if (p.calls != 1) { FAIL("old check ran after re-init"); eni_health_monitor_destroy(&hm); return; }
    if (eni_health_monitor_get_status(&hm) != ENI_HEALTH_HEALTHY) { FAIL("re-init status not HEALTHY"); eni_health_monitor_destroy(&hm); return; }
    eni_health_monitor_destroy(&hm);
    PASS();
}

int main(void)
{
    printf("=== ENI Framework Health Monitor Tests ===\n\n");
    test_init_sets_state();
    test_register_and_tick_runs_check();
    test_status_is_worst_of_checks();
    test_consecutive_failures_count_and_reset();
    test_report_contents();
    test_ctx_passed_through();
    test_interval_gates_rerun();
    test_watchdog_and_heartbeat();
    test_no_checks_is_healthy();
    test_register_overflow();
    test_long_name_truncated();
    test_null_and_uninitialized();
    test_use_after_destroy_rejected();
    test_reinit_clears_checks();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
