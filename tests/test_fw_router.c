// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: framework/src/router.c — rule table, capacity, classification
// order, default priority and argument checks.
//
// test_framework.c already checks that one CONTROL rule classifies a
// CONTROL event as CRITICAL; everything else here is new.

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "eni_fw/router.h"
#include "eni_fw/stream_bus.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            tests_failed++;                                             \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            return;                                                     \
        }                                                               \
    } while (0)

static eni_route_priority_t classify_type(const eni_fw_router_t *r, eni_event_type_t type)
{
    eni_event_t ev;
    eni_event_init(&ev, type, "test");
    return eni_fw_router_classify(r, &ev);
}

static void test_init_clears_router(void)
{
    TEST(init_clears_router);
    eni_fw_router_t r;
    memset(&r, 0x5a, sizeof(r));
    CHECK(eni_fw_router_init(&r) == ENI_OK);
    CHECK(r.count == 0);
    CHECK(r.rules[0].type_filter == 0 && r.rules[0].max_latency_ms == 0 && !r.rules[0].local_only);
    CHECK(r.rules[ENI_FW_MAX_ROUTES - 1].priority == 0);
    CHECK(eni_fw_router_init(NULL) == ENI_ERR_INVALID);
    PASS();
}

static void test_add_rule_stores_fields(void)
{
    TEST(add_rule_stores_fields);
    eni_fw_router_t r;
    CHECK(eni_fw_router_init(&r) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_FEEDBACK, ENI_ROUTE_CRITICAL, 5, true) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_RAW, ENI_ROUTE_LOW, 0xFFFFFFFFu, false) == ENI_OK);
    CHECK(r.count == 2);
    CHECK(r.rules[0].type_filter == ENI_EVENT_FEEDBACK);
    CHECK(r.rules[0].priority == ENI_ROUTE_CRITICAL);
    CHECK(r.rules[0].max_latency_ms == 5);
    CHECK(r.rules[0].local_only);
    CHECK(r.rules[1].type_filter == ENI_EVENT_RAW);
    CHECK(r.rules[1].priority == ENI_ROUTE_LOW);
    CHECK(r.rules[1].max_latency_ms == 0xFFFFFFFFu);
    CHECK(!r.rules[1].local_only);
    PASS();
}

static void test_add_rule_errors(void)
{
    TEST(add_rule_errors);
    CHECK(eni_fw_router_add_rule(NULL, ENI_EVENT_INTENT, ENI_ROUTE_LOW, 0, false) == ENI_ERR_INVALID);
    PASS();
}

/* The table holds exactly ENI_FW_MAX_ROUTES rules; the next is refused and
 * leaves the table as it was. */
static void test_capacity(void)
{
    TEST(capacity);
    eni_fw_router_t r;
    CHECK(eni_fw_router_init(&r) == ENI_OK);
    for (int i = 0; i < ENI_FW_MAX_ROUTES - 1; i++)
        CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_RAW, ENI_ROUTE_LOW, (uint32_t)i, false) == ENI_OK);
    CHECK(r.count == ENI_FW_MAX_ROUTES - 1);
    /* The last slot is usable and classifies. */
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_CONTROL, ENI_ROUTE_CRITICAL, 1, true) == ENI_OK);
    CHECK(r.count == ENI_FW_MAX_ROUTES);
    CHECK(classify_type(&r, ENI_EVENT_CONTROL) == ENI_ROUTE_CRITICAL);

    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_INTENT, ENI_ROUTE_CRITICAL, 0, false) == ENI_ERR_OVERFLOW);
    CHECK(r.count == ENI_FW_MAX_ROUTES);
    CHECK(classify_type(&r, ENI_EVENT_INTENT) == ENI_ROUTE_NORMAL);
    CHECK(r.rules[ENI_FW_MAX_ROUTES - 1].type_filter == ENI_EVENT_CONTROL);
    PASS();
}

/* An empty router, an unmatched type and NULL arguments all give NORMAL. */
static void test_default_priority(void)
{
    TEST(default_priority);
    eni_fw_router_t r;
    eni_event_t ev;
    CHECK(eni_fw_router_init(&r) == ENI_OK);
    CHECK(classify_type(&r, ENI_EVENT_INTENT) == ENI_ROUTE_NORMAL);
    CHECK(classify_type(&r, ENI_EVENT_FEEDBACK) == ENI_ROUTE_NORMAL);

    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_RAW, ENI_ROUTE_LOW, 100, false) == ENI_OK);
    CHECK(classify_type(&r, ENI_EVENT_FEATURES) == ENI_ROUTE_NORMAL);

    eni_event_init(&ev, ENI_EVENT_RAW, "test");
    CHECK(eni_fw_router_classify(NULL, &ev) == ENI_ROUTE_NORMAL);
    CHECK(eni_fw_router_classify(&r, NULL) == ENI_ROUTE_NORMAL);
    PASS();
}

/* Every event type is routed by its own rule. */
static void test_each_type_routed(void)
{
    TEST(each_type_routed);
    eni_fw_router_t r;
    CHECK(eni_fw_router_init(&r) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_INTENT,   ENI_ROUTE_CRITICAL, 0, false) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_FEATURES, ENI_ROUTE_LOW,      0, false) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_RAW,      ENI_ROUTE_LOW,      0, false) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_CONTROL,  ENI_ROUTE_CRITICAL, 0, false) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_FEEDBACK, ENI_ROUTE_NORMAL,   0, false) == ENI_OK);
    CHECK(classify_type(&r, ENI_EVENT_INTENT) == ENI_ROUTE_CRITICAL);
    CHECK(classify_type(&r, ENI_EVENT_FEATURES) == ENI_ROUTE_LOW);
    CHECK(classify_type(&r, ENI_EVENT_RAW) == ENI_ROUTE_LOW);
    CHECK(classify_type(&r, ENI_EVENT_CONTROL) == ENI_ROUTE_CRITICAL);
    CHECK(classify_type(&r, ENI_EVENT_FEEDBACK) == ENI_ROUTE_NORMAL);
    PASS();
}

/* With several rules for one type, the first added wins; a rule after the
 * matching one is never consulted, a rule before it for another type is
 * skipped. */
static void test_first_match_wins(void)
{
    TEST(first_match_wins);
    eni_fw_router_t r;
    CHECK(eni_fw_router_init(&r) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_RAW,    ENI_ROUTE_CRITICAL, 0, false) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_INTENT, ENI_ROUTE_LOW,      0, false) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_INTENT, ENI_ROUTE_CRITICAL, 0, false) == ENI_OK);
    CHECK(classify_type(&r, ENI_EVENT_INTENT) == ENI_ROUTE_LOW);
    CHECK(classify_type(&r, ENI_EVENT_RAW) == ENI_ROUTE_CRITICAL);
    PASS();
}

/* Only the event type is matched: source, intent and the rule's latency and
 * local_only settings do not change the priority. */
static void test_classify_uses_type_only(void)
{
    TEST(classify_uses_type_only);
    eni_fw_router_t r;
    eni_event_t a, b;
    CHECK(eni_fw_router_init(&r) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_INTENT, ENI_ROUTE_LOW, 0, true) == ENI_OK);
    eni_event_init(&a, ENI_EVENT_INTENT, "decoder");
    eni_event_set_intent(&a, "move_left", 0.99f);
    eni_event_init(&b, ENI_EVENT_INTENT, "another-source");
    eni_event_set_intent(&b, "idle", 0.01f);
    CHECK(eni_fw_router_classify(&r, &a) == ENI_ROUTE_LOW);
    CHECK(eni_fw_router_classify(&r, &b) == ENI_ROUTE_LOW);
    PASS();
}

/* Re-initialising forgets the rules. */
static void test_reinit_forgets_rules(void)
{
    TEST(reinit_forgets_rules);
    eni_fw_router_t r;
    CHECK(eni_fw_router_init(&r) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_CONTROL, ENI_ROUTE_CRITICAL, 1, true) == ENI_OK);
    CHECK(classify_type(&r, ENI_EVENT_CONTROL) == ENI_ROUTE_CRITICAL);
    CHECK(eni_fw_router_init(&r) == ENI_OK);
    CHECK(r.count == 0);
    CHECK(classify_type(&r, ENI_EVENT_CONTROL) == ENI_ROUTE_NORMAL);
    PASS();
}

/* Integration with the stream bus: events popped from the bus are routed by
 * their type, and the per-priority counts add up to what was pushed. */
static void test_routes_events_from_stream_bus(void)
{
    TEST(routes_events_from_stream_bus);
    static eni_fw_stream_bus_t bus; /* ~1 MB: keep it off the stack */
    static const eni_event_type_t pushed[] = {
        ENI_EVENT_CONTROL, ENI_EVENT_RAW, ENI_EVENT_INTENT, ENI_EVENT_RAW,
        ENI_EVENT_FEEDBACK, ENI_EVENT_CONTROL, ENI_EVENT_FEATURES, ENI_EVENT_RAW,
    };
    const int n = (int)(sizeof(pushed) / sizeof(pushed[0]));
    int counts[3] = {0, 0, 0};
    eni_fw_router_t r;
    eni_event_t ev;

    CHECK(eni_fw_router_init(&r) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_CONTROL, ENI_ROUTE_CRITICAL, 1, true) == ENI_OK);
    CHECK(eni_fw_router_add_rule(&r, ENI_EVENT_RAW, ENI_ROUTE_LOW, 500, false) == ENI_OK);

    CHECK(eni_fw_stream_bus_init(&bus) == ENI_OK);
    for (int i = 0; i < n; i++) {
        eni_event_init(&ev, pushed[i], "test");
        CHECK(eni_fw_stream_bus_push(&bus, &ev) == ENI_OK);
    }
    for (int i = 0; i < n; i++) {
        CHECK(eni_fw_stream_bus_pop(&bus, &ev) == ENI_OK);
        CHECK(ev.type == pushed[i]);
        eni_route_priority_t p = eni_fw_router_classify(&r, &ev);
        CHECK(p == ENI_ROUTE_CRITICAL || p == ENI_ROUTE_NORMAL || p == ENI_ROUTE_LOW);
        counts[p]++;
    }
    eni_fw_stream_bus_destroy(&bus);

    CHECK(counts[ENI_ROUTE_CRITICAL] == 2);
    CHECK(counts[ENI_ROUTE_LOW] == 3);
    CHECK(counts[ENI_ROUTE_NORMAL] == 3);
    PASS();
}

int main(void)
{
    printf("=== ENI Framework Router Tests ===\n");
    test_init_clears_router();
    test_add_rule_stores_fields();
    test_add_rule_errors();
    test_capacity();
    test_default_priority();
    test_each_type_routed();
    test_first_match_wins();
    test_classify_uses_type_only();
    test_reinit_forgets_rules();
    test_routes_events_from_stream_bus();
    printf("\n=== %d passed, %d failed ===\n", tests_passed, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
