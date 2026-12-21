// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_tool_call.c
 * @brief Unit tests for the tool registry: register bounds, name
 *        truncation, exact-match lookup and exec dispatch/result handling.
 */

#include <stdio.h>
#include <string.h>
#include "eni/tool_call.h"

static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) \
    do { \
        tests_run++; \
        printf("  TEST %-45s ", #name); \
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

#define CHECK(cond, msg) \
    do { if (!(cond)) { FAIL(msg); return; } } while (0)

static eni_tool_registry_t g_reg;

/* ---- Tool implementations used by the tests ---- */

static int g_calls_a;
static int g_calls_b;
static const eni_tool_call_t *g_seen_call;

static eni_status_t tool_a(const eni_tool_call_t *call, eni_tool_result_t *result)
{
    g_calls_a++;
    g_seen_call = call;
    /* Echo "<tool>:<first arg value>" so the test can see what was passed. */
    const char *v = (call->arg_count > 0 && call->args[0].value) ? call->args[0].value : "";
    int n = snprintf(result->data, sizeof(result->data), "%s:%s", call->tool, v);
    result->len = (size_t)n;
    return ENI_OK;
}

static eni_status_t tool_b(const eni_tool_call_t *call, eni_tool_result_t *result)
{
    (void)call;
    (void)result;
    g_calls_b++;
    return ENI_OK;
}

static eni_status_t tool_fails(const eni_tool_call_t *call, eni_tool_result_t *result)
{
    (void)call;
    snprintf(result->data, sizeof(result->data), "boom");
    result->len = 4;
    return ENI_ERR_RUNTIME;
}

static void make_entry(eni_tool_entry_t *e, const char *name, const char *desc,
                       eni_tool_exec_fn fn)
{
    memset(e, 0, sizeof(*e));
    snprintf(e->name, sizeof(e->name), "%s", name);
    e->description = desc;
    e->exec = fn;
}

static void make_call(eni_tool_call_t *c, const char *tool)
{
    memset(c, 0, sizeof(*c));
    snprintf(c->tool, sizeof(c->tool), "%s", tool);
}

/* ---- Tests ---- */

static void test_init(void)
{
    TEST(init_resets_registry);
    eni_tool_entry_t e;
    make_entry(&e, "a", NULL, tool_a);
    CHECK(eni_tool_registry_init(&g_reg) == ENI_OK, "init");
    CHECK(eni_tool_register(&g_reg, &e) == ENI_OK, "register");
    CHECK(eni_tool_registry_init(&g_reg) == ENI_OK, "re-init");
    CHECK(g_reg.count == 0, "count not reset");
    CHECK(eni_tool_find(&g_reg, "a") == NULL, "tool survived re-init");
    CHECK(eni_tool_registry_init(NULL) == ENI_ERR_INVALID, "init NULL");
    PASS();
}

static void test_register_invalid(void)
{
    TEST(register_invalid_args);
    eni_tool_entry_t e;
    make_entry(&e, "a", "desc", tool_a);
    CHECK(eni_tool_registry_init(&g_reg) == ENI_OK, "init");
    CHECK(eni_tool_register(NULL, &e) == ENI_ERR_INVALID, "NULL reg");
    CHECK(eni_tool_register(&g_reg, NULL) == ENI_ERR_INVALID, "NULL entry");
    e.exec = NULL;
    CHECK(eni_tool_register(&g_reg, &e) == ENI_ERR_INVALID, "NULL exec accepted");
    CHECK(g_reg.count == 0, "failed register changed count");
    PASS();
}

static void test_register_capacity(void)
{
    TEST(register_capacity_overflow);
    eni_tool_entry_t e;
    char name[32];
    CHECK(eni_tool_registry_init(&g_reg) == ENI_OK, "init");
    for (int i = 0; i < ENI_TOOL_REGISTRY_MAX; i++) {
        snprintf(name, sizeof(name), "tool.%d", i);
        make_entry(&e, name, NULL, tool_b);
        CHECK(eni_tool_register(&g_reg, &e) == ENI_OK, "register below capacity");
    }
    CHECK(g_reg.count == ENI_TOOL_REGISTRY_MAX, "count != max");
    make_entry(&e, "one.too.many", NULL, tool_b);
    CHECK(eni_tool_register(&g_reg, &e) == ENI_ERR_OVERFLOW, "register past max");
    CHECK(g_reg.count == ENI_TOOL_REGISTRY_MAX, "count changed on overflow");
    CHECK(eni_tool_find(&g_reg, "one.too.many") == NULL, "overflowed tool findable");
    /* First and last registered tools are both findable. */
    CHECK(eni_tool_find(&g_reg, "tool.0") != NULL, "first tool lost");
    snprintf(name, sizeof(name), "tool.%d", ENI_TOOL_REGISTRY_MAX - 1);
    CHECK(eni_tool_find(&g_reg, name) != NULL, "last tool lost");
    PASS();
}

static void test_register_copies_entry(void)
{
    TEST(register_copies_entry);
    eni_tool_entry_t e;
    make_entry(&e, "copy.me", "copied", tool_a);
    CHECK(eni_tool_registry_init(&g_reg) == ENI_OK, "init");
    CHECK(eni_tool_register(&g_reg, &e) == ENI_OK, "register");
    /* The caller's entry may be reused after registering. */
    make_entry(&e, "other", "changed", tool_b);
    eni_tool_entry_t *f = eni_tool_find(&g_reg, "copy.me");
    CHECK(f != NULL, "registered name not found after caller reused entry");
    CHECK(f->exec == tool_a, "exec not copied");
    CHECK(f->description && strcmp(f->description, "copied") == 0, "description not kept");
    CHECK(eni_tool_find(&g_reg, "other") == NULL, "registry aliases caller entry");
    PASS();
}

static void test_register_long_name(void)
{
    TEST(register_max_length_name);
    eni_tool_entry_t e;
    char longest[ENI_TOOL_NAME_MAX];
    memset(longest, 'n', sizeof(longest) - 1);
    longest[sizeof(longest) - 1] = '\0'; /* 63 chars: the longest name that fits */
    make_entry(&e, longest, NULL, tool_b);
    CHECK(eni_tool_registry_init(&g_reg) == ENI_OK, "init");
    CHECK(eni_tool_register(&g_reg, &e) == ENI_OK, "register");
    eni_tool_entry_t *f = eni_tool_find(&g_reg, longest);
    CHECK(f != NULL, "63-char name not found");
    CHECK(strlen(f->name) == ENI_TOOL_NAME_MAX - 1, "stored name length");
    PASS();
}

static void test_find_exact_match(void)
{
    TEST(find_exact_match_only);
    eni_tool_entry_t e;
    CHECK(eni_tool_registry_init(&g_reg) == ENI_OK, "init");
    make_entry(&e, "motor.move", NULL, tool_a);
    CHECK(eni_tool_register(&g_reg, &e) == ENI_OK, "register a");
    make_entry(&e, "motor.stop", NULL, tool_b);
    CHECK(eni_tool_register(&g_reg, &e) == ENI_OK, "register b");

    eni_tool_entry_t *f = eni_tool_find(&g_reg, "motor.stop");
    CHECK(f == &g_reg.tools[1] && f->exec == tool_b, "wrong entry returned");
    CHECK(eni_tool_find(&g_reg, "motor") == NULL, "prefix matched");
    CHECK(eni_tool_find(&g_reg, "motor.move.fast") == NULL, "longer name matched");
    CHECK(eni_tool_find(&g_reg, "MOTOR.MOVE") == NULL, "case-insensitive match");
    CHECK(eni_tool_find(&g_reg, "") == NULL, "empty name matched");
    CHECK(eni_tool_find(&g_reg, NULL) == NULL, "NULL name");
    CHECK(eni_tool_find(NULL, "motor.move") == NULL, "NULL reg");
    PASS();
}

static void test_exec_dispatch(void)
{
    TEST(exec_dispatches_and_clears_result);
    eni_tool_entry_t e;
    CHECK(eni_tool_registry_init(&g_reg) == ENI_OK, "init");
    make_entry(&e, "echo", NULL, tool_a);
    CHECK(eni_tool_register(&g_reg, &e) == ENI_OK, "register a");
    make_entry(&e, "noop", NULL, tool_b);
    CHECK(eni_tool_register(&g_reg, &e) == ENI_OK, "register b");

    eni_tool_call_t call;
    make_call(&call, "echo");
    call.args[0].key = "speed";
    call.args[0].value = "fast";
    call.arg_count = 1;

    static eni_tool_result_t result;
    g_calls_a = g_calls_b = 0;
    CHECK(eni_tool_exec(&g_reg, &call, &result) == ENI_OK, "exec echo");
    CHECK(g_calls_a == 1 && g_calls_b == 0, "wrong tool dispatched");
    CHECK(g_seen_call == &call, "call not passed through");
    CHECK(strcmp(result.data, "echo:fast") == 0 && result.len == 9, "tool output lost");
    CHECK(result.status == ENI_OK, "result.status");

    /* A tool that writes nothing must not leave the previous output behind. */
    memset(&result, 0x41, sizeof(result));
    make_call(&call, "noop");
    CHECK(eni_tool_exec(&g_reg, &call, &result) == ENI_OK, "exec noop");
    CHECK(g_calls_b == 1, "noop not called");
    CHECK(result.data[0] == '\0' && result.len == 0, "result not cleared before exec");
    CHECK(result.status == ENI_OK, "status not set");
    CHECK(result.latency_ms < 60000u, "implausible latency for an instant tool");
    PASS();
}

static void test_exec_errors(void)
{
    TEST(exec_errors_and_tool_failure);
    eni_tool_entry_t e;
    CHECK(eni_tool_registry_init(&g_reg) == ENI_OK, "init");
    make_entry(&e, "fails", NULL, tool_fails);
    CHECK(eni_tool_register(&g_reg, &e) == ENI_OK, "register");

    eni_tool_call_t call;
    static eni_tool_result_t result;
    make_call(&call, "fails");

    CHECK(eni_tool_exec(NULL, &call, &result) == ENI_ERR_INVALID, "NULL reg");
    CHECK(eni_tool_exec(&g_reg, NULL, &result) == ENI_ERR_INVALID, "NULL call");
    CHECK(eni_tool_exec(&g_reg, &call, NULL) == ENI_ERR_INVALID, "NULL result");

    /* The tool's own failure is returned and recorded in the result. */
    CHECK(eni_tool_exec(&g_reg, &call, &result) == ENI_ERR_RUNTIME, "tool error not returned");
    CHECK(result.status == ENI_ERR_RUNTIME, "tool error not recorded in result");
    CHECK(strcmp(result.data, "boom") == 0, "tool output on failure lost");

    make_call(&call, "missing");
    CHECK(eni_tool_exec(&g_reg, &call, &result) == ENI_ERR_NOT_FOUND, "unknown tool");
    PASS();
}

int main(void)
{
    printf("=== ENI Tool Registry Tests ===\n\n");

    test_init();
    test_register_invalid();
    test_register_capacity();
    test_register_copies_entry();
    test_register_long_name();
    test_find_exact_match();
    test_exec_dispatch();
    test_exec_errors();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);

    return tests_failed > 0 ? 1 : 0;
}
