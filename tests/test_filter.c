// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_filter.c
 * @brief Unit tests for ENI-Min event filter
 */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "eni/common.h"
#include "eni_min/filter.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

/* ---- Helper ---- */
static eni_event_t make_intent_event(const char *intent, float confidence,
                                      uint64_t sec, uint32_t nsec) {
    eni_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = ENI_EVENT_INTENT;
    ev.timestamp.sec = sec;
    ev.timestamp.nsec = nsec;
    strncpy(ev.payload.intent.name, intent, ENI_EVENT_INTENT_MAX - 1);
    ev.payload.intent.confidence = confidence;
    return ev;
}

/* ---- Tests ---- */
static void test_filter_init(void) {
    eni_min_filter_t f;
    eni_status_t rc = eni_min_filter_init(&f, 0.5f, 200);
    assert(rc == ENI_OK);
    assert(f.min_confidence > 0.49f);
    assert(f.debounce_ms == 200);
    PASS("filter_init");
}

static void test_filter_init_null(void) {
    assert(eni_min_filter_init(NULL, 0.5f, 200) == ENI_ERR_INVALID);
    PASS("filter_init_null");
}

static void test_filter_accept_high_confidence(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 200);
    eni_event_t ev = make_intent_event("click", 0.9f, 1, 0);
    assert(eni_min_filter_accept(&f, &ev) == true);
    PASS("filter_accept_high_confidence");
}

static void test_filter_reject_low_confidence(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.7f, 200);
    eni_event_t ev = make_intent_event("click", 0.3f, 1, 0);
    assert(eni_min_filter_accept(&f, &ev) == false);
    PASS("filter_reject_low_confidence");
}

static void test_filter_debounce(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 500);
    eni_event_t ev1 = make_intent_event("scroll", 0.8f, 1, 0);
    eni_event_t ev2 = make_intent_event("scroll", 0.8f, 1, 100000000);
    assert(eni_min_filter_accept(&f, &ev1) == true);
    assert(eni_min_filter_accept(&f, &ev2) == false);
    PASS("filter_debounce");
}

static void test_filter_different_intents_no_debounce(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 500);
    eni_event_t ev1 = make_intent_event("click", 0.8f, 1, 0);
    eni_event_t ev2 = make_intent_event("scroll", 0.8f, 1, 100000000);
    assert(eni_min_filter_accept(&f, &ev1) == true);
    assert(eni_min_filter_accept(&f, &ev2) == true);
    PASS("filter_different_intents_no_debounce");
}

static void test_filter_pass_non_intent(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.9f, 1000);
    eni_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = ENI_EVENT_RAW;
    assert(eni_min_filter_accept(&f, &ev) == true);
    PASS("filter_pass_non_intent");
}

/* ---- Real filter.c behaviour: guards, boundaries, debounce window ---- */
static void test_filter_accept_null_args(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.0f, 0);
    eni_event_t ev = make_intent_event("click", 0.9f, 1, 0);
    assert(eni_min_filter_accept(NULL, &ev) == false);
    assert(eni_min_filter_accept(&f, NULL) == false);
    PASS("filter_accept_null_args");
}

static void test_filter_init_clears_state(void) {
    eni_min_filter_t f;
    memset(&f, 0xAB, sizeof(f));
    assert(eni_min_filter_init(&f, 0.25f, 0) == ENI_OK);
    assert(f.min_confidence == 0.25f);
    assert(f.debounce_ms == 0);
    assert(f.last_intent[0] == '\0');
    assert(f.last_event_time.sec == 0 && f.last_event_time.nsec == 0);
    PASS("filter_init_clears_state");
}

static void test_filter_confidence_boundary(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 0);
    eni_event_t at = make_intent_event("a", 0.5f, 1, 0);
    eni_event_t below = make_intent_event("b", 0.49999f, 1, 0);
    /* Equal to the threshold is accepted, just below is rejected */
    assert(eni_min_filter_accept(&f, &at) == true);
    assert(eni_min_filter_accept(&f, &below) == false);
    /* Threshold 0 accepts zero confidence; threshold 1 accepts only 1.0 */
    eni_min_filter_init(&f, 0.0f, 0);
    eni_event_t zero = make_intent_event("z", 0.0f, 1, 0);
    assert(eni_min_filter_accept(&f, &zero) == true);
    eni_min_filter_init(&f, 1.0f, 0);
    eni_event_t one = make_intent_event("o", 1.0f, 1, 0);
    eni_event_t almost = make_intent_event("p", 0.999f, 1, 0);
    assert(eni_min_filter_accept(&f, &one) == true);
    assert(eni_min_filter_accept(&f, &almost) == false);
    PASS("filter_confidence_boundary");
}

static void test_filter_rejected_event_keeps_state(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 500);
    eni_event_t a1 = make_intent_event("grab", 0.9f, 10, 0);
    eni_event_t low = make_intent_event("drop", 0.1f, 10, 100000000);
    eni_event_t a2 = make_intent_event("grab", 0.9f, 10, 200000000);
    assert(eni_min_filter_accept(&f, &a1) == true);
    /* A low-confidence event is dropped without becoming the last intent ... */
    assert(eni_min_filter_accept(&f, &low) == false);
    assert(strcmp(f.last_intent, "grab") == 0);
    assert(f.last_event_time.sec == 10 && f.last_event_time.nsec == 0);
    /* ... so the same intent 200 ms later is still debounced */
    assert(eni_min_filter_accept(&f, &a2) == false);
    PASS("filter_rejected_event_keeps_state");
}

static void test_filter_debounce_window_boundary(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 500);
    eni_event_t first = make_intent_event("tap", 0.9f, 2, 0);
    eni_event_t inside = make_intent_event("tap", 0.9f, 2, 499000000);
    eni_event_t edge = make_intent_event("tap", 0.9f, 2, 500000000);
    assert(eni_min_filter_accept(&f, &first) == true);
    /* 499 ms: still inside the window */
    assert(eni_min_filter_accept(&f, &inside) == false);
    /* The window runs from the last accepted event, not the last rejected
     * one: exactly 500 ms after `first` is accepted */
    assert(eni_min_filter_accept(&f, &edge) == true);
    assert(f.last_event_time.nsec == 500000000);
    PASS("filter_debounce_window_boundary");
}

static void test_filter_debounce_across_second_boundary(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 300);
    /* 4.900 s then 5.100 s: 200 ms apart although `sec` changed */
    eni_event_t a = make_intent_event("nod", 0.9f, 4, 900000000);
    eni_event_t b = make_intent_event("nod", 0.9f, 5, 100000000);
    eni_event_t c = make_intent_event("nod", 0.9f, 5, 200000000);
    assert(eni_min_filter_accept(&f, &a) == true);
    assert(eni_min_filter_accept(&f, &b) == false);
    /* 300 ms after `a`: accepted */
    assert(eni_min_filter_accept(&f, &c) == true);
    /* Sub-millisecond nsec is truncated to whole ms */
    eni_event_t d = make_intent_event("nod", 0.9f, 5, 499999999);
    assert(eni_min_filter_accept(&f, &d) == false); /* 299 ms */
    PASS("filter_debounce_across_second_boundary");
}

static void test_filter_debounce_zero_disables(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 0);
    eni_event_t a = make_intent_event("blink", 0.9f, 3, 0);
    assert(eni_min_filter_accept(&f, &a) == true);
    assert(eni_min_filter_accept(&f, &a) == true);
    assert(eni_min_filter_accept(&f, &a) == true);
    PASS("filter_debounce_zero_disables");
}

static void test_filter_intent_switch_resets_debounce(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 1000);
    eni_event_t a1 = make_intent_event("left", 0.9f, 7, 0);
    eni_event_t b = make_intent_event("right", 0.9f, 7, 100000000);
    eni_event_t a2 = make_intent_event("left", 0.9f, 7, 200000000);
    eni_event_t a3 = make_intent_event("left", 0.9f, 7, 300000000);
    assert(eni_min_filter_accept(&f, &a1) == true);
    assert(eni_min_filter_accept(&f, &b) == true);
    /* Only the last accepted intent is remembered */
    assert(eni_min_filter_accept(&f, &a2) == true);
    assert(eni_min_filter_accept(&f, &a3) == false);
    PASS("filter_intent_switch_resets_debounce");
}

static void test_filter_names_compared_exactly(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 1000);
    eni_event_t a = make_intent_event("move", 0.9f, 8, 0);
    eni_event_t b = make_intent_event("move_up", 0.9f, 8, 1000000);
    eni_event_t c = make_intent_event("Move", 0.9f, 8, 2000000);
    assert(eni_min_filter_accept(&f, &a) == true);
    assert(eni_min_filter_accept(&f, &b) == true);  /* prefix match is a different intent */
    assert(eni_min_filter_accept(&f, &c) == true);  /* case-sensitive */
    PASS("filter_names_compared_exactly");
}

static void test_filter_long_intent_name(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.5f, 1000);
    eni_event_t a;
    memset(&a, 0, sizeof(a));
    a.type = ENI_EVENT_INTENT;
    a.timestamp.sec = 9;
    a.payload.intent.confidence = 0.9f;
    memset(a.payload.intent.name, 'n', ENI_EVENT_INTENT_MAX - 1); /* 63 chars */
    assert(eni_min_filter_accept(&f, &a) == true);
    assert(strlen(f.last_intent) == ENI_EVENT_INTENT_MAX - 1);
    assert(memcmp(f.last_intent, a.payload.intent.name, ENI_EVENT_INTENT_MAX) == 0);
    a.timestamp.nsec = 1000000;
    assert(eni_min_filter_accept(&f, &a) == false);
    PASS("filter_long_intent_name");
}

static void test_filter_non_intent_types_bypass_state(void) {
    eni_min_filter_t f;
    eni_min_filter_init(&f, 0.9f, 1000);
    eni_event_t first = make_intent_event("go", 0.95f, 1, 0);
    assert(eni_min_filter_accept(&f, &first) == true);
    const eni_event_type_t others[] = {
        ENI_EVENT_FEATURES, ENI_EVENT_RAW, ENI_EVENT_CONTROL, ENI_EVENT_FEEDBACK
    };
    for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++) {
        /* Same name, low confidence, inside the window: still passes,
         * because only intent events are filtered */
        eni_event_t ev = make_intent_event("go", 0.0f, 1, 100000000);
        ev.type = others[i];
        assert(eni_min_filter_accept(&f, &ev) == true);
    }
    /* None of them touched the debounce state */
    assert(strcmp(f.last_intent, "go") == 0);
    assert(f.last_event_time.sec == 1 && f.last_event_time.nsec == 0);
    PASS("filter_non_intent_types_bypass_state");
}

static void test_filter_with_event_api(void) {
    /* Integration: events built with the real eni_event_* API */
    eni_min_filter_t f;
    eni_event_t ev;
    eni_min_filter_init(&f, 0.6f, 250);
    assert(eni_event_init(&ev, ENI_EVENT_INTENT, "sim") == ENI_OK);
    assert(eni_event_set_intent(&ev, "select", 0.8f) == ENI_OK);
    ev.timestamp.sec = 100; ev.timestamp.nsec = 0;  /* fixed, not wall clock */
    assert(eni_min_filter_accept(&f, &ev) == true);
    ev.timestamp.nsec = 100000000;
    assert(eni_min_filter_accept(&f, &ev) == false);
    assert(eni_event_set_intent(&ev, "select", 0.5f) == ENI_OK);
    ev.timestamp.sec = 200;
    assert(eni_min_filter_accept(&f, &ev) == false); /* below threshold */
    assert(eni_event_init(&ev, ENI_EVENT_FEATURES, "dsp") == ENI_OK);
    assert(eni_event_add_feature(&ev, "alpha", 0.1f) == ENI_OK);
    assert(eni_min_filter_accept(&f, &ev) == true);
    PASS("filter_with_event_api");
}

int main(void) {
    printf("=== eni Min Filter Tests ===\n");
    test_filter_init();
    test_filter_init_null();
    test_filter_accept_high_confidence();
    test_filter_reject_low_confidence();
    test_filter_debounce();
    test_filter_different_intents_no_debounce();
    test_filter_pass_non_intent();
    test_filter_accept_null_args();
    test_filter_init_clears_state();
    test_filter_confidence_boundary();
    test_filter_rejected_event_keeps_state();
    test_filter_debounce_window_boundary();
    test_filter_debounce_across_second_boundary();
    test_filter_debounce_zero_disables();
    test_filter_intent_switch_resets_debounce();
    test_filter_names_compared_exactly();
    test_filter_long_intent_name();
    test_filter_non_intent_types_bypass_state();
    test_filter_with_event_api();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
