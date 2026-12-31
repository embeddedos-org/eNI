// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_event.c
 * @brief Unit tests for ENI event system
 */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/types.h"
#include "eni/event.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

/* ---- Tests ---- */
static void test_event_init_intent(void) {
    eni_event_t ev;
    eni_status_t rc = eni_event_init(&ev, ENI_EVENT_INTENT, "neuralink");
    assert(rc == ENI_OK);
    assert(ev.type == ENI_EVENT_INTENT);
    assert(strcmp(ev.source, "neuralink") == 0);
    PASS("event_init_intent");
}

static void test_event_init_null(void) {
    eni_status_t rc = eni_event_init(NULL, ENI_EVENT_RAW, "src");
    assert(rc == ENI_ERR_INVALID);
    PASS("event_init_null");
}

static void test_event_set_intent(void) {
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "bci");
    eni_status_t rc = eni_event_set_intent(&ev, "select", 0.92f);
    assert(rc == ENI_OK);
    assert(strcmp(ev.payload.intent.name, "select") == 0);
    assert(ev.payload.intent.confidence > 0.9f);
    PASS("event_set_intent");
}

static void test_event_set_intent_wrong_type(void) {
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_RAW, "src");
    eni_status_t rc = eni_event_set_intent(&ev, "select", 0.5f);
    assert(rc == ENI_ERR_INVALID);
    PASS("event_set_intent_wrong_type");
}

static void test_event_add_feature(void) {
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_FEATURES, "emg");
    eni_status_t rc = eni_event_add_feature(&ev, "grip_force", 0.75f);
    assert(rc == ENI_OK);
    assert(ev.payload.features.count == 1);
    assert(ev.payload.features.features[0].value > 0.7f);
    PASS("event_add_feature");
}

static void test_event_add_multiple_features(void) {
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_FEATURES, "imu");
    eni_event_add_feature(&ev, "accel_x", 1.0f);
    eni_event_add_feature(&ev, "accel_y", -0.5f);
    eni_event_add_feature(&ev, "accel_z", 9.8f);
    assert(ev.payload.features.count == 3);
    PASS("event_add_multiple_features");
}

static void test_event_set_raw(void) {
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_RAW, "sensor");
    uint8_t data[] = {0xDE, 0xAD, 0xBE, 0xEF};
    eni_status_t rc = eni_event_set_raw(&ev, data, 4);
    assert(rc == ENI_OK);
    assert(ev.payload.raw.len == 4);
    assert(ev.payload.raw.data[0] == 0xDE);
    PASS("event_set_raw");
}

static void test_event_type_enum(void) {
    assert(ENI_EVENT_INTENT == 0);
    assert(ENI_EVENT_FEATURES == 1);
    assert(ENI_EVENT_RAW == 2);
    assert(ENI_EVENT_CONTROL == 3);
    PASS("event_type_enum");
}

static void test_event_constants(void) {
    assert(ENI_EVENT_INTENT_MAX == 64);
    assert(ENI_EVENT_PAYLOAD_MAX == 4096);
    assert(ENI_EVENT_FEATURES_MAX == 32);
    assert(ENI_EVENT_SOURCE_MAX == 64);
    PASS("event_constants");
}

/* ---- Real event.c behaviour: header, bounds, capacity ---- */
static void test_event_init_header_fields(void) {
    eni_event_t a, b;
    memset(&a, 0xFF, sizeof(a));
    eni_status_t rc = eni_event_init(&a, ENI_EVENT_CONTROL, "ctl");
    assert(rc == ENI_OK);
    assert(a.version == 1);
    assert(a.type == ENI_EVENT_CONTROL);
    assert(a.id != 0);
    /* The whole event is cleared: no 0xFF left in the payload or source tail */
    assert(a.payload.raw.len == 0);
    assert(a.payload.raw.data[0] == 0 && a.payload.raw.data[ENI_EVENT_PAYLOAD_MAX - 1] == 0);
    assert(a.source[3] == '\0' && a.source[ENI_EVENT_SOURCE_MAX - 1] == '\0');
    /* Wall-clock timestamp is filled in (exact value not pinned) */
    assert(a.timestamp.sec != 0 || a.timestamp.nsec != 0);
    assert(a.timestamp.nsec < 1000000000u);
    rc = eni_event_init(&b, ENI_EVENT_INTENT, "ctl");
    assert(rc == ENI_OK);
    assert(b.id == a.id + 1);
    PASS("event_init_header_fields");
}

static void test_event_init_ids_increase_in_order(void) {
    eni_event_t ev;
    uint32_t prev;
    eni_event_init(&ev, ENI_EVENT_RAW, "seq");
    prev = ev.id;
    for (int i = 0; i < 100; i++) {
        eni_event_init(&ev, (eni_event_type_t)(i % 4), "seq");
        assert(ev.id == prev + 1);
        prev = ev.id;
    }
    /* A rejected init does not consume an id */
    assert(eni_event_init(&ev, ENI_EVENT_RAW, NULL) == ENI_ERR_INVALID);
    eni_event_init(&ev, ENI_EVENT_RAW, "seq");
    assert(ev.id == prev + 1);
    PASS("event_init_ids_increase_in_order");
}

static void test_event_init_source_bounds(void) {
    eni_event_t ev;
    char src[ENI_EVENT_SOURCE_MAX + 1];
    /* Empty source */
    assert(eni_event_init(&ev, ENI_EVENT_RAW, "") == ENI_OK);
    assert(ev.source[0] == '\0');
    /* 63 characters: kept whole */
    memset(src, 's', ENI_EVENT_SOURCE_MAX - 1);
    src[ENI_EVENT_SOURCE_MAX - 1] = '\0';
    assert(eni_event_init(&ev, ENI_EVENT_RAW, src) == ENI_OK);
    assert(strcmp(ev.source, src) == 0);
    /* 64 characters: cut to exactly 63 */
    memset(src, 't', ENI_EVENT_SOURCE_MAX);
    src[ENI_EVENT_SOURCE_MAX] = '\0';
    assert(eni_event_init(&ev, ENI_EVENT_RAW, src) == ENI_OK);
    assert(strlen(ev.source) == ENI_EVENT_SOURCE_MAX - 1);
    assert(strncmp(ev.source, src, ENI_EVENT_SOURCE_MAX - 1) == 0);
    PASS("event_init_source_bounds");
}

static void test_event_set_intent_bounds(void) {
    eni_event_t ev;
    char name[ENI_EVENT_INTENT_MAX + 1];
    eni_event_init(&ev, ENI_EVENT_INTENT, "bci");
    /* 63 characters: kept whole */
    memset(name, 'i', ENI_EVENT_INTENT_MAX - 1);
    name[ENI_EVENT_INTENT_MAX - 1] = '\0';
    assert(eni_event_set_intent(&ev, name, 0.5f) == ENI_OK);
    assert(strcmp(ev.payload.intent.name, name) == 0);
    /* 64 characters: cut to exactly 63 */
    memset(name, 'j', ENI_EVENT_INTENT_MAX);
    name[ENI_EVENT_INTENT_MAX] = '\0';
    assert(eni_event_set_intent(&ev, name, 0.5f) == ENI_OK);
    assert(strlen(ev.payload.intent.name) == ENI_EVENT_INTENT_MAX - 1);
    assert(ev.payload.intent.name[0] == 'j');
    /* Overwriting with a shorter name leaves no tail of the old one */
    assert(eni_event_set_intent(&ev, "up", 0.5f) == ENI_OK);
    assert(strcmp(ev.payload.intent.name, "up") == 0);
    /* Empty name is accepted */
    assert(eni_event_set_intent(&ev, "", 0.5f) == ENI_OK);
    assert(ev.payload.intent.name[0] == '\0');
    PASS("event_set_intent_bounds");
}

static void test_event_set_intent_keeps_confidence_and_header(void) {
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "bci");
    uint32_t id = ev.id;
    /* Confidence is stored as given; clamping is the normalizer's job */
    assert(eni_event_set_intent(&ev, "a", -0.25f) == ENI_OK);
    assert(ev.payload.intent.confidence == -0.25f);
    assert(eni_event_set_intent(&ev, "a", 1.5f) == ENI_OK);
    assert(ev.payload.intent.confidence == 1.5f);
    assert(ev.id == id && ev.version == 1);
    assert(strcmp(ev.source, "bci") == 0);
    /* Rejected call leaves the payload alone */
    assert(eni_event_set_intent(&ev, NULL, 0.1f) == ENI_ERR_INVALID);
    assert(ev.payload.intent.confidence == 1.5f);
    PASS("event_set_intent_keeps_confidence_and_header");
}

static void test_event_feature_capacity_and_order(void) {
    eni_event_t ev;
    char name[16];
    eni_event_init(&ev, ENI_EVENT_FEATURES, "dsp");
    for (int i = 0; i < ENI_EVENT_FEATURES_MAX; i++) {
        snprintf(name, sizeof(name), "f%d", i);
        assert(eni_event_add_feature(&ev, name, (float)i * 0.5f) == ENI_OK);
        assert(ev.payload.features.count == i + 1);
    }
    /* Order of insertion is kept */
    for (int i = 0; i < ENI_EVENT_FEATURES_MAX; i++) {
        snprintf(name, sizeof(name), "f%d", i);
        assert(strcmp(ev.payload.features.features[i].name, name) == 0);
        assert(ev.payload.features.features[i].value == (float)i * 0.5f);
    }
    /* Full: refused, count and the last entry unchanged */
    assert(eni_event_add_feature(&ev, "extra", 99.0f) == ENI_ERR_OVERFLOW);
    assert(eni_event_add_feature(&ev, "extra", 99.0f) == ENI_ERR_OVERFLOW);
    assert(ev.payload.features.count == ENI_EVENT_FEATURES_MAX);
    assert(strcmp(ev.payload.features.features[ENI_EVENT_FEATURES_MAX - 1].name, "f31") == 0);
    PASS("event_feature_capacity_and_order");
}

static void test_event_feature_name_bounds(void) {
    eni_event_t ev;
    char name[40];
    const size_t cap = sizeof(ev.payload.features.features[0].name); /* 32 */
    eni_event_init(&ev, ENI_EVENT_FEATURES, "dsp");
    /* 31 characters: kept whole */
    memset(name, 'a', cap - 1);
    name[cap - 1] = '\0';
    assert(eni_event_add_feature(&ev, name, 1.0f) == ENI_OK);
    assert(strcmp(ev.payload.features.features[0].name, name) == 0);
    /* 32 characters (one too many): cut to exactly 31, value intact */
    memset(name, 'b', cap);
    name[cap] = '\0';
    assert(eni_event_add_feature(&ev, name, 2.0f) == ENI_OK);
    assert(strlen(ev.payload.features.features[1].name) == cap - 1);
    assert(ev.payload.features.features[1].value == 2.0f);
    /* 39 characters: also cut to 31 */
    memset(name, 'c', sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
    assert(eni_event_add_feature(&ev, name, 4.0f) == ENI_OK);
    assert(strlen(ev.payload.features.features[2].name) == cap - 1);
    /* Empty name is accepted */
    assert(eni_event_add_feature(&ev, "", 3.0f) == ENI_OK);
    assert(ev.payload.features.features[3].name[0] == '\0');
    assert(ev.payload.features.count == 4);
    PASS("event_feature_name_bounds");
}

static void test_event_set_raw_bounds(void) {
    static uint8_t buf[ENI_EVENT_PAYLOAD_MAX + 1];
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_RAW, "adc");
    for (size_t i = 0; i < sizeof(buf); i++) buf[i] = (uint8_t)(i * 7u + 1u);
    /* Zero length is accepted */
    assert(eni_event_set_raw(&ev, buf, 0) == ENI_OK);
    assert(ev.payload.raw.len == 0);
    /* Exactly the payload size is accepted, every byte copied */
    assert(eni_event_set_raw(&ev, buf, ENI_EVENT_PAYLOAD_MAX) == ENI_OK);
    assert(ev.payload.raw.len == ENI_EVENT_PAYLOAD_MAX);
    assert(memcmp(ev.payload.raw.data, buf, ENI_EVENT_PAYLOAD_MAX) == 0);
    /* One byte more is refused and the previous payload kept */
    assert(eni_event_set_raw(&ev, buf + 1, ENI_EVENT_PAYLOAD_MAX + 1) == ENI_ERR_OVERFLOW);
    assert(ev.payload.raw.len == ENI_EVENT_PAYLOAD_MAX);
    assert(ev.payload.raw.data[0] == buf[0]);
    /* A shorter payload replaces the length */
    assert(eni_event_set_raw(&ev, buf + 10, 3) == ENI_OK);
    assert(ev.payload.raw.len == 3);
    assert(ev.payload.raw.data[0] == buf[10] && ev.payload.raw.data[2] == buf[12]);
    PASS("event_set_raw_bounds");
}

static void test_event_setters_reject_other_types(void) {
    eni_event_t ev;
    uint8_t d = 1;
    /* CONTROL and FEEDBACK events take none of the payload setters */
    eni_event_init(&ev, ENI_EVENT_CONTROL, "ctl");
    assert(eni_event_set_intent(&ev, "x", 0.5f) == ENI_ERR_INVALID);
    assert(eni_event_add_feature(&ev, "x", 0.5f) == ENI_ERR_INVALID);
    assert(eni_event_set_raw(&ev, &d, 1) == ENI_ERR_INVALID);
    eni_event_init(&ev, ENI_EVENT_FEEDBACK, "stim");
    assert(eni_event_set_intent(&ev, "x", 0.5f) == ENI_ERR_INVALID);
    assert(eni_event_add_feature(&ev, "x", 0.5f) == ENI_ERR_INVALID);
    assert(eni_event_set_raw(&ev, &d, 1) == ENI_ERR_INVALID);
    /* FEATURES event refuses intent and raw */
    eni_event_init(&ev, ENI_EVENT_FEATURES, "dsp");
    assert(eni_event_set_intent(&ev, "x", 0.5f) == ENI_ERR_INVALID);
    assert(eni_event_set_raw(&ev, &d, 1) == ENI_ERR_INVALID);
    assert(ev.payload.features.count == 0);
    PASS("event_setters_reject_other_types");
}

int main(void) {
    printf("=== eni Event System Tests ===\n");
    test_event_init_intent();
    test_event_init_null();
    test_event_set_intent();
    test_event_set_intent_wrong_type();
    test_event_add_feature();
    test_event_add_multiple_features();
    test_event_set_raw();
    test_event_type_enum();
    test_event_constants();
    test_event_init_header_fields();
    test_event_init_ids_increase_in_order();
    test_event_init_source_bounds();
    test_event_set_intent_bounds();
    test_event_set_intent_keeps_confidence_and_header();
    test_event_feature_capacity_and_order();
    test_event_feature_name_bounds();
    test_event_set_raw_bounds();
    test_event_setters_reject_other_types();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
