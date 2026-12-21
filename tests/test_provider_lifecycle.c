// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Provider lifecycle tests using mock provider

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include "eni/provider_contract.h"
#include "mocks/mock_provider.h"
#include "simulator.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

static void test_provider_init_basic(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    prov.ctx = &ctx;
    eni_status_t rc = eni_provider_init(&prov, &mock_provider_ops, "test0", NULL);
    assert(rc == ENI_OK);
    assert(strcmp(prov.name, "test0") == 0);
    assert(prov.ops == &mock_provider_ops);
    assert(ctx.init_called == 1);
    eni_provider_shutdown(&prov);
    assert(ctx.shutdown_called == 1);
    PASS("provider_init_basic");
}

static void test_provider_start_stop(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    prov.ctx = &ctx;
    eni_provider_init(&prov, &mock_provider_ops, "test1", NULL);
    assert(eni_provider_start(&prov) == ENI_OK);
    assert(ctx.start_called == 1);
    assert(prov.running == true);
    assert(eni_provider_stop(&prov) == ENI_OK);
    assert(ctx.stop_called == 1);
    assert(prov.running == false);
    eni_provider_shutdown(&prov);
    PASS("provider_start_stop");
}

static void test_provider_poll_events(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    ctx.events_to_generate = 3;
    prov.ctx = &ctx;
    eni_provider_init(&prov, &mock_provider_ops, "test2", NULL);
    eni_provider_start(&prov);

    for (int i = 0; i < 3; i++) {
        eni_event_t ev;
        eni_status_t rc = eni_provider_poll(&prov, &ev);
        assert(rc == ENI_OK);
        assert(ev.type == ENI_EVENT_INTENT);
        assert(ev.id == (uint32_t)i);
    }
    eni_event_t ev;
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_NOT_FOUND);
    assert(ctx.poll_count == 4);

    eni_provider_stop(&prov);
    eni_provider_shutdown(&prov);
    PASS("provider_poll_events");
}

static void test_provider_enqueued_events(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    prov.ctx = &ctx;

    eni_event_t custom_ev;
    memset(&custom_ev, 0, sizeof(custom_ev));
    custom_ev.type = ENI_EVENT_FEATURES;
    custom_ev.id = 42;
    strncpy(custom_ev.source, "custom", ENI_EVENT_SOURCE_MAX - 1);
    mock_provider_enqueue_event(&ctx, &custom_ev);

    eni_provider_init(&prov, &mock_provider_ops, "test3", NULL);
    eni_provider_start(&prov);

    eni_event_t ev;
    assert(eni_provider_poll(&prov, &ev) == ENI_OK);
    assert(ev.type == ENI_EVENT_FEATURES);
    assert(ev.id == 42);
    assert(strcmp(ev.source, "custom") == 0);

    eni_provider_stop(&prov);
    eni_provider_shutdown(&prov);
    PASS("provider_enqueued_events");
}

static void test_provider_init_failure(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    ctx.fail_on_init = 1;
    prov.ctx = &ctx;
    eni_status_t rc = eni_provider_init(&prov, &mock_provider_ops, "fail0", NULL);
    assert(rc == ENI_ERR_RUNTIME);
    PASS("provider_init_failure");
}

static void test_provider_start_failure(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    prov.ctx = &ctx;
    eni_provider_init(&prov, &mock_provider_ops, "fail1", NULL);
    ctx.fail_on_start = 1;
    eni_status_t rc = eni_provider_start(&prov);
    assert(rc == ENI_ERR_RUNTIME);
    assert(prov.running == false);
    eni_provider_shutdown(&prov);
    PASS("provider_start_failure");
}

static void test_provider_poll_failure(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    prov.ctx = &ctx;
    eni_provider_init(&prov, &mock_provider_ops, "fail2", NULL);
    eni_provider_start(&prov);
    ctx.fail_on_poll = 1;
    eni_event_t ev;
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME);
    eni_provider_stop(&prov);
    eni_provider_shutdown(&prov);
    PASS("provider_poll_failure");
}

static void test_provider_failing_ops(void) {
    eni_provider_t prov;
    eni_status_t rc = eni_provider_init(&prov, &mock_provider_failing_ops, "always_fail", NULL);
    assert(rc == ENI_ERR_RUNTIME);
    PASS("provider_failing_ops");
}

static void test_provider_multiple_start_stop(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    prov.ctx = &ctx;
    eni_provider_init(&prov, &mock_provider_ops, "multi", NULL);
    for (int i = 0; i < 5; i++) {
        assert(eni_provider_start(&prov) == ENI_OK);
        assert(prov.running == true);
        assert(eni_provider_stop(&prov) == ENI_OK);
        assert(prov.running == false);
    }
    assert(ctx.start_called == 5);
    assert(ctx.stop_called == 5);
    eni_provider_shutdown(&prov);
    PASS("provider_multiple_start_stop");
}

static void test_provider_name_truncation(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    prov.ctx = &ctx;
    char long_name[128];
    memset(long_name, 'A', sizeof(long_name) - 1);
    long_name[127] = '\0';
    eni_provider_init(&prov, &mock_provider_ops, long_name, NULL);
    assert(strlen(prov.name) < ENI_PROVIDER_NAME_MAX);
    eni_provider_shutdown(&prov);
    PASS("provider_name_truncation");
}

static void test_provider_ctx_reset(void) {
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    ctx.init_called = 5;
    ctx.poll_count = 10;
    ctx.events_generated = 3;
    mock_provider_ctx_reset(&ctx);
    assert(ctx.init_called == 0);
    assert(ctx.poll_count == 0);
    assert(ctx.events_generated == 0);
    PASS("provider_ctx_reset");
}

/* ---- provider.c contract: optional hooks, idempotence, error paths ---- */

static int g_hook_start, g_hook_stop, g_hook_shutdown;
static eni_status_t g_stop_rc;

static eni_status_t hook_start(eni_provider_t *prov) { (void)prov; g_hook_start++; return ENI_OK; }
static eni_status_t hook_stop(eni_provider_t *prov) { (void)prov; g_hook_stop++; return g_stop_rc; }
static void hook_shutdown(eni_provider_t *prov) { (void)prov; g_hook_shutdown++; }

static void reset_hooks(void) {
    g_hook_start = g_hook_stop = g_hook_shutdown = 0;
    g_stop_rc = ENI_OK;
}

static void test_provider_null_args(void) {
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    eni_event_t ev;
    assert(eni_provider_init(NULL, &mock_provider_ops, "x", NULL) == ENI_ERR_INVALID);
    assert(eni_provider_init(&prov, NULL, "x", NULL) == ENI_ERR_INVALID);
    assert(eni_provider_init(&prov, &mock_provider_ops, NULL, NULL) == ENI_ERR_INVALID);
    assert(eni_provider_start(NULL) == ENI_ERR_INVALID);
    assert(eni_provider_start(&prov) == ENI_ERR_INVALID);   /* no ops */
    assert(eni_provider_stop(NULL) == ENI_ERR_INVALID);
    assert(eni_provider_stop(&prov) == ENI_ERR_INVALID);    /* no ops */
    assert(eni_provider_poll(NULL, &ev) == ENI_ERR_INVALID);
    assert(eni_provider_poll(&prov, NULL) == ENI_ERR_INVALID);
    eni_provider_shutdown(NULL);
    eni_provider_shutdown(&prov);                           /* no ops: no-op */
    PASS("provider_null_args");
}

static void test_provider_no_hooks(void) {
    /* every hook optional: lifecycle still works, poll is unsupported */
    static const eni_provider_ops_t bare = { .name = "bare" };
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    eni_event_t ev;
    assert(eni_provider_init(&prov, &bare, "bare0", NULL) == ENI_OK);
    assert(prov.running == false);
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME); /* not started */
    assert(eni_provider_start(&prov) == ENI_OK);
    assert(prov.running == true);
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_UNSUPPORTED);
    assert(eni_provider_stop(&prov) == ENI_OK);
    assert(prov.running == false);
    eni_provider_shutdown(&prov);
    PASS("provider_no_hooks");
}

static void test_provider_start_stop_idempotent(void) {
    static const eni_provider_ops_t ops = {
        .name = "hooks", .start = hook_start, .stop = hook_stop, .shutdown = hook_shutdown,
    };
    reset_hooks();
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    assert(eni_provider_init(&prov, &ops, "idem", NULL) == ENI_OK);
    assert(eni_provider_stop(&prov) == ENI_OK);       /* not running */
    assert(g_hook_stop == 0);
    assert(eni_provider_start(&prov) == ENI_OK);
    assert(eni_provider_start(&prov) == ENI_OK);      /* already running */
    assert(g_hook_start == 1);
    assert(eni_provider_stop(&prov) == ENI_OK);
    assert(eni_provider_stop(&prov) == ENI_OK);
    assert(g_hook_stop == 1);
    eni_provider_shutdown(&prov);
    assert(g_hook_stop == 1);                         /* not stopped again */
    assert(g_hook_shutdown == 1);
    PASS("provider_start_stop_idempotent");
}

static void test_provider_shutdown_stops_running(void) {
    static const eni_provider_ops_t ops = {
        .name = "hooks", .start = hook_start, .stop = hook_stop, .shutdown = hook_shutdown,
    };
    reset_hooks();
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    eni_provider_init(&prov, &ops, "running", NULL);
    eni_provider_start(&prov);
    eni_provider_shutdown(&prov);
    assert(g_hook_stop == 1);
    assert(g_hook_shutdown == 1);
    assert(prov.running == false);
    PASS("provider_shutdown_stops_running");
}

static void test_provider_stop_error_still_stops(void) {
    /* a failing stop hook is reported, but the provider is not left running */
    static const eni_provider_ops_t ops = {
        .name = "hooks", .start = hook_start, .stop = hook_stop, .shutdown = hook_shutdown,
    };
    reset_hooks();
    g_stop_rc = ENI_ERR_IO;
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    eni_provider_init(&prov, &ops, "stoperr", NULL);
    eni_provider_start(&prov);
    assert(eni_provider_stop(&prov) == ENI_ERR_IO);
    assert(prov.running == false);
    eni_event_t ev;
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME);
    eni_provider_shutdown(&prov);
    PASS("provider_stop_error_still_stops");
}

static void test_provider_poll_requires_running(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    ctx.events_to_generate = 5;
    prov.ctx = &ctx;
    eni_provider_init(&prov, &mock_provider_ops, "gate", NULL);
    eni_event_t ev;
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME);
    assert(ctx.poll_count == 0);
    eni_provider_start(&prov);
    assert(eni_provider_poll(&prov, &ev) == ENI_OK);
    eni_provider_stop(&prov);
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME);
    assert(ctx.poll_count == 1);
    eni_provider_shutdown(&prov);
    PASS("provider_poll_requires_running");
}

static void test_provider_init_resets_state_keeps_ctx(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    mock_provider_ctx_init(&ctx);
    memset(&prov, 0x5A, sizeof(prov));
    prov.ctx = &ctx;
    assert(eni_provider_init(&prov, &mock_provider_ops, "keep", NULL) == ENI_OK);
    assert(prov.ctx == &ctx);
    assert(prov.running == false);
    assert(prov.transport == 0);
    assert(strcmp(prov.name, "keep") == 0);
    PASS("provider_init_resets_state_keeps_ctx");
}

static void test_provider_name_boundary(void) {
    eni_provider_t prov;
    mock_provider_ctx_t ctx;
    char name[ENI_PROVIDER_NAME_MAX + 1];

    /* 63 characters fit exactly */
    memset(name, 'b', ENI_PROVIDER_NAME_MAX - 1);
    name[ENI_PROVIDER_NAME_MAX - 1] = '\0';
    mock_provider_ctx_init(&ctx);
    prov.ctx = &ctx;
    eni_provider_init(&prov, &mock_provider_ops, name, NULL);
    assert(strcmp(prov.name, name) == 0);

    /* 64 characters lose the last one and stay terminated */
    memset(name, 'c', ENI_PROVIDER_NAME_MAX);
    name[ENI_PROVIDER_NAME_MAX] = '\0';
    eni_provider_init(&prov, &mock_provider_ops, name, NULL);
    assert(strlen(prov.name) == ENI_PROVIDER_NAME_MAX - 1);
    assert(strncmp(prov.name, name, ENI_PROVIDER_NAME_MAX - 1) == 0);

    /* empty name is accepted */
    eni_provider_init(&prov, &mock_provider_ops, "", NULL);
    assert(prov.name[0] == '\0');
    PASS("provider_name_boundary");
}

/* ---- simulator provider ---- */

static const char *k_sim_intents[] = {
    "move_left", "move_right", "select", "scroll_up",
    "scroll_down", "activate", "deactivate",
};

static void test_simulator_ops_table(void) {
    assert(strcmp(eni_provider_simulator_ops.name, "simulator") == 0);
    assert(eni_provider_simulator_ops.init != NULL);
    assert(eni_provider_simulator_ops.poll != NULL);
    assert(eni_provider_simulator_ops.start != NULL);
    assert(eni_provider_simulator_ops.stop != NULL);
    assert(eni_provider_simulator_ops.shutdown != NULL);
    PASS("simulator_ops_table");
}

static void test_simulator_event_sequence(void) {
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    eni_simulator_config_t cfg = { .event_interval_ms = 10, .tick_count = 0 };
    assert(eni_provider_init(&prov, &eni_provider_simulator_ops, "sim", &cfg) == ENI_OK);
    assert(prov.ctx != NULL);
    assert(eni_provider_start(&prov) == ENI_OK);

    /* An intent every third poll; intents cycle through the 7 names and
     * confidence steps 0.75, 0.76, ... wrapping every 25 events. */
    uint32_t last_id = 0;
    for (int n = 0; n < 30; n++) {
        eni_event_t ev;
        assert(eni_provider_poll(&prov, &ev) == ENI_ERR_TIMEOUT);
        assert(eni_provider_poll(&prov, &ev) == ENI_ERR_TIMEOUT);
        memset(&ev, 0, sizeof(ev));
        assert(eni_provider_poll(&prov, &ev) == ENI_OK);
        assert(ev.type == ENI_EVENT_INTENT);
        assert(strcmp(ev.source, "simulator") == 0);
        assert(strcmp(ev.payload.intent.name, k_sim_intents[n % 7]) == 0);
        float want = 0.75f + (float)(n % 25) / 100.0f;
        assert(fabsf(ev.payload.intent.confidence - want) < 1e-6f);
        assert(ev.payload.intent.confidence >= 0.75f && ev.payload.intent.confidence <= 1.0f);
        assert(ev.id > last_id);
        last_id = ev.id;
    }
    eni_provider_stop(&prov);
    eni_provider_shutdown(&prov);
    PASS("simulator_event_sequence");
}

static void test_simulator_null_config(void) {
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    assert(eni_provider_init(&prov, &eni_provider_simulator_ops, "sim", NULL) == ENI_OK);
    assert(prov.ctx != NULL);
    eni_provider_start(&prov);
    eni_event_t ev;
    eni_provider_poll(&prov, &ev);
    eni_provider_poll(&prov, &ev);
    assert(eni_provider_poll(&prov, &ev) == ENI_OK);
    assert(strcmp(ev.payload.intent.name, "move_left") == 0);
    eni_provider_shutdown(&prov);
    PASS("simulator_null_config");
}

static void test_simulator_instances_independent(void) {
    eni_provider_t a, b;
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    eni_provider_init(&a, &eni_provider_simulator_ops, "simA", NULL);
    eni_provider_init(&b, &eni_provider_simulator_ops, "simB", NULL);
    assert(a.ctx != b.ctx);
    eni_provider_start(&a);
    eni_provider_start(&b);
    eni_event_t ev;
    for (int i = 0; i < 6; i++) eni_provider_poll(&a, &ev);   /* a: 2 events */
    assert(strcmp(ev.payload.intent.name, "move_right") == 0);
    eni_provider_poll(&b, &ev);
    eni_provider_poll(&b, &ev);
    assert(eni_provider_poll(&b, &ev) == ENI_OK);               /* b: first event */
    assert(strcmp(ev.payload.intent.name, "move_left") == 0);
    eni_provider_shutdown(&a);
    eni_provider_shutdown(&b);
    PASS("simulator_instances_independent");
}

static void test_simulator_poll_before_start_and_after_shutdown(void) {
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    eni_provider_init(&prov, &eni_provider_simulator_ops, "sim", NULL);
    eni_event_t ev;
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME);  /* not started */
    eni_provider_start(&prov);
    eni_provider_shutdown(&prov);
    assert(prov.ctx == NULL);                                   /* freed and cleared */
    assert(prov.running == false);
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME);

    /* restarting a shut-down simulator must not touch the freed context */
    assert(eni_provider_start(&prov) == ENI_OK);
    assert(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME);
    eni_provider_stop(&prov);
    eni_provider_shutdown(&prov);                               /* second shutdown safe */
    PASS("simulator_poll_before_start_and_after_shutdown");
}

static void test_simulator_poll_direct_null(void) {
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    eni_event_t ev;
    assert(eni_provider_simulator_ops.poll(NULL, &ev) == ENI_ERR_INVALID);
    assert(eni_provider_simulator_ops.poll(&prov, NULL) == ENI_ERR_INVALID);
    assert(eni_provider_simulator_ops.poll(&prov, &ev) == ENI_ERR_RUNTIME); /* no ctx */
    eni_provider_simulator_ops.shutdown(&prov);                             /* no ctx */
    PASS("simulator_poll_direct_null");
}

int main(void) {
    printf("=== ENI Provider Lifecycle Tests ===\n");
    test_provider_init_basic();
    test_provider_start_stop();
    test_provider_poll_events();
    test_provider_enqueued_events();
    test_provider_init_failure();
    test_provider_start_failure();
    test_provider_poll_failure();
    test_provider_failing_ops();
    test_provider_multiple_start_stop();
    test_provider_name_truncation();
    test_provider_ctx_reset();
    test_provider_null_args();
    test_provider_no_hooks();
    test_provider_start_stop_idempotent();
    test_provider_shutdown_stops_running();
    test_provider_stop_error_still_stops();
    test_provider_poll_requires_running();
    test_provider_init_resets_state_keeps_ctx();
    test_provider_name_boundary();
    test_simulator_ops_table();
    test_simulator_event_sequence();
    test_simulator_null_config();
    test_simulator_instances_independent();
    test_simulator_poll_before_start_and_after_shutdown();
    test_simulator_poll_direct_null();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
