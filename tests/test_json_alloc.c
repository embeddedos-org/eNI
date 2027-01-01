// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Allocation accounting for the JSON parser's error paths. json.c is compiled
// into this test with calloc/free routed through counters, so a leak shows up
// as a non-zero live count on any compiler, without a sanitizer.
//
// eni_profile_load() and eni_config_load_file() come from eni_common and call
// the eni_json_* defined here, so their parse-error paths are counted too.

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <assert.h>

static long g_live; /* blocks allocated by json.c and not yet freed */

static void *counting_calloc(size_t n, size_t size)
{
    void *p = calloc(n, size);
    if (p) g_live++;
    return p;
}

static void counting_free(void *p)
{
    if (p) g_live--;
    free(p);
}

#define calloc(n, size) counting_calloc((n), (size))
#define free(p)         counting_free(p)
#include "../common/src/json.c"
#undef calloc
#undef free

#include "eni/config.h"
#ifdef ENI_HAS_SESSION
#include "eni/profile.h"
#endif

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* Malformed inputs whose error is raised inside a nested container that has
 * already allocated its children array. */
static const char *const k_bad[] = {
    "{\"a\":{\"b\":1,}}",
    "[[1,2],[3,",
    "{\"a\":[1,2,]}",
    "{\"a\":{\"b\":{\"c\":[1,}}}",
    "[{\"k\":tru}]",
};

/* eni_json_parse() must leave nothing allocated when it fails, whether or
 * not the caller then calls eni_json_free(). */
static void test_parse_error_frees_partial_tree(void)
{
    TEST(json_parse_error_frees_partial_tree);
    for (size_t i = 0; i < sizeof(k_bad) / sizeof(k_bad[0]); i++) {
        eni_json_value_t root;
        g_live = 0;
        eni_status_t rc = eni_json_parse(k_bad[i], &root);
        if (rc == ENI_OK) { FAIL(k_bad[i]); return; }
        if (g_live != 0) {
            char msg[128];
            snprintf(msg, sizeof(msg), "%ld block(s) live after failed parse of %s", g_live, k_bad[i]);
            FAIL(msg);
            return;
        }
        /* Callers such as eni_config_load_file() still free after an error;
         * that must stay a harmless no-op. */
        eni_json_free(&root);
        if (g_live != 0) { FAIL("eni_json_free after a failed parse changed the count"); return; }
    }
    PASS();
}

/* More than ENI_JSON_MAX_CHILDREN members: the overflow path must not leak
 * the children (including nested ones) parsed before the limit. */
static void test_overflow_frees_children(void)
{
    TEST(json_overflow_frees_children);
    static char buf[8192];
    size_t n = 0;
    buf[n++] = '{';
    for (int i = 0; i <= ENI_JSON_MAX_CHILDREN; i++) {
        /* Keep one byte spare for the closing brace. */
        size_t room = sizeof(buf) - n - 1;
        int w = snprintf(buf + n, room, "%s\"k%d\":[%d]", i ? "," : "", i, i);
        if (w < 0 || (size_t)w >= room) { FAIL("fixture buffer too small"); return; }
        n += (size_t)w;
    }
    buf[n++] = '}';
    buf[n] = '\0';

    eni_json_value_t root;
    g_live = 0;
    eni_status_t rc = eni_json_parse(buf, &root);
    eni_json_free(&root);
    if (rc != ENI_ERR_OVERFLOW) { FAIL("expected ENI_ERR_OVERFLOW"); return; }
    if (g_live != 0) { FAIL("children leaked on overflow"); return; }
    PASS();
}

/* A successful parse still allocates and frees symmetrically. */
static void test_success_balanced(void)
{
    TEST(json_success_balanced);
    eni_json_value_t root;
    g_live = 0;
    eni_status_t rc = eni_json_parse("{\"a\":{\"b\":[1,{\"c\":2}]},\"d\":[]}", &root);
    if (rc != ENI_OK) { FAIL("parse failed"); return; }
    if (g_live == 0) { FAIL("counter not wired to json.c"); eni_json_free(&root); return; }
    eni_json_free(&root);
    if (g_live != 0) { FAIL("leak after successful parse"); return; }
    PASS();
}

static int write_file(const char *path, const char *text)
{
    FILE *fp = fopen(path, "w");
    if (!fp) return 0;
    fputs(text, fp);
    fclose(fp);
    return 1;
}

/* Without an input string root must be reset as well: callers may hand in an
 * uninitialised value and free it after the error. */
static void test_null_input_resets_root(void)
{
    TEST(json_null_input_resets_root);
    eni_json_value_t root;
    memset(&root, 0xA5, sizeof(root));
    g_live = 0;
    if (eni_json_parse(NULL, &root) != ENI_ERR_INVALID) { FAIL("expected ENI_ERR_INVALID"); return; }
    if (root.type != ENI_JSON_NULL) { FAIL("root was left as it was"); return; }
    eni_json_free(&root);
    if (g_live != 0) { FAIL("eni_json_free changed the count"); return; }
    if (eni_json_parse("{}", NULL) != ENI_ERR_INVALID) { FAIL("NULL root accepted"); return; }
    PASS();
}

#ifdef ENI_HAS_SESSION /* profile.c is only built with ENI_BUILD_SESSION */
/* eni_profile_load() returned the parse error without freeing the tree. */
static void test_profile_load_parse_error_no_leak(void)
{
    TEST(profile_load_parse_error_no_leak);
    /* Relative path: ctest runs this in the build tree. */
    const char *path = "eni_test_json_alloc_profile.json";
    if (!write_file(path, "{\"user_id\":\"u\",\"channel_gains\":[1,2,]}")) { FAIL("cannot write fixture"); return; }

    eni_profile_t profile;
    g_live = 0;
    eni_status_t rc = eni_profile_load(&profile, path);
    remove(path);
    if (rc == ENI_OK) { FAIL("malformed profile loaded"); return; }
    if (g_live != 0) { FAIL("profile load leaked the partial tree"); return; }
    PASS();
}

#endif

static void test_config_load_parse_error_no_leak(void)
{
    TEST(config_load_parse_error_no_leak);
    const char *path = "eni_test_json_alloc_config.json";
    if (!write_file(path, "{\"dsp\":{\"epoch_size\":256,}}")) { FAIL("cannot write fixture"); return; }

    eni_config_t cfg;
    g_live = 0;
    eni_status_t rc = eni_config_load_file(&cfg, path);
    remove(path);
    if (rc == ENI_OK) { FAIL("malformed config loaded"); return; }
    if (g_live != 0) { FAIL("config load leaked the partial tree"); return; }
    PASS();
}

int main(void)
{
    printf("=== JSON Allocation Tests ===\n");
    test_success_balanced();
    test_parse_error_frees_partial_tree();
    test_overflow_frees_children();
    test_null_input_resets_root();
#ifdef ENI_HAS_SESSION
    test_profile_load_parse_error_no_leak();
#endif
    test_config_load_parse_error_no_leak();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
