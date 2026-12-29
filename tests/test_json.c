// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for JSON parser

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/json.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static void test_parse_object(void)
{
    TEST(json_parse_object);
    eni_json_value_t root;
    const char *json = "{\"name\": \"test\", \"value\": 42, \"flag\": true}";
    eni_status_t rc = eni_json_parse(json, &root);
    assert(rc == ENI_OK);
    assert(root.type == ENI_JSON_OBJECT);

    const char *name = eni_json_get_string(&root, "name", NULL);
    assert(name != NULL && strcmp(name, "test") == 0);

    double val = eni_json_get_number(&root, "value", 0.0);
    assert(val == 42.0);

    bool flag = eni_json_get_bool(&root, "flag", false);
    assert(flag == true);

    eni_json_free(&root);
    PASS();
}

static void test_parse_nested(void)
{
    TEST(json_parse_nested);
    const char *json = "{\"dsp\": {\"epoch_size\": 256, \"sample_rate\": 512}}";
    eni_json_value_t root;
    eni_status_t rc = eni_json_parse(json, &root);
    assert(rc == ENI_OK);

    const eni_json_value_t *dsp = eni_json_get(&root, "dsp");
    assert(dsp != NULL && dsp->type == ENI_JSON_OBJECT);

    double epoch = eni_json_get_number(dsp, "epoch_size", 0.0);
    assert(epoch == 256.0);

    eni_json_free(&root);
    PASS();
}

static void test_parse_array(void)
{
    TEST(json_parse_array);
    const char *json = "{\"values\": [1, 2, 3]}";
    eni_json_value_t root;
    eni_status_t rc = eni_json_parse(json, &root);
    assert(rc == ENI_OK);

    const eni_json_value_t *arr = eni_json_get(&root, "values");
    assert(arr != NULL && arr->type == ENI_JSON_ARRAY);
    assert(arr->data.container.count == 3);

    eni_json_free(&root);
    PASS();
}

/* A number is parsed from the run of number characters, and all of it must
 * be a number: "1-2" is not 1, "1.2.3" is not 1.2, and a lone "-" is not 0.
 * Well-formed numbers, exponents included, still parse. */
static void test_parse_rejects_malformed_number(void)
{
    TEST(json_parse_rejects_malformed_number);
    const char *bad[3] = {"{\"a\": 1-2}", "{\"a\": 1.2.3}", "{\"a\": -}"};
    eni_json_value_t root;
    for (int i = 0; i < 3; i++) {
        eni_status_t rc = eni_json_parse(bad[i], &root);
        double a = eni_json_get_number(&root, "a", 0.0);
        eni_json_free(&root);
        if (rc == ENI_OK) {
            char msg[96];
            snprintf(msg, sizeof(msg), "%s accepted as a = %g", bad[i], a);
            FAIL(msg);
            return;
        }
    }
    eni_status_t rc = eni_json_parse("{\"a\": -1.5e+3}", &root);
    double a = eni_json_get_number(&root, "a", 0.0);
    eni_json_free(&root);
    if (rc != ENI_OK || a != -1500.0) { FAIL("-1.5e+3 not parsed"); return; }
    PASS();
}

static void test_parse_null(void)
{
    TEST(json_parse_null);
    const char *json = "{\"empty\": null}";
    eni_json_value_t root;
    eni_status_t rc = eni_json_parse(json, &root);
    assert(rc == ENI_OK);

    const eni_json_value_t *v = eni_json_get(&root, "empty");
    assert(v != NULL && v->type == ENI_JSON_NULL);

    eni_json_free(&root);
    PASS();
}

static void test_parse_escape(void)
{
    TEST(json_parse_escape);
    const char *json = "{\"path\": \"C:\\\\Users\\\\test\"}";
    eni_json_value_t root;
    eni_status_t rc = eni_json_parse(json, &root);
    assert(rc == ENI_OK);

    const char *path = eni_json_get_string(&root, "path", NULL);
    assert(path != NULL && strcmp(path, "C:\\Users\\test") == 0);

    eni_json_free(&root);
    PASS();
}

static void test_parse_unicode_escape(void)
{
    TEST(json_parse_unicode_escape);
    /* "A", "\u00e9" (e acute), "\u20ac" (euro sign) and the surrogate
     * pair "\ud83d\ude00" must come back as UTF-8, not as "u00e9". */
    const char *json = "{\"s\": \"\\u0041\\u00e9\\u20ac\\ud83d\\ude00\"}";
    eni_json_value_t root;
    eni_status_t rc = eni_json_parse(json, &root);
    if (rc != ENI_OK) { FAIL("parse failed"); return; }

    const char *s = eni_json_get_string(&root, "s", NULL);
    const char *want = "A\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80";
    if (s == NULL || strcmp(s, want) != 0) {
        printf("got \"%s\" ", s ? s : "(null)");
        eni_json_free(&root);
        FAIL("\\u escapes not decoded to UTF-8");
        return;
    }
    eni_json_free(&root);
    PASS();
}

/* A string longer than ENI_JSON_MAX_STRING is cut to fit, and the cut must
 * not split a character: 254 ASCII bytes then a raw two-byte "\xc3\xa9"
 * leave room for only one more byte before the terminator. The \uXXXX path
 * already keeps whole characters; raw UTF-8 used to keep the lead byte
 * alone, leaving a string that is not valid UTF-8. */
static void test_parse_truncates_raw_utf8_whole(void)
{
    TEST(json_parse_truncates_raw_utf8_whole);
    char json[ENI_JSON_MAX_STRING + 32];
    int n = snprintf(json, sizeof(json), "{\"s\": \"");
    memset(json + n, 'a', ENI_JSON_MAX_STRING - 2);
    n += ENI_JSON_MAX_STRING - 2;
    snprintf(json + n, sizeof(json) - (size_t)n, "\xc3\xa9\"}");

    eni_json_value_t root;
    eni_status_t rc = eni_json_parse(json, &root);
    if (rc != ENI_OK) { eni_json_free(&root); FAIL("parse failed"); return; }
    const char *s = eni_json_get_string(&root, "s", NULL);
    size_t len = s ? strlen(s) : 0;
    unsigned char last = len ? (unsigned char)s[len - 1] : 0;
    eni_json_free(&root);
    if (len != ENI_JSON_MAX_STRING - 2 || last != 'a') {
        char msg[96];
        snprintf(msg, sizeof(msg), "kept %u bytes ending in 0x%02x (want %d ending in 'a')",
                 (unsigned)len, last, ENI_JSON_MAX_STRING - 2);
        FAIL(msg);
        return;
    }
    PASS();
}

static void test_parse_bad_unicode_escape(void)
{
    TEST(json_parse_bad_unicode_escape);
    eni_json_value_t root;
    /* Not four hex digits, and a lone low surrogate: both are invalid. */
    eni_status_t rc1 = eni_json_parse("{\"s\": \"\\u12G4\"}", &root);
    eni_json_free(&root);
    eni_status_t rc2 = eni_json_parse("{\"s\": \"\\ude00\"}", &root);
    eni_json_free(&root);
    if (rc1 == ENI_OK || rc2 == ENI_OK) { FAIL("invalid \\u escape accepted"); return; }
    PASS();
}

static void test_parse_defaults(void)
{
    TEST(json_get_defaults);
    eni_json_value_t root;
    eni_json_parse("{}", &root);

    assert(strcmp(eni_json_get_string(&root, "missing", "default"), "default") == 0);
    assert(eni_json_get_number(&root, "missing", 99.0) == 99.0);
    assert(eni_json_get_bool(&root, "missing", true) == true);

    eni_json_free(&root);
    PASS();
}

int main(void)
{
    printf("=== JSON Parser Tests ===\n");
    test_parse_object();
    test_parse_nested();
    test_parse_array();
    test_parse_rejects_malformed_number();
    test_parse_null();
    test_parse_escape();
    test_parse_unicode_escape();
    test_parse_truncates_raw_utf8_whole();
    test_parse_bad_unicode_escape();
    test_parse_defaults();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
