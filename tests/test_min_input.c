// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/**
 * @file test_min_input.c
 * @brief Unit and integration tests for the ENI-Min input stage
 *        (min/src/input.c).
 *
 * A scripted provider (owned by this file, state kept in file scope because
 * eni_min_input_init() clears the provider context) drives each branch; the
 * built-in simulator provider covers the real provider integration.
 */
#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "eni_min/input.h"
#include "eni_min/filter.h"
#ifdef ENI_TEST_HAS_SIMULATOR
#include "simulator.h"
#endif

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_fail++; \
        return; \
    } \
} while (0)

#define RUN(fn) do { \
    int fails_before_ = g_fail; \
    fn(); \
    if (g_fail == fails_before_) { g_pass++; printf("[PASS] %s\n", #fn); } \
} while (0)

/* ---- Scripted provider ------------------------------------------------- */

typedef struct {
    eni_status_t init_status;
    eni_status_t start_status;
    eni_status_t stop_status;
    eni_status_t poll_status;
    int          init_calls;
    int          start_calls;
    int          stop_calls;
    int          poll_calls;
    int          shutdown_calls;
    const void  *last_config;
    void        *ctx_seen_at_init;
} script_t;

static script_t g_script;

static void script_reset(void)
{
    memset(&g_script, 0, sizeof(g_script));
}

static eni_status_t script_init(eni_provider_t *prov, const void *config)
{
    g_script.init_calls++;
    g_script.last_config = config;
    g_script.ctx_seen_at_init = prov->ctx;
    return g_script.init_status;
}

static eni_status_t script_start(eni_provider_t *prov)
{
    (void)prov;
    g_script.start_calls++;
    return g_script.start_status;
}

static eni_status_t script_stop(eni_provider_t *prov)
{
    (void)prov;
    g_script.stop_calls++;
    return g_script.stop_status;
}

static eni_status_t script_poll(eni_provider_t *prov, eni_event_t *ev)
{
    (void)prov;
    g_script.poll_calls++;
    if (g_script.poll_status != ENI_OK) return g_script.poll_status;
    eni_status_t st = eni_event_init(ev, ENI_EVENT_INTENT, "script");
    if (st != ENI_OK) return st;
    char name[ENI_EVENT_INTENT_MAX];
    snprintf(name, sizeof(name), "intent_%d", g_script.poll_calls);
    return eni_event_set_intent(ev, name, 0.9f);
}

static void script_shutdown(eni_provider_t *prov)
{
    (void)prov;
    g_script.shutdown_calls++;
}

static const eni_provider_ops_t script_ops = {
    .name     = "script",
    .init     = script_init,
    .poll     = script_poll,
    .start    = script_start,
    .stop     = script_stop,
    .shutdown = script_shutdown,
};

/* Provider with no hooks at all. */
static const eni_provider_ops_t bare_ops = {
    .name     = "bare",
    .init     = NULL,
    .poll     = NULL,
    .start    = NULL,
    .stop     = NULL,
    .shutdown = NULL,
};

/* ---- Init ------------------------------------------------------------- */

static void test_init_null_args(void)
{
    eni_min_input_t in;
    script_reset();
    CHECK(eni_min_input_init(NULL, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_ERR_INVALID);
    CHECK(eni_min_input_init(&in, NULL, "p", ENI_TRANSPORT_TCP) == ENI_ERR_INVALID);
    CHECK(eni_min_input_init(&in, &script_ops, NULL, ENI_TRANSPORT_TCP) == ENI_ERR_INVALID);
    CHECK(g_script.init_calls == 0);
}

static void test_init_sets_fields(void)
{
    eni_min_input_t in;
    memset(&in, 0xA5, sizeof(in));
    script_reset();

    CHECK(eni_min_input_init(&in, &script_ops, "headset", ENI_TRANSPORT_MQTT) == ENI_OK);
    CHECK(g_script.init_calls == 1);
    CHECK(g_script.last_config == NULL);   /* input passes no provider config */
    CHECK(g_script.ctx_seen_at_init == NULL); /* the struct is cleared first */
    CHECK(in.transport == ENI_TRANSPORT_MQTT);
    CHECK(in.connected == false);
    CHECK(in.provider.running == false);
    CHECK(in.provider.ops == &script_ops);
    CHECK(strcmp(in.provider.name, "headset") == 0);
    eni_min_input_shutdown(&in);
}

static void test_init_truncates_long_provider_name(void)
{
    eni_min_input_t in;
    char longname[ENI_PROVIDER_NAME_MAX + 16];
    memset(longname, 'p', sizeof(longname) - 1);
    longname[sizeof(longname) - 1] = '\0';
    script_reset();

    CHECK(eni_min_input_init(&in, &script_ops, longname, ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(strlen(in.provider.name) == ENI_PROVIDER_NAME_MAX - 1);
    eni_min_input_shutdown(&in);
}

static void test_init_provider_failure_propagated(void)
{
    eni_min_input_t in;
    script_reset();
    g_script.init_status = ENI_ERR_NOMEM;
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_ERR_NOMEM);
    CHECK(in.connected == false);
}

/* ---- Connect ---------------------------------------------------------- */

static void test_connect_null(void)
{
    CHECK(eni_min_input_connect(NULL) == ENI_ERR_INVALID);
}

static void test_connect_ok(void)
{
    eni_min_input_t in;
    script_reset();
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    CHECK(in.connected == true);
    CHECK(in.provider.running == true);
    CHECK(g_script.start_calls == 1);

    /* A second connect is a no-op at the provider level. */
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    CHECK(g_script.start_calls == 1);
    CHECK(in.connected == true);
    eni_min_input_shutdown(&in);
}

static void test_connect_failure_stays_disconnected(void)
{
    eni_min_input_t in;
    eni_event_t ev;
    script_reset();
    g_script.start_status = ENI_ERR_IO;
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_connect(&in) == ENI_ERR_IO);
    CHECK(in.connected == false);
    CHECK(eni_min_input_poll(&in, &ev) == ENI_ERR_RUNTIME);
    CHECK(g_script.poll_calls == 0);

    /* Retry once the provider can start. */
    g_script.start_status = ENI_OK;
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    CHECK(in.connected == true);
    eni_min_input_shutdown(&in);
}

/* ---- Poll ------------------------------------------------------------- */

static void test_poll_null_args(void)
{
    eni_min_input_t in;
    eni_event_t ev;
    script_reset();
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    CHECK(eni_min_input_poll(NULL, &ev) == ENI_ERR_INVALID);
    CHECK(eni_min_input_poll(&in, NULL) == ENI_ERR_INVALID);
    CHECK(g_script.poll_calls == 0);
    eni_min_input_shutdown(&in);
}

static void test_poll_before_connect_is_runtime_error(void)
{
    eni_min_input_t in;
    eni_event_t ev;
    script_reset();
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_poll(&in, &ev) == ENI_ERR_RUNTIME);
    CHECK(g_script.poll_calls == 0);
    eni_min_input_shutdown(&in);
}

static void test_poll_returns_provider_events_in_order(void)
{
    eni_min_input_t in;
    eni_event_t ev;
    script_reset();
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_connect(&in) == ENI_OK);

    CHECK(eni_min_input_poll(&in, &ev) == ENI_OK);
    CHECK(ev.type == ENI_EVENT_INTENT);
    CHECK(strcmp(ev.source, "script") == 0);
    CHECK(strcmp(ev.payload.intent.name, "intent_1") == 0);
    CHECK(eni_min_input_poll(&in, &ev) == ENI_OK);
    CHECK(strcmp(ev.payload.intent.name, "intent_2") == 0);
    CHECK(g_script.poll_calls == 2);
    eni_min_input_shutdown(&in);
}

static void test_poll_provider_error_propagated(void)
{
    eni_min_input_t in;
    eni_event_t ev;
    script_reset();
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    g_script.poll_status = ENI_ERR_TIMEOUT;
    CHECK(eni_min_input_poll(&in, &ev) == ENI_ERR_TIMEOUT);
    CHECK(in.connected == true); /* a poll error does not disconnect */
    eni_min_input_shutdown(&in);
}

static void test_poll_provider_without_poll_hook(void)
{
    eni_min_input_t in;
    eni_event_t ev;
    CHECK(eni_min_input_init(&in, &bare_ops, "bare", ENI_TRANSPORT_SHARED_MEM) == ENI_OK);
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    CHECK(in.connected == true);
    CHECK(eni_min_input_poll(&in, &ev) == ENI_ERR_UNSUPPORTED);
    CHECK(eni_min_input_disconnect(&in) == ENI_OK);
    eni_min_input_shutdown(&in);
}

/* ---- Disconnect ------------------------------------------------------- */

static void test_disconnect_null(void)
{
    CHECK(eni_min_input_disconnect(NULL) == ENI_ERR_INVALID);
}

static void test_disconnect_stops_and_blocks_poll(void)
{
    eni_min_input_t in;
    eni_event_t ev;
    script_reset();
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    CHECK(eni_min_input_disconnect(&in) == ENI_OK);
    CHECK(in.connected == false);
    CHECK(in.provider.running == false);
    CHECK(g_script.stop_calls == 1);
    CHECK(eni_min_input_poll(&in, &ev) == ENI_ERR_RUNTIME);
    CHECK(g_script.poll_calls == 0);

    /* Disconnecting again does not stop the provider a second time. */
    CHECK(eni_min_input_disconnect(&in) == ENI_OK);
    CHECK(g_script.stop_calls == 1);

    /* Reconnect works after a disconnect. */
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    CHECK(g_script.start_calls == 2);
    CHECK(eni_min_input_poll(&in, &ev) == ENI_OK);
    eni_min_input_shutdown(&in);
}

static void test_disconnect_never_connected(void)
{
    eni_min_input_t in;
    script_reset();
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_disconnect(&in) == ENI_OK);
    CHECK(g_script.stop_calls == 0);
    CHECK(in.connected == false);
    eni_min_input_shutdown(&in);
}

static void test_disconnect_stop_failure_still_disconnects(void)
{
    eni_min_input_t in;
    eni_event_t ev;
    script_reset();
    g_script.stop_status = ENI_ERR_IO;
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    CHECK(eni_min_input_disconnect(&in) == ENI_ERR_IO);
    CHECK(in.connected == false);
    CHECK(eni_min_input_poll(&in, &ev) == ENI_ERR_RUNTIME);
    eni_min_input_shutdown(&in);
}

/* ---- Shutdown --------------------------------------------------------- */

static void test_shutdown_null(void)
{
    eni_min_input_shutdown(NULL); /* must not crash */
    CHECK(1);
}

static void test_shutdown_connected_stops_then_shuts_down(void)
{
    eni_min_input_t in;
    script_reset();
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    eni_min_input_shutdown(&in);
    CHECK(g_script.stop_calls == 1);
    CHECK(g_script.shutdown_calls == 1);
    CHECK(in.connected == false);
    CHECK(in.provider.running == false);
}

static void test_shutdown_not_connected(void)
{
    eni_min_input_t in;
    script_reset();
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    eni_min_input_shutdown(&in);
    CHECK(g_script.stop_calls == 0);
    CHECK(g_script.shutdown_calls == 1);
}

static void test_shutdown_after_disconnect(void)
{
    eni_min_input_t in;
    script_reset();
    CHECK(eni_min_input_init(&in, &script_ops, "p", ENI_TRANSPORT_TCP) == ENI_OK);
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    CHECK(eni_min_input_disconnect(&in) == ENI_OK);
    eni_min_input_shutdown(&in);
    CHECK(g_script.stop_calls == 1);
    CHECK(g_script.shutdown_calls == 1);
}

/* ---- Integration ------------------------------------------------------ */

#ifdef ENI_TEST_HAS_SIMULATOR
static void test_simulator_provider_through_input_and_filter(void)
{
    eni_min_input_t in;
    eni_min_filter_t filter;
    eni_event_t ev;

    /* eni_min_input_init() passes no provider config: the simulator uses
     * its default interval. */
    CHECK(eni_min_input_init(&in, &eni_provider_simulator_ops, "sim",
                             ENI_TRANSPORT_UNIX_SOCKET) == ENI_OK);
    CHECK(in.provider.ctx != NULL); /* the simulator allocates its own ctx */
    CHECK(eni_min_input_poll(&in, &ev) == ENI_ERR_RUNTIME);
    CHECK(eni_min_input_connect(&in) == ENI_OK);
    CHECK(eni_min_filter_init(&filter, 0.5f, 0) == ENI_OK);

    /* The simulator emits an intent on every third poll. */
    int intents = 0;
    for (int i = 1; i <= 9; i++) {
        eni_status_t st = eni_min_input_poll(&in, &ev);
        if (i % 3 != 0) {
            CHECK(st == ENI_ERR_TIMEOUT);
            continue;
        }
        CHECK(st == ENI_OK);
        CHECK(ev.type == ENI_EVENT_INTENT);
        CHECK(strcmp(ev.source, "simulator") == 0);
        CHECK(ev.payload.intent.name[0] != '\0');
        CHECK(ev.payload.intent.confidence >= 0.75f);
        CHECK(ev.payload.intent.confidence <= 1.0f);
        CHECK(eni_min_filter_accept(&filter, &ev) == true);
        intents++;
    }
    CHECK(intents == 3);

    CHECK(eni_min_input_disconnect(&in) == ENI_OK);
    CHECK(eni_min_input_poll(&in, &ev) == ENI_ERR_RUNTIME);
    eni_min_input_shutdown(&in);
    CHECK(in.provider.ctx == NULL); /* simulator shutdown freed it */
}
#endif

int main(void)
{
    printf("=== ENI-Min Input Tests ===\n");

    RUN(test_init_null_args);
    RUN(test_init_sets_fields);
    RUN(test_init_truncates_long_provider_name);
    RUN(test_init_provider_failure_propagated);
    RUN(test_connect_null);
    RUN(test_connect_ok);
    RUN(test_connect_failure_stays_disconnected);
    RUN(test_poll_null_args);
    RUN(test_poll_before_connect_is_runtime_error);
    RUN(test_poll_returns_provider_events_in_order);
    RUN(test_poll_provider_error_propagated);
    RUN(test_poll_provider_without_poll_hook);
    RUN(test_disconnect_null);
    RUN(test_disconnect_stops_and_blocks_poll);
    RUN(test_disconnect_never_connected);
    RUN(test_disconnect_stop_failure_still_disconnects);
    RUN(test_shutdown_null);
    RUN(test_shutdown_connected_stops_then_shuts_down);
    RUN(test_shutdown_not_connected);
    RUN(test_shutdown_after_disconnect);
#ifdef ENI_TEST_HAS_SIMULATOR
    RUN(test_simulator_provider_through_input_and_filter);
#endif

    printf("\n=== %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
