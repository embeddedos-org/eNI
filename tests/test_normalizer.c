// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_normalizer.c
 * @brief Unit tests for ENI-Min event normalizer
 */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "eni/common.h"
#include "eni_min/normalizer.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

/* ---- Tests ---- */
static void test_normalizer_init(void) {
    eni_min_normalizer_t norm;
    eni_status_t rc = eni_min_normalizer_init(&norm, ENI_MODE_INTENT);
    assert(rc == ENI_OK);
    assert(norm.mode == ENI_MODE_INTENT);
    PASS("normalizer_init");
}

static void test_normalizer_init_null(void) {
    assert(eni_min_normalizer_init(NULL, ENI_MODE_RAW) == ENI_ERR_INVALID);
    PASS("normalizer_init_null");
}

static void test_normalizer_process_intent(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_INTENT);
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_INTENT;
    raw.version = 1;
    strncpy(raw.payload.intent.name, "select", 63);
    raw.payload.intent.confidence = 0.85f;
    eni_status_t rc = eni_min_normalizer_process(&norm, &raw, &out);
    assert(rc == ENI_OK);
    assert(out.version == raw.version); /* real normalizer copies the header */
    assert(out.payload.intent.confidence > 0.8f);
    PASS("normalizer_process_intent");
}

static void test_normalizer_clamp_confidence(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_INTENT);
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_INTENT;
    raw.payload.intent.confidence = 1.5f;
    eni_min_normalizer_process(&norm, &raw, &out);
    assert(out.payload.intent.confidence <= 1.0f);
    PASS("normalizer_clamp_confidence");
}

static void test_normalizer_clamp_negative(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_INTENT);
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_INTENT;
    raw.payload.intent.confidence = -0.5f;
    eni_min_normalizer_process(&norm, &raw, &out);
    assert(out.payload.intent.confidence >= 0.0f);
    PASS("normalizer_clamp_negative");
}

static void test_normalizer_process_null(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_RAW);
    eni_event_t ev;
    assert(eni_min_normalizer_process(&norm, NULL, &ev) == ENI_ERR_INVALID);
    assert(eni_min_normalizer_process(&norm, &ev, NULL) == ENI_ERR_INVALID);
    PASS("normalizer_process_null");
}

static void test_mode_enum(void) {
    assert(ENI_MODE_INTENT == 0);
    assert(ENI_MODE_FEATURES == 1);
    assert(ENI_MODE_RAW == 2);
    assert(ENI_MODE_FEATURES_INTENT == 3);
    PASS("mode_enum");
}

/* ---- Real normalizer.c behaviour: exact clamps, features, passthrough ---- */
static void test_normalizer_init_all_modes(void) {
    const eni_mode_t modes[] = {
        ENI_MODE_INTENT, ENI_MODE_FEATURES, ENI_MODE_RAW, ENI_MODE_FEATURES_INTENT
    };
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        eni_min_normalizer_t norm;
        memset(&norm, 0xFF, sizeof(norm));
        assert(eni_min_normalizer_init(&norm, modes[i]) == ENI_OK);
        assert(norm.mode == modes[i]);
    }
    PASS("normalizer_init_all_modes");
}

static void test_normalizer_process_null_norm(void) {
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    memset(&out, 0x5A, sizeof(out));
    assert(eni_min_normalizer_process(NULL, &raw, &out) == ENI_ERR_INVALID);
    /* A rejected call writes nothing */
    assert(out.id == 0x5A5A5A5Au);
    PASS("normalizer_process_null_norm");
}

static void test_normalizer_confidence_exact_clamp(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_INTENT);
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_INTENT;
    const float in[]   = { 1.5f, 1.0001f, 1.0f, 0.0f, -0.0001f, -3.0f, 0.37f };
    const float want[] = { 1.0f, 1.0f,    1.0f, 0.0f, 0.0f,     0.0f, 0.37f };
    for (size_t i = 0; i < sizeof(in) / sizeof(in[0]); i++) {
        raw.payload.intent.confidence = in[i];
        assert(eni_min_normalizer_process(&norm, &raw, &out) == ENI_OK);
        assert(out.payload.intent.confidence == want[i]);
    }
    PASS("normalizer_confidence_exact_clamp");
}

static void test_normalizer_header_and_name_preserved(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_FEATURES_INTENT);
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    raw.id = 4242;
    raw.version = 7;
    raw.type = ENI_EVENT_INTENT;
    strncpy(raw.source, "neuralink", ENI_EVENT_SOURCE_MAX - 1);
    strncpy(raw.payload.intent.name, "grasp", ENI_EVENT_INTENT_MAX - 1);
    raw.payload.intent.confidence = 2.0f;
    assert(eni_min_normalizer_process(&norm, &raw, &out) == ENI_OK);
    assert(out.id == 4242);
    assert(out.version == 7);
    assert(out.type == ENI_EVENT_INTENT);
    assert(strcmp(out.source, "neuralink") == 0);
    assert(strcmp(out.payload.intent.name, "grasp") == 0);
    assert(out.payload.intent.confidence == 1.0f);
    /* The input event is not modified */
    assert(raw.payload.intent.confidence == 2.0f);
    PASS("normalizer_header_and_name_preserved");
}

static void test_normalizer_refreshes_timestamp(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_INTENT);
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_RAW;
    raw.timestamp.sec = 1;       /* sentinel far in the past */
    raw.timestamp.nsec = 123;
    assert(eni_min_normalizer_process(&norm, &raw, &out) == ENI_OK);
    /* Replaced by the current time (exact value not pinned) */
    assert(!(out.timestamp.sec == 1 && out.timestamp.nsec == 123));
    assert(out.timestamp.sec > 1);
    assert(out.timestamp.nsec < 1000000000u);
    assert(raw.timestamp.sec == 1 && raw.timestamp.nsec == 123);
    PASS("normalizer_refreshes_timestamp");
}

static void test_normalizer_features_clamped(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_FEATURES);
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_FEATURES;
    const float in[]   = { -1.0f, 0.0f, 0.25f, 1.0f, 7.5f, -0.0001f, 1.0001f };
    const float want[] = {  0.0f, 0.0f, 0.25f, 1.0f, 1.0f, 0.0f,     1.0f };
    const int n = (int)(sizeof(in) / sizeof(in[0]));
    for (int i = 0; i < n; i++) {
        snprintf(raw.payload.features.features[i].name, 32, "f%d", i);
        raw.payload.features.features[i].value = in[i];
    }
    raw.payload.features.count = n;
    assert(eni_min_normalizer_process(&norm, &raw, &out) == ENI_OK);
    assert(out.payload.features.count == n);
    for (int i = 0; i < n; i++) {
        char name[32];
        snprintf(name, sizeof(name), "f%d", i);
        assert(out.payload.features.features[i].value == want[i]);
        assert(strcmp(out.payload.features.features[i].name, name) == 0);
    }
    PASS("normalizer_features_clamped");
}

static void test_normalizer_features_only_up_to_count(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_FEATURES);
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_FEATURES;
    raw.payload.features.features[0].value = 5.0f;
    raw.payload.features.features[1].value = 5.0f;  /* beyond count */
    raw.payload.features.count = 1;
    assert(eni_min_normalizer_process(&norm, &raw, &out) == ENI_OK);
    assert(out.payload.features.features[0].value == 1.0f);
    assert(out.payload.features.features[1].value == 5.0f);
    /* count 0: nothing clamped */
    raw.payload.features.count = 0;
    assert(eni_min_normalizer_process(&norm, &raw, &out) == ENI_OK);
    assert(out.payload.features.features[0].value == 5.0f);
    PASS("normalizer_features_only_up_to_count");
}

static void test_normalizer_features_full_set(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_FEATURES);
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_FEATURES;
    for (int i = 0; i < ENI_EVENT_FEATURES_MAX; i++)
        raw.payload.features.features[i].value = (i % 2) ? 2.0f : -2.0f;
    raw.payload.features.count = ENI_EVENT_FEATURES_MAX;
    assert(eni_min_normalizer_process(&norm, &raw, &out) == ENI_OK);
    for (int i = 0; i < ENI_EVENT_FEATURES_MAX; i++)
        assert(out.payload.features.features[i].value == ((i % 2) ? 1.0f : 0.0f));
    PASS("normalizer_features_full_set");
}

static void test_normalizer_other_types_untouched(void) {
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_RAW);
    eni_event_t raw, out;
    const eni_event_type_t types[] = { ENI_EVENT_RAW, ENI_EVENT_CONTROL, ENI_EVENT_FEEDBACK };
    for (size_t t = 0; t < sizeof(types) / sizeof(types[0]); t++) {
        memset(&raw, 0, sizeof(raw));
        raw.type = types[t];
        /* Bytes that would read as out-of-range floats if treated as
         * an intent or a feature set must come through unchanged */
        for (size_t i = 0; i < 256; i++) raw.payload.raw.data[i] = (uint8_t)(0xC0 + (i & 0x3F));
        raw.payload.raw.len = 256;
        assert(eni_min_normalizer_process(&norm, &raw, &out) == ENI_OK);
        assert(out.type == types[t]);
        assert(memcmp(&out.payload, &raw.payload, sizeof(raw.payload)) == 0);
    }
    PASS("normalizer_other_types_untouched");
}

static void test_normalizer_intent_does_not_touch_feature_view(void) {
    /* An intent event is only clamped through its intent fields; the type
     * decides which view of the payload union is normalized */
    eni_min_normalizer_t norm;
    eni_min_normalizer_init(&norm, ENI_MODE_INTENT);
    eni_event_t raw, out;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_FEATURES;
    raw.payload.features.count = 1;
    raw.payload.features.features[0].value = 3.0f;
    raw.type = ENI_EVENT_INTENT;
    raw.payload.intent.confidence = 0.5f;
    assert(eni_min_normalizer_process(&norm, &raw, &out) == ENI_OK);
    assert(out.payload.intent.confidence == 0.5f);
    assert(out.payload.features.count == 1);
    assert(out.payload.features.features[0].value == 3.0f);
    PASS("normalizer_intent_does_not_touch_feature_view");
}

int main(void) {
    printf("=== eni Min Normalizer Tests ===\n");
    test_normalizer_init();
    test_normalizer_init_null();
    test_normalizer_process_intent();
    test_normalizer_clamp_confidence();
    test_normalizer_clamp_negative();
    test_normalizer_process_null();
    test_mode_enum();
    test_normalizer_init_all_modes();
    test_normalizer_process_null_norm();
    test_normalizer_confidence_exact_clamp();
    test_normalizer_header_and_name_preserved();
    test_normalizer_refreshes_timestamp();
    test_normalizer_features_clamped();
    test_normalizer_features_only_up_to_count();
    test_normalizer_features_full_set();
    test_normalizer_other_types_untouched();
    test_normalizer_intent_does_not_touch_feature_view();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
