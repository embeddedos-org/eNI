// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_policy.c
 * @brief Unit tests for ENI policy engine
 */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/types.h"
#include "eni/policy.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

/* ---- Tests ---- */
static void test_policy_init(void) {
    eni_policy_engine_t engine;
    eni_status_t rc = eni_policy_init(&engine);
    assert(rc == ENI_OK);
    assert(engine.count == 0);
    assert(engine.default_deny == false);
    PASS("policy_init");
}

static void test_policy_init_null(void) {
    assert(eni_policy_init(NULL) == ENI_ERR_INVALID);
    PASS("policy_init_null");
}

static void test_policy_add_rule(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_status_t rc = eni_policy_add_rule(&engine, "move_arm",
                                           ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    assert(rc == ENI_OK);
    assert(engine.count == 1);
    PASS("policy_add_rule");
}

static void test_policy_add_multiple_rules(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_add_rule(&engine, "move_arm", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    eni_policy_add_rule(&engine, "inject_drug", ENI_POLICY_DENY, ENI_ACTION_RESTRICTED);
    eni_policy_add_rule(&engine, "adjust_speed", ENI_POLICY_CONFIRM, ENI_ACTION_CONTROLLED);
    assert(engine.count == 3);
    PASS("policy_add_multiple_rules");
}

static void test_policy_evaluate_allow(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_add_rule(&engine, "read_sensor", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    eni_policy_verdict_t v = eni_policy_evaluate(&engine, "read_sensor");
    assert(v == ENI_POLICY_ALLOW);
    PASS("policy_evaluate_allow");
}

static void test_policy_evaluate_deny(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_add_rule(&engine, "shutdown_reactor", ENI_POLICY_DENY, ENI_ACTION_RESTRICTED);
    eni_policy_verdict_t v = eni_policy_evaluate(&engine, "shutdown_reactor");
    assert(v == ENI_POLICY_DENY);
    PASS("policy_evaluate_deny");
}

static void test_policy_evaluate_confirm(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_add_rule(&engine, "adjust_dose", ENI_POLICY_CONFIRM, ENI_ACTION_CONTROLLED);
    eni_policy_verdict_t v = eni_policy_evaluate(&engine, "adjust_dose");
    assert(v == ENI_POLICY_CONFIRM);
    PASS("policy_evaluate_confirm");
}

static void test_policy_default_allow(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_verdict_t v = eni_policy_evaluate(&engine, "unknown_action");
    assert(v == ENI_POLICY_ALLOW);
    PASS("policy_default_allow");
}

static void test_policy_default_deny(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_set_default_deny(&engine, true);
    eni_policy_verdict_t v = eni_policy_evaluate(&engine, "unknown_action");
    assert(v == ENI_POLICY_DENY);
    PASS("policy_default_deny");
}

static void test_policy_constants(void) {
    assert(ENI_POLICY_MAX_RULES == 64);
    assert(ENI_POLICY_ACTION_MAX == 64);
    PASS("policy_constants");
}

static void test_action_class_enum(void) {
    assert(ENI_ACTION_SAFE == 0);
    assert(ENI_ACTION_CONTROLLED == 1);
    assert(ENI_ACTION_RESTRICTED == 2);
    PASS("action_class_enum");
}

/* ---- Precedence, matching, capacity (real common/src/policy.c) ---- */

/* The first matching rule decides; later rules for the same action are
   stored but never consulted. */
static void test_policy_first_match_wins(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    assert(eni_policy_add_rule(&engine, "arm.move", ENI_POLICY_DENY, ENI_ACTION_RESTRICTED) == ENI_OK);
    assert(eni_policy_add_rule(&engine, "arm.move", ENI_POLICY_ALLOW, ENI_ACTION_SAFE) == ENI_OK);
    assert(engine.count == 2);
    assert(eni_policy_evaluate(&engine, "arm.move") == ENI_POLICY_DENY);

    eni_policy_init(&engine);
    eni_policy_add_rule(&engine, "arm.move", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    eni_policy_add_rule(&engine, "arm.move", ENI_POLICY_DENY, ENI_ACTION_RESTRICTED);
    assert(eni_policy_evaluate(&engine, "arm.move") == ENI_POLICY_ALLOW);

    /* An unrelated earlier rule does not shadow a later match. */
    eni_policy_init(&engine);
    eni_policy_add_rule(&engine, "other", ENI_POLICY_DENY, ENI_ACTION_SAFE);
    eni_policy_add_rule(&engine, "arm.move", ENI_POLICY_CONFIRM, ENI_ACTION_CONTROLLED);
    assert(eni_policy_evaluate(&engine, "arm.move") == ENI_POLICY_CONFIRM);
    PASS("policy_first_match_wins");
}

/* Identical rules are not merged: each one uses a slot. */
static void test_policy_duplicates_take_slots(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    for (int i = 0; i < 3; i++)
        assert(eni_policy_add_rule(&engine, "dup", ENI_POLICY_DENY, ENI_ACTION_SAFE) == ENI_OK);
    assert(engine.count == 3);
    for (int i = 0; i < 3; i++) {
        assert(strcmp(engine.rules[i].action, "dup") == 0);
        assert(engine.rules[i].verdict == ENI_POLICY_DENY);
    }
    assert(eni_policy_evaluate(&engine, "dup") == ENI_POLICY_DENY);
    PASS("policy_duplicates_take_slots");
}

/* add_rule stores the action, verdict and class as given. */
static void test_policy_rule_fields_stored(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_add_rule(&engine, "stim.start", ENI_POLICY_CONFIRM, ENI_ACTION_RESTRICTED);
    assert(strcmp(engine.rules[0].action, "stim.start") == 0);
    assert(engine.rules[0].verdict == ENI_POLICY_CONFIRM);
    assert(engine.rules[0].action_class == ENI_ACTION_RESTRICTED);
    PASS("policy_rule_fields_stored");
}

/* Matching is exact and case-sensitive: no prefixes, no wildcards. */
static void test_policy_exact_match_only(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_set_default_deny(&engine, true);
    eni_policy_add_rule(&engine, "move", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    eni_policy_add_rule(&engine, "*", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    eni_policy_add_rule(&engine, "ui.*", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);

    assert(eni_policy_evaluate(&engine, "move") == ENI_POLICY_ALLOW);
    assert(eni_policy_evaluate(&engine, "move_arm") == ENI_POLICY_DENY);
    assert(eni_policy_evaluate(&engine, "mov") == ENI_POLICY_DENY);
    assert(eni_policy_evaluate(&engine, "Move") == ENI_POLICY_DENY);
    assert(eni_policy_evaluate(&engine, "move ") == ENI_POLICY_DENY);
    /* "*" and "ui.*" are literal action names. */
    assert(eni_policy_evaluate(&engine, "*") == ENI_POLICY_ALLOW);
    assert(eni_policy_evaluate(&engine, "anything") == ENI_POLICY_DENY);
    assert(eni_policy_evaluate(&engine, "ui.*") == ENI_POLICY_ALLOW);
    assert(eni_policy_evaluate(&engine, "ui.click") == ENI_POLICY_DENY);
    PASS("policy_exact_match_only");
}

/* An empty action is an ordinary name: a rule for "" matches only "". */
static void test_policy_empty_action(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    assert(eni_policy_evaluate(&engine, "") == ENI_POLICY_ALLOW);
    assert(eni_policy_add_rule(&engine, "", ENI_POLICY_DENY, ENI_ACTION_SAFE) == ENI_OK);
    assert(eni_policy_evaluate(&engine, "") == ENI_POLICY_DENY);
    assert(eni_policy_evaluate(&engine, "x") == ENI_POLICY_ALLOW);
    PASS("policy_empty_action");
}

/* An explicit rule beats the default either way; the default only
   decides unknown actions, and can be switched back. */
static void test_policy_rule_beats_default(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_add_rule(&engine, "read", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    eni_policy_add_rule(&engine, "write", ENI_POLICY_DENY, ENI_ACTION_CONTROLLED);
    eni_policy_add_rule(&engine, "pair", ENI_POLICY_CONFIRM, ENI_ACTION_CONTROLLED);

    assert(eni_policy_set_default_deny(&engine, true) == ENI_OK);
    assert(eni_policy_evaluate(&engine, "read") == ENI_POLICY_ALLOW);
    assert(eni_policy_evaluate(&engine, "pair") == ENI_POLICY_CONFIRM);
    assert(eni_policy_evaluate(&engine, "unknown") == ENI_POLICY_DENY);

    assert(eni_policy_set_default_deny(&engine, false) == ENI_OK);
    assert(eni_policy_evaluate(&engine, "write") == ENI_POLICY_DENY);
    assert(eni_policy_evaluate(&engine, "unknown") == ENI_POLICY_ALLOW);
    PASS("policy_rule_beats_default");
}

/* init on a used engine drops its rules and the default-deny flag. */
static void test_policy_reinit_clears(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_set_default_deny(&engine, true);
    eni_policy_add_rule(&engine, "x", ENI_POLICY_DENY, ENI_ACTION_SAFE);
    assert(eni_policy_init(&engine) == ENI_OK);
    assert(engine.count == 0);
    assert(!engine.default_deny);
    assert(eni_policy_evaluate(&engine, "x") == ENI_POLICY_ALLOW);
    PASS("policy_reinit_clears");
}

/* All ENI_POLICY_MAX_RULES slots are usable and each rule, the last one
   included, is matched. The next add is refused, leaves the table as it
   was, and the refused action falls to the default. */
static void test_policy_capacity(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_set_default_deny(&engine, true);
    char name[32];
    for (int i = 0; i < ENI_POLICY_MAX_RULES; i++) {
        snprintf(name, sizeof(name), "act.%d", i);
        assert(eni_policy_add_rule(&engine, name, ENI_POLICY_ALLOW, ENI_ACTION_SAFE) == ENI_OK);
    }
    assert(engine.count == ENI_POLICY_MAX_RULES);
    for (int i = 0; i < ENI_POLICY_MAX_RULES; i++) {
        snprintf(name, sizeof(name), "act.%d", i);
        assert(eni_policy_evaluate(&engine, name) == ENI_POLICY_ALLOW);
    }

    assert(eni_policy_add_rule(&engine, "late", ENI_POLICY_ALLOW, ENI_ACTION_SAFE) == ENI_ERR_OVERFLOW);
    assert(engine.count == ENI_POLICY_MAX_RULES);
    assert(eni_policy_evaluate(&engine, "late") == ENI_POLICY_DENY);
    assert(strcmp(engine.rules[ENI_POLICY_MAX_RULES - 1].action, "act.63") == 0);
    assert(eni_policy_evaluate(&engine, "act.63") == ENI_POLICY_ALLOW);
    PASS("policy_capacity");
}

/* An action of ENI_POLICY_ACTION_MAX - 1 characters is stored whole and
   matched exactly: one differing last character is a different action. */
static void test_policy_action_length_boundary(void) {
    char full[ENI_POLICY_ACTION_MAX];
    memset(full, 'a', ENI_POLICY_ACTION_MAX - 1);
    full[ENI_POLICY_ACTION_MAX - 1] = '\0';

    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_policy_set_default_deny(&engine, true);
    assert(eni_policy_add_rule(&engine, full, ENI_POLICY_ALLOW, ENI_ACTION_SAFE) == ENI_OK);
    assert(strlen(engine.rules[0].action) == ENI_POLICY_ACTION_MAX - 1);
    assert(strcmp(engine.rules[0].action, full) == 0);
    assert(eni_policy_evaluate(&engine, full) == ENI_POLICY_ALLOW);

    char other[ENI_POLICY_ACTION_MAX];
    memcpy(other, full, sizeof(other));
    other[ENI_POLICY_ACTION_MAX - 2] = 'b';
    assert(eni_policy_evaluate(&engine, other) == ENI_POLICY_DENY);

    /* One character more: the stored ALLOW prefix does not grant it. */
    char longer[ENI_POLICY_ACTION_MAX + 1];
    memset(longer, 'a', ENI_POLICY_ACTION_MAX);
    longer[ENI_POLICY_ACTION_MAX] = '\0';
    assert(eni_policy_evaluate(&engine, longer) == ENI_POLICY_DENY);
    PASS("policy_action_length_boundary");
}

/* The engine reports a full table as ENI_ERR_OVERFLOW, which the real
   eni_status_str names. */
static void test_policy_status_names(void) {
    eni_policy_engine_t engine;
    eni_policy_init(&engine);
    eni_status_t st = ENI_OK;
    for (int i = 0; i <= ENI_POLICY_MAX_RULES; i++)
        st = eni_policy_add_rule(&engine, "x", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    assert(strcmp(eni_status_str(st), "ERR_OVERFLOW") == 0);
    assert(strcmp(eni_status_str(eni_policy_set_default_deny(NULL, true)), "ERR_INVALID") == 0);
    PASS("policy_status_names");
}

int main(void) {
    printf("=== eni Policy Engine Tests ===\n");
    test_policy_init();
    test_policy_init_null();
    test_policy_add_rule();
    test_policy_add_multiple_rules();
    test_policy_evaluate_allow();
    test_policy_evaluate_deny();
    test_policy_evaluate_confirm();
    test_policy_default_allow();
    test_policy_default_deny();
    test_policy_constants();
    test_action_class_enum();
    test_policy_first_match_wins();
    test_policy_duplicates_take_slots();
    test_policy_rule_fields_stored();
    test_policy_exact_match_only();
    test_policy_empty_action();
    test_policy_rule_beats_default();
    test_policy_reinit_clears();
    test_policy_capacity();
    test_policy_action_length_boundary();
    test_policy_status_names();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
