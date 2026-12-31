// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// Coverage tests for common/src/types.c
// Exercises: all 15 eni_status_str switch cases + default + eni_timestamp_now

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <limits.h>
#include "eni/common.h"

static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) \
    do { \
        tests_run++; \
        printf("  TEST %-40s ", #name); \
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

/* ---------- eni_status_str: every case ---------- */

static void test_status_str_ok(void)
{
    TEST(status_str_ok);
    if (strcmp(eni_status_str(ENI_OK), "OK") != 0) { FAIL("ENI_OK"); return; }
    PASS();
}

static void test_status_str_nomem(void)
{
    TEST(status_str_nomem);
    if (strcmp(eni_status_str(ENI_ERR_NOMEM), "ERR_NOMEM") != 0) { FAIL("NOMEM"); return; }
    PASS();
}

static void test_status_str_invalid(void)
{
    TEST(status_str_invalid);
    if (strcmp(eni_status_str(ENI_ERR_INVALID), "ERR_INVALID") != 0) { FAIL("INVALID"); return; }
    PASS();
}

static void test_status_str_not_found(void)
{
    TEST(status_str_not_found);
    if (strcmp(eni_status_str(ENI_ERR_NOT_FOUND), "ERR_NOT_FOUND") != 0) { FAIL("NOT_FOUND"); return; }
    PASS();
}

static void test_status_str_io(void)
{
    TEST(status_str_io);
    if (strcmp(eni_status_str(ENI_ERR_IO), "ERR_IO") != 0) { FAIL("IO"); return; }
    PASS();
}

static void test_status_str_timeout(void)
{
    TEST(status_str_timeout);
    if (strcmp(eni_status_str(ENI_ERR_TIMEOUT), "ERR_TIMEOUT") != 0) { FAIL("TIMEOUT"); return; }
    PASS();
}

static void test_status_str_permission(void)
{
    TEST(status_str_permission);
    if (strcmp(eni_status_str(ENI_ERR_PERMISSION), "ERR_PERMISSION") != 0) { FAIL("PERMISSION"); return; }
    PASS();
}

static void test_status_str_runtime(void)
{
    TEST(status_str_runtime);
    if (strcmp(eni_status_str(ENI_ERR_RUNTIME), "ERR_RUNTIME") != 0) { FAIL("RUNTIME"); return; }
    PASS();
}

static void test_status_str_connect(void)
{
    TEST(status_str_connect);
    if (strcmp(eni_status_str(ENI_ERR_CONNECT), "ERR_CONNECT") != 0) { FAIL("CONNECT"); return; }
    PASS();
}

static void test_status_str_protocol(void)
{
    TEST(status_str_protocol);
    if (strcmp(eni_status_str(ENI_ERR_PROTOCOL), "ERR_PROTOCOL") != 0) { FAIL("PROTOCOL"); return; }
    PASS();
}

static void test_status_str_config(void)
{
    TEST(status_str_config);
    if (strcmp(eni_status_str(ENI_ERR_CONFIG), "ERR_CONFIG") != 0) { FAIL("CONFIG"); return; }
    PASS();
}

static void test_status_str_unsupported(void)
{
    TEST(status_str_unsupported);
    if (strcmp(eni_status_str(ENI_ERR_UNSUPPORTED), "ERR_UNSUPPORTED") != 0) { FAIL("UNSUPPORTED"); return; }
    PASS();
}

static void test_status_str_policy_denied(void)
{
    TEST(status_str_policy_denied);
    if (strcmp(eni_status_str(ENI_ERR_POLICY_DENIED), "ERR_POLICY_DENIED") != 0) { FAIL("POLICY_DENIED"); return; }
    PASS();
}

static void test_status_str_provider(void)
{
    TEST(status_str_provider);
    if (strcmp(eni_status_str(ENI_ERR_PROVIDER), "ERR_PROVIDER") != 0) { FAIL("PROVIDER"); return; }
    PASS();
}

static void test_status_str_overflow(void)
{
    TEST(status_str_overflow);
    if (strcmp(eni_status_str(ENI_ERR_OVERFLOW), "ERR_OVERFLOW") != 0) { FAIL("OVERFLOW"); return; }
    PASS();
}

static void test_status_str_unknown(void)
{
    TEST(status_str_unknown_default);
    /* Cast an out-of-range value to exercise the default branch */
    if (strcmp(eni_status_str((eni_status_t)9999), "UNKNOWN") != 0) { FAIL("default"); return; }
    PASS();
}

/* ---------- eni_timestamp_now ---------- */

static void test_timestamp_now(void)
{
    TEST(timestamp_now);
    eni_timestamp_t ts = eni_timestamp_now();
    /* On any real system the second count should be > 0 (since the Unix epoch
       or monotonic origin). nsec must be < 1 000 000 000. */
    if (ts.sec == 0 && ts.nsec == 0) {
        /* Bare-metal stub returns zero — still valid */
        PASS();
        return;
    }
    if (ts.nsec >= 1000000000U) { FAIL("nsec out of range"); return; }
    PASS();
}

static void test_timestamp_monotonic(void)
{
    TEST(timestamp_monotonic);
    eni_timestamp_t t1 = eni_timestamp_now();
    /* Spin briefly to let some time elapse */
    volatile int spin = 0;
    for (int i = 0; i < 100000; i++) spin++;
    (void)spin;
    eni_timestamp_t t2 = eni_timestamp_now();
    /* t2 should be >= t1 */
    if (t2.sec < t1.sec) { FAIL("time went backwards"); return; }
    if (t2.sec == t1.sec && t2.nsec < t1.nsec) { FAIL("nsec went backwards"); return; }
    PASS();
}

/* ---------- eni_status_str: table as a whole ---------- */

/* Every defined code has its own non-empty name; errors start with "ERR_"
   and none of them is the "UNKNOWN" fallback. */
static void test_status_str_table_distinct(void)
{
    TEST(status_str_table_distinct);
    for (int a = ENI_OK; a <= ENI_ERR_OVERFLOW; a++) {
        const char *sa = eni_status_str((eni_status_t)a);
        if (!sa || sa[0] == '\0')         { FAIL("NULL or empty name"); return; }
        if (strcmp(sa, "UNKNOWN") == 0)   { FAIL("defined code maps to UNKNOWN"); return; }
        int is_err = strncmp(sa, "ERR_", 4) == 0;
        if (is_err != (a != ENI_OK))      { FAIL("ERR_ prefix does not match the code"); return; }
        for (int b = a + 1; b <= ENI_ERR_OVERFLOW; b++) {
            if (strcmp(sa, eni_status_str((eni_status_t)b)) == 0) {
                printf("(codes %d and %d) ", a, b);
                FAIL("two codes share a name");
                return;
            }
        }
    }
    PASS();
}

/* The first value past the table, negative values and the extremes all
   take the default branch. */
static void test_status_str_out_of_range(void)
{
    TEST(status_str_out_of_range);
    const long long bad[] = { (long long)ENI_ERR_OVERFLOW + 1, -1, (long long)INT_MIN, (long long)INT_MAX, 15, 100 };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        const char *s = eni_status_str((eni_status_t)(int)bad[i]);
        if (!s || strcmp(s, "UNKNOWN") != 0) {
            printf("(value %lld) ", bad[i]);
            FAIL("out-of-range code not UNKNOWN");
            return;
        }
    }
    PASS();
}

/* The returned names are static: a later call does not change an earlier
   result. */
static void test_status_str_static_storage(void)
{
    TEST(status_str_static_storage);
    const char *first = eni_status_str(ENI_ERR_TIMEOUT);
    for (int c = ENI_OK; c <= ENI_ERR_OVERFLOW + 1; c++) (void)eni_status_str((eni_status_t)c);
    if (strcmp(first, "ERR_TIMEOUT") != 0) { FAIL("earlier result changed"); return; }
    PASS();
}

/* ---------- enum values (ABI) ---------- */

/* Status codes are 0..14 in declaration order. bindings/python/eni/
   data_formats.py hard-codes ENI_ERR_OVERFLOW = 14, and callers test
   "rc == ENI_OK" / "rc != 0". */
static void test_status_code_values(void)
{
    TEST(status_code_values);
    const eni_status_t codes[] = {
        ENI_OK, ENI_ERR_NOMEM, ENI_ERR_INVALID, ENI_ERR_NOT_FOUND, ENI_ERR_IO,
        ENI_ERR_TIMEOUT, ENI_ERR_PERMISSION, ENI_ERR_RUNTIME, ENI_ERR_CONNECT,
        ENI_ERR_PROTOCOL, ENI_ERR_CONFIG, ENI_ERR_UNSUPPORTED,
        ENI_ERR_POLICY_DENIED, ENI_ERR_PROVIDER, ENI_ERR_OVERFLOW,
    };
    for (int i = 0; i < (int)(sizeof(codes) / sizeof(codes[0])); i++) {
        if ((int)codes[i] != i) { printf("(index %d) ", i); FAIL("status code value"); return; }
    }
    if (ENI_ERR_OVERFLOW != 14) { FAIL("ENI_ERR_OVERFLOW != 14"); return; }
    PASS();
}

/* Log levels ascend from TRACE to FATAL: eni_log_write filters with
   "level < threshold". The other enums start at 0 in declaration order. */
static void test_other_enum_values(void)
{
    TEST(other_enum_values);
    if (!(ENI_LOG_TRACE == 0 && ENI_LOG_DEBUG == 1 && ENI_LOG_INFO == 2 &&
          ENI_LOG_WARN == 3 && ENI_LOG_ERROR == 4 && ENI_LOG_FATAL == 5)) { FAIL("log levels"); return; }
    if (!(ENI_VARIANT_MIN == 0 && ENI_VARIANT_FRAMEWORK == 1)) { FAIL("variants"); return; }
    if (!(ENI_MODE_INTENT == 0 && ENI_MODE_FEATURES == 1 && ENI_MODE_RAW == 2 &&
          ENI_MODE_FEATURES_INTENT == 3)) { FAIL("modes"); return; }
    if (!(ENI_TRANSPORT_UNIX_SOCKET == 0 && ENI_TRANSPORT_TCP == 1 && ENI_TRANSPORT_GRPC == 2 &&
          ENI_TRANSPORT_MQTT == 3 && ENI_TRANSPORT_SHARED_MEM == 4)) { FAIL("transports"); return; }
    if (!(ENI_STIM_VISUAL == 0 && ENI_STIM_AUDITORY == 1 && ENI_STIM_HAPTIC == 2 &&
          ENI_STIM_NEURAL == 3 && ENI_STIM_TACS == 4 && ENI_STIM_TDCS == 5)) { FAIL("stim types"); return; }
    PASS();
}

/* ---------- eni_timestamp_now: many samples ---------- */

/* Over many back-to-back calls nsec stays below one second and the time
   never goes backwards. */
static void test_timestamp_many_samples(void)
{
    TEST(timestamp_many_samples);
    eni_timestamp_t prev = eni_timestamp_now();
    for (int i = 0; i < 10000; i++) {
        eni_timestamp_t now = eni_timestamp_now();
        if (now.nsec >= 1000000000U) { FAIL("nsec out of range"); return; }
        if (now.sec < prev.sec || (now.sec == prev.sec && now.nsec < prev.nsec)) {
            FAIL("time went backwards"); return;
        }
        prev = now;
    }
    PASS();
}

/* ---------- integration: names of codes returned by real calls ---------- */

static void test_status_str_of_real_results(void)
{
    TEST(status_str_of_real_results);
    if (strcmp(eni_status_str(eni_policy_init(NULL)), "ERR_INVALID") != 0) { FAIL("policy_init(NULL)"); return; }

    eni_policy_engine_t eng;
    if (strcmp(eni_status_str(eni_policy_init(&eng)), "OK") != 0) { FAIL("policy_init"); return; }
    for (int i = 0; i < ENI_POLICY_MAX_RULES; i++)
        (void)eni_policy_add_rule(&eng, "a", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    eni_status_t st = eni_policy_add_rule(&eng, "a", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    if (strcmp(eni_status_str(st), "ERR_OVERFLOW") != 0) { FAIL("full policy table"); return; }
    PASS();
}

/* ---------- main ---------- */

int main(void)
{
    printf("=== types.c Coverage Tests ===\n\n");

    /* eni_status_str: all 15 cases + default */
    test_status_str_ok();
    test_status_str_nomem();
    test_status_str_invalid();
    test_status_str_not_found();
    test_status_str_io();
    test_status_str_timeout();
    test_status_str_permission();
    test_status_str_runtime();
    test_status_str_connect();
    test_status_str_protocol();
    test_status_str_config();
    test_status_str_unsupported();
    test_status_str_policy_denied();
    test_status_str_provider();
    test_status_str_overflow();
    test_status_str_unknown();

    /* eni_timestamp_now */
    test_timestamp_now();
    test_timestamp_monotonic();

    test_status_str_table_distinct();
    test_status_str_out_of_range();
    test_status_str_static_storage();
    test_status_code_values();
    test_other_enum_values();
    test_timestamp_many_samples();
    test_status_str_of_real_results();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);

    return tests_failed > 0 ? 1 : 0;
}
