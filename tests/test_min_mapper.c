// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// Unit + integration tests for min/src/mapper.c and min/src/tool_bridge.c
// Exercises: mapper add/resolve/dump (capacity, truncation, non-intent
// events, stale call contents), tool bridge init/register/exec (policy
// allow/deny/confirm/default-deny, missing tool, tool errors, no policy),
// and mapper -> bridge dispatch.

#include <stdio.h>
#include <string.h>
#include "eni_min/mapper.h"
#include "eni_min/tool_bridge.h"

static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) \
    do { \
        tests_run++; \
        printf("  TEST %-44s ", #name); \
    } while (0)

#define PASS() \
    do { \
        tests_passed++; \
        printf("[PASS]\n"); \
    } while (0)

#define FAIL(msg) \
    do { \
        tests_failed++; \
        printf("[FAIL] %s\n", msg); \
    } while (0)

/* ---------- helpers ---------- */

static void make_intent(eni_event_t *ev, const char *name)
{
    eni_event_init(ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(ev, name, 0.9f);
}

static int          g_tool_calls;
static char         g_last_tool[ENI_TOOL_NAME_MAX];
static eni_status_t g_tool_rc;

static eni_status_t tool_exec(const eni_tool_call_t *call, eni_tool_result_t *result)
{
    g_tool_calls++;
    snprintf(g_last_tool, sizeof(g_last_tool), "%s", call->tool);
    result->len = (size_t)snprintf(result->data, sizeof(result->data), "ran:%s", call->tool);
    return g_tool_rc;
}

static void reset_tool(void)
{
    g_tool_calls = 0;
    g_last_tool[0] = '\0';
    g_tool_rc = ENI_OK;
}

static eni_status_t register_tool(eni_min_tool_bridge_t *bridge, const char *name)
{
    eni_tool_entry_t entry;
    memset(&entry, 0, sizeof(entry));
    snprintf(entry.name, sizeof(entry.name), "%s", name);
    entry.description = "test tool";
    entry.exec = tool_exec;
    return eni_min_tool_bridge_register(bridge, &entry);
}

/* ================= mapper ================= */

static void test_mapper_init(void)
{
    TEST(mapper_init_clears_state);
    eni_min_mapper_t m;
    memset(&m, 0xAB, sizeof(m));
    if (eni_min_mapper_init(&m) != ENI_OK) { FAIL("init"); return; }
    if (m.count != 0) { FAIL("count != 0"); return; }
    if (m.entries[0].intent[0] != '\0' || m.entries[0].tool[0] != '\0') { FAIL("entries not cleared"); return; }
    if (eni_min_mapper_init(NULL) != ENI_ERR_INVALID) { FAIL("init NULL"); return; }
    PASS();
}

static void test_mapper_add_null_args(void)
{
    TEST(mapper_add_null_args);
    eni_min_mapper_t m;
    eni_min_mapper_init(&m);
    if (eni_min_mapper_add(NULL, "a", "b") != ENI_ERR_INVALID) { FAIL("NULL mapper"); return; }
    if (eni_min_mapper_add(&m, NULL, "b") != ENI_ERR_INVALID) { FAIL("NULL intent"); return; }
    if (eni_min_mapper_add(&m, "a", NULL) != ENI_ERR_INVALID) { FAIL("NULL tool"); return; }
    if (m.count != 0) { FAIL("count changed on invalid add"); return; }
    PASS();
}

static void test_mapper_resolve_multiple(void)
{
    TEST(mapper_resolve_selects_matching_entry);
    eni_min_mapper_t m;
    eni_min_mapper_init(&m);
    eni_min_mapper_add(&m, "move_left", "cursor_left");
    eni_min_mapper_add(&m, "move_right", "cursor_right");
    eni_min_mapper_add(&m, "select", "click");
    if (m.count != 3) { FAIL("count != 3"); return; }

    const char *intents[] = { "select", "move_left", "move_right" };
    const char *tools[]   = { "click", "cursor_left", "cursor_right" };
    for (int i = 0; i < 3; i++) {
        eni_event_t ev;
        eni_tool_call_t call;
        make_intent(&ev, intents[i]);
        if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_OK) { FAIL("resolve"); return; }
        if (strcmp(call.tool, tools[i]) != 0) { FAIL("wrong tool"); return; }
    }

    /* prefix of a mapped intent must not match */
    eni_event_t ev;
    eni_tool_call_t call;
    make_intent(&ev, "move");
    if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_ERR_NOT_FOUND) { FAIL("prefix matched"); return; }
    make_intent(&ev, "move_left_fast");
    if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_ERR_NOT_FOUND) { FAIL("extension matched"); return; }
    PASS();
}

static void test_mapper_resolve_clears_stale_call(void)
{
    TEST(mapper_resolve_clears_stale_call);
    eni_min_mapper_t m;
    eni_min_mapper_init(&m);
    eni_min_mapper_add(&m, "go", "t");

    eni_tool_call_t call;
    memset(&call, 'X', sizeof(call));
    call.arg_count = 5;
    eni_event_t ev;
    make_intent(&ev, "go");
    if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_OK) { FAIL("resolve"); return; }
    if (strcmp(call.tool, "t") != 0) { FAIL("tool not exactly 't'"); return; }
    if (call.arg_count != 0) { FAIL("stale arg_count"); return; }
    if (call.args[0].key != NULL) { FAIL("stale args"); return; }

    /* NOT_FOUND also leaves no stale tool name behind */
    memset(&call, 'X', sizeof(call));
    make_intent(&ev, "other");
    if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_ERR_NOT_FOUND) { FAIL("not found"); return; }
    if (call.tool[0] != '\0') { FAIL("stale tool after NOT_FOUND"); return; }
    PASS();
}

static void test_mapper_resolve_invalid(void)
{
    TEST(mapper_resolve_invalid_args_and_type);
    eni_min_mapper_t m;
    eni_min_mapper_init(&m);
    eni_min_mapper_add(&m, "go", "t");
    eni_event_t ev;
    eni_tool_call_t call;
    make_intent(&ev, "go");
    if (eni_min_mapper_resolve(NULL, &ev, &call) != ENI_ERR_INVALID) { FAIL("NULL mapper"); return; }
    if (eni_min_mapper_resolve(&m, NULL, &call) != ENI_ERR_INVALID) { FAIL("NULL ev"); return; }
    if (eni_min_mapper_resolve(&m, &ev, NULL) != ENI_ERR_INVALID) { FAIL("NULL call"); return; }

    /* a non-intent event whose payload happens to carry a mapped name */
    eni_event_t raw;
    memset(&raw, 0, sizeof(raw));
    raw.type = ENI_EVENT_FEATURES;
    snprintf(raw.payload.intent.name, sizeof(raw.payload.intent.name), "go");
    if (eni_min_mapper_resolve(&m, &raw, &call) != ENI_ERR_INVALID) { FAIL("non-intent resolved"); return; }
    PASS();
}

static void test_mapper_empty(void)
{
    TEST(mapper_empty_not_found);
    eni_min_mapper_t m;
    eni_min_mapper_init(&m);
    eni_event_t ev;
    eni_tool_call_t call;
    make_intent(&ev, "go");
    if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_ERR_NOT_FOUND) { FAIL("empty mapper"); return; }
    PASS();
}

static void test_mapper_capacity(void)
{
    TEST(mapper_capacity_overflow);
    eni_min_mapper_t m;
    eni_min_mapper_init(&m);
    char intent[32], tool[32];
    for (int i = 0; i < ENI_MAPPER_MAX_ENTRIES; i++) {
        snprintf(intent, sizeof(intent), "intent_%d", i);
        snprintf(tool, sizeof(tool), "tool_%d", i);
        if (eni_min_mapper_add(&m, intent, tool) != ENI_OK) { FAIL("add within capacity"); return; }
    }
    if (m.count != ENI_MAPPER_MAX_ENTRIES) { FAIL("count != max"); return; }
    if (eni_min_mapper_add(&m, "extra", "extra_tool") != ENI_ERR_OVERFLOW) { FAIL("no overflow"); return; }
    if (m.count != ENI_MAPPER_MAX_ENTRIES) { FAIL("count changed on overflow"); return; }

    /* last entry still resolves; overflowed one does not */
    eni_event_t ev;
    eni_tool_call_t call;
    snprintf(intent, sizeof(intent), "intent_%d", ENI_MAPPER_MAX_ENTRIES - 1);
    make_intent(&ev, intent);
    if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_OK) { FAIL("last entry"); return; }
    snprintf(tool, sizeof(tool), "tool_%d", ENI_MAPPER_MAX_ENTRIES - 1);
    if (strcmp(call.tool, tool) != 0) { FAIL("last entry tool"); return; }
    make_intent(&ev, "extra");
    if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_ERR_NOT_FOUND) { FAIL("overflow entry stored"); return; }
    PASS();
}

static void test_mapper_truncation(void)
{
    TEST(mapper_truncates_long_names);
    eni_min_mapper_t m;
    eni_min_mapper_init(&m);
    char long_intent[ENI_EVENT_INTENT_MAX + 20];
    char long_tool[ENI_TOOL_NAME_MAX + 20];
    memset(long_intent, 'i', sizeof(long_intent) - 1);
    long_intent[sizeof(long_intent) - 1] = '\0';
    memset(long_tool, 't', sizeof(long_tool) - 1);
    long_tool[sizeof(long_tool) - 1] = '\0';

    if (eni_min_mapper_add(&m, long_intent, long_tool) != ENI_OK) { FAIL("add"); return; }
    if (strlen(m.entries[0].intent) != ENI_EVENT_INTENT_MAX - 1) { FAIL("intent not truncated"); return; }
    if (strlen(m.entries[0].tool) != ENI_TOOL_NAME_MAX - 1) { FAIL("tool not truncated"); return; }

    /* the event API truncates the same way, so the long intent still resolves */
    eni_event_t ev;
    eni_tool_call_t call;
    make_intent(&ev, long_intent);
    if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_OK) { FAIL("truncated intent not resolved"); return; }
    if (strlen(call.tool) != ENI_TOOL_NAME_MAX - 1) { FAIL("call tool length"); return; }
    if (strncmp(call.tool, long_tool, ENI_TOOL_NAME_MAX - 1) != 0) { FAIL("call tool content"); return; }
    PASS();
}

static void test_mapper_dump(void)
{
    TEST(mapper_dump_smoke);
    eni_min_mapper_t m;
    eni_min_mapper_init(&m);
    eni_min_mapper_add(&m, "go", "t");
    eni_min_mapper_dump(&m);
    eni_min_mapper_dump(NULL);
    PASS();
}

/* ================= tool bridge ================= */

static void test_bridge_init(void)
{
    TEST(bridge_init);
    eni_min_tool_bridge_t b;
    eni_policy_engine_t pol;
    eni_policy_init(&pol);
    memset(&b, 0xCD, sizeof(b));
    if (eni_min_tool_bridge_init(&b, &pol) != ENI_OK) { FAIL("init"); return; }
    if (b.policy != &pol) { FAIL("policy not stored"); return; }
    if (b.registry.count != 0) { FAIL("registry not empty"); return; }
    if (eni_min_tool_bridge_init(&b, NULL) != ENI_OK) { FAIL("init NULL policy"); return; }
    if (b.policy != NULL) { FAIL("policy not cleared"); return; }
    if (eni_min_tool_bridge_init(NULL, &pol) != ENI_ERR_INVALID) { FAIL("init NULL bridge"); return; }
    PASS();
}

static void test_bridge_register_invalid(void)
{
    TEST(bridge_register_invalid);
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, NULL);
    eni_tool_entry_t entry;
    memset(&entry, 0, sizeof(entry));
    snprintf(entry.name, sizeof(entry.name), "noexec");
    if (eni_min_tool_bridge_register(NULL, &entry) != ENI_ERR_INVALID) { FAIL("NULL bridge"); return; }
    if (eni_min_tool_bridge_register(&b, NULL) != ENI_ERR_INVALID) { FAIL("NULL entry"); return; }
    if (eni_min_tool_bridge_register(&b, &entry) != ENI_ERR_INVALID) { FAIL("NULL exec accepted"); return; }
    if (b.registry.count != 0) { FAIL("count changed"); return; }
    PASS();
}

static void test_bridge_exec_invalid(void)
{
    TEST(bridge_exec_invalid_args);
    reset_tool();
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, NULL);
    register_tool(&b, "t");
    eni_tool_call_t call;
    eni_tool_result_t res;
    memset(&call, 0, sizeof(call));
    snprintf(call.tool, sizeof(call.tool), "t");
    if (eni_min_tool_bridge_exec(NULL, &call, &res) != ENI_ERR_INVALID) { FAIL("NULL bridge"); return; }
    if (eni_min_tool_bridge_exec(&b, NULL, &res) != ENI_ERR_INVALID) { FAIL("NULL call"); return; }
    if (eni_min_tool_bridge_exec(&b, &call, NULL) != ENI_ERR_INVALID) { FAIL("NULL result"); return; }
    if (g_tool_calls != 0) { FAIL("tool ran on invalid args"); return; }
    PASS();
}

static void test_bridge_exec_allowed(void)
{
    TEST(bridge_exec_allowed);
    reset_tool();
    eni_policy_engine_t pol;
    eni_policy_init(&pol);
    eni_policy_add_rule(&pol, "t", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, &pol);
    if (register_tool(&b, "t") != ENI_OK) { FAIL("register"); return; }

    eni_tool_call_t call;
    eni_tool_result_t res;
    memset(&call, 0, sizeof(call));
    snprintf(call.tool, sizeof(call.tool), "t");
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_OK) { FAIL("exec"); return; }
    if (g_tool_calls != 1 || strcmp(g_last_tool, "t") != 0) { FAIL("tool not called"); return; }
    if (res.status != ENI_OK) { FAIL("result status"); return; }
    if (strcmp(res.data, "ran:t") != 0) { FAIL("result data"); return; }
    PASS();
}

static void test_bridge_exec_denied(void)
{
    TEST(bridge_exec_policy_denied);
    reset_tool();
    eni_policy_engine_t pol;
    eni_policy_init(&pol);
    eni_policy_add_rule(&pol, "rm_rf", ENI_POLICY_DENY, ENI_ACTION_RESTRICTED);
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, &pol);
    register_tool(&b, "rm_rf");
    register_tool(&b, "t");

    eni_tool_call_t call;
    eni_tool_result_t res;
    memset(&call, 0, sizeof(call));
    memset(&res, 0, sizeof(res));
    snprintf(call.tool, sizeof(call.tool), "rm_rf");
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_ERR_POLICY_DENIED) { FAIL("deny not enforced"); return; }
    if (res.status != ENI_ERR_POLICY_DENIED) { FAIL("result status not POLICY_DENIED"); return; }
    if (g_tool_calls != 0) { FAIL("denied tool executed"); return; }

    /* other tools fall through to the default (allow) */
    snprintf(call.tool, sizeof(call.tool), "t");
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_OK) { FAIL("unlisted tool"); return; }
    if (g_tool_calls != 1) { FAIL("unlisted tool not executed"); return; }
    PASS();
}

static void test_bridge_exec_default_deny(void)
{
    TEST(bridge_exec_default_deny);
    reset_tool();
    eni_policy_engine_t pol;
    eni_policy_init(&pol);
    eni_policy_set_default_deny(&pol, true);
    eni_policy_add_rule(&pol, "ok_tool", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, &pol);
    register_tool(&b, "ok_tool");
    register_tool(&b, "other");

    eni_tool_call_t call;
    eni_tool_result_t res;
    memset(&call, 0, sizeof(call));
    snprintf(call.tool, sizeof(call.tool), "other");
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_ERR_POLICY_DENIED) { FAIL("default deny ignored"); return; }
    if (g_tool_calls != 0) { FAIL("tool executed under default deny"); return; }
    snprintf(call.tool, sizeof(call.tool), "ok_tool");
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_OK) { FAIL("allow rule ignored"); return; }
    if (g_tool_calls != 1) { FAIL("allowed tool not executed"); return; }
    PASS();
}

static void test_bridge_policy_is_live(void)
{
    TEST(bridge_policy_rules_added_after_init);
    reset_tool();
    eni_policy_engine_t pol;
    eni_policy_init(&pol);
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, &pol);
    register_tool(&b, "t");
    eni_policy_add_rule(&pol, "t", ENI_POLICY_DENY, ENI_ACTION_RESTRICTED);

    eni_tool_call_t call;
    eni_tool_result_t res;
    memset(&call, 0, sizeof(call));
    snprintf(call.tool, sizeof(call.tool), "t");
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_ERR_POLICY_DENIED) { FAIL("later rule ignored"); return; }
    if (g_tool_calls != 0) { FAIL("tool executed"); return; }
    PASS();
}

static void test_bridge_exec_confirm(void)
{
    TEST(bridge_exec_confirm_proceeds_in_min);
    reset_tool();
    eni_policy_engine_t pol;
    eni_policy_init(&pol);
    eni_policy_add_rule(&pol, "t", ENI_POLICY_CONFIRM, ENI_ACTION_CONTROLLED);
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, &pol);
    register_tool(&b, "t");

    eni_tool_call_t call;
    eni_tool_result_t res;
    memset(&call, 0, sizeof(call));
    snprintf(call.tool, sizeof(call.tool), "t");
    /* min mode has no confirmation channel; tool_bridge.c logs and proceeds */
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_OK) { FAIL("confirm verdict"); return; }
    if (g_tool_calls != 1) { FAIL("tool not executed"); return; }
    PASS();
}

static void test_bridge_exec_no_policy(void)
{
    TEST(bridge_exec_without_policy);
    reset_tool();
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, NULL);
    register_tool(&b, "t");
    eni_tool_call_t call;
    eni_tool_result_t res;
    memset(&call, 0, sizeof(call));
    snprintf(call.tool, sizeof(call.tool), "t");
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_OK) { FAIL("exec"); return; }
    if (g_tool_calls != 1) { FAIL("tool not executed"); return; }
    PASS();
}

static void test_bridge_exec_missing_tool(void)
{
    TEST(bridge_exec_missing_tool);
    reset_tool();
    eni_policy_engine_t pol;
    eni_policy_init(&pol);
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, &pol);
    register_tool(&b, "t");
    eni_tool_call_t call;
    eni_tool_result_t res;
    memset(&call, 0, sizeof(call));
    snprintf(call.tool, sizeof(call.tool), "nope");
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_ERR_NOT_FOUND) { FAIL("missing tool"); return; }
    if (g_tool_calls != 0) { FAIL("some tool executed"); return; }
    PASS();
}

static void test_bridge_exec_tool_error(void)
{
    TEST(bridge_exec_tool_error_propagates);
    reset_tool();
    g_tool_rc = ENI_ERR_IO;
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, NULL);
    register_tool(&b, "t");
    eni_tool_call_t call;
    eni_tool_result_t res;
    memset(&call, 0, sizeof(call));
    snprintf(call.tool, sizeof(call.tool), "t");
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_ERR_IO) { FAIL("error not propagated"); return; }
    if (res.status != ENI_ERR_IO) { FAIL("result status"); return; }
    if (g_tool_calls != 1) { FAIL("tool not called"); return; }
    PASS();
}

/* ================= integration ================= */

static void test_mapper_to_bridge(void)
{
    TEST(mapper_resolve_then_bridge_exec);
    reset_tool();
    eni_policy_engine_t pol;
    eni_policy_init(&pol);
    eni_policy_add_rule(&pol, "power_off", ENI_POLICY_DENY, ENI_ACTION_RESTRICTED);
    eni_min_mapper_t m;
    eni_min_mapper_init(&m);
    eni_min_mapper_add(&m, "move_left", "cursor_left");
    eni_min_mapper_add(&m, "sleep", "power_off");
    eni_min_tool_bridge_t b;
    eni_min_tool_bridge_init(&b, &pol);
    register_tool(&b, "cursor_left");
    register_tool(&b, "power_off");

    eni_event_t ev;
    eni_tool_call_t call;
    eni_tool_result_t res;
    make_intent(&ev, "move_left");
    if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_OK) { FAIL("resolve move_left"); return; }
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_OK) { FAIL("exec cursor_left"); return; }
    if (strcmp(g_last_tool, "cursor_left") != 0) { FAIL("wrong tool"); return; }

    make_intent(&ev, "sleep");
    if (eni_min_mapper_resolve(&m, &ev, &call) != ENI_OK) { FAIL("resolve sleep"); return; }
    if (eni_min_tool_bridge_exec(&b, &call, &res) != ENI_ERR_POLICY_DENIED) { FAIL("power_off not denied"); return; }
    if (g_tool_calls != 1) { FAIL("denied tool executed"); return; }
    PASS();
}

/* ---------- main ---------- */

int main(void)
{
    printf("=== min/mapper.c + min/tool_bridge.c Tests ===\n\n");

    test_mapper_init();
    test_mapper_add_null_args();
    test_mapper_resolve_multiple();
    test_mapper_resolve_clears_stale_call();
    test_mapper_resolve_invalid();
    test_mapper_empty();
    test_mapper_capacity();
    test_mapper_truncation();
    test_mapper_dump();

    test_bridge_init();
    test_bridge_register_invalid();
    test_bridge_exec_invalid();
    test_bridge_exec_allowed();
    test_bridge_exec_denied();
    test_bridge_exec_default_deny();
    test_bridge_policy_is_live();
    test_bridge_exec_confirm();
    test_bridge_exec_no_policy();
    test_bridge_exec_missing_tool();
    test_bridge_exec_tool_error();

    test_mapper_to_bridge();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);

    return tests_failed > 0 ? 1 : 0;
}
