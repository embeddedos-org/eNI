// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// Coverage tests for common/src/log.c
// Exercises: all 6 log levels + default, level filtering,
//            null module, output redirect via eni_log_set_output

#include <stdio.h>
#include <string.h>
#include <assert.h>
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

/* Helper: redirect log output to a temp file, write a message, read it back.
   Returns 1 if `needle` was found in the output, 0 otherwise. */
static int log_contains(eni_log_level_t level, const char *module,
                         const char *msg, const char *needle)
{
    FILE *tmp = tmpfile();
    if (!tmp) return 0;

    eni_log_set_output(tmp);
    eni_log_write(level, module, "%s", msg);

    /* Read back */
    long sz = ftell(tmp);
    if (sz <= 0) { fclose(tmp); return 0; }
    rewind(tmp);
    char buf[2048];
    if (sz >= (long)sizeof(buf)) sz = (long)sizeof(buf) - 1;
    size_t rd = fread(buf, 1, (size_t)sz, tmp);
    buf[rd] = '\0';
    fclose(tmp);

    return strstr(buf, needle) != NULL ? 1 : 0;
}

/* ---------- Level strings ---------- */

static void test_log_level_trace(void)
{
    TEST(log_level_trace);
    eni_log_set_level(ENI_LOG_TRACE);
    if (!log_contains(ENI_LOG_TRACE, "mod", "hello", "TRACE")) { FAIL("TRACE not found"); return; }
    PASS();
}

static void test_log_level_debug(void)
{
    TEST(log_level_debug);
    eni_log_set_level(ENI_LOG_TRACE);
    if (!log_contains(ENI_LOG_DEBUG, "mod", "hello", "DEBUG")) { FAIL("DEBUG not found"); return; }
    PASS();
}

static void test_log_level_info(void)
{
    TEST(log_level_info);
    eni_log_set_level(ENI_LOG_TRACE);
    if (!log_contains(ENI_LOG_INFO, "mod", "hello", "INFO")) { FAIL("INFO not found"); return; }
    PASS();
}

static void test_log_level_warn(void)
{
    TEST(log_level_warn);
    eni_log_set_level(ENI_LOG_TRACE);
    if (!log_contains(ENI_LOG_WARN, "mod", "hello", "WARN")) { FAIL("WARN not found"); return; }
    PASS();
}

static void test_log_level_error(void)
{
    TEST(log_level_error);
    eni_log_set_level(ENI_LOG_TRACE);
    if (!log_contains(ENI_LOG_ERROR, "mod", "hello", "ERROR")) { FAIL("ERROR not found"); return; }
    PASS();
}

static void test_log_level_fatal(void)
{
    TEST(log_level_fatal);
    eni_log_set_level(ENI_LOG_TRACE);
    if (!log_contains(ENI_LOG_FATAL, "mod", "hello", "FATAL")) { FAIL("FATAL not found"); return; }
    PASS();
}

static void test_log_level_default(void)
{
    TEST(log_level_default_branch);
    eni_log_set_level(ENI_LOG_TRACE);
    /* Pass an out-of-range level to hit the default: "???" */
    if (!log_contains((eni_log_level_t)99, "mod", "hello", "???")) { FAIL("??? not found"); return; }
    PASS();
}

/* ---------- Filtering ---------- */

static void test_log_filtering_suppressed(void)
{
    TEST(log_filtering_suppressed);
    /* Set level to WARN; TRACE should be suppressed (no output) */
    eni_log_set_level(ENI_LOG_WARN);

    FILE *tmp = tmpfile();
    if (!tmp) { FAIL("tmpfile failed"); return; }
    eni_log_set_output(tmp);

    eni_log_write(ENI_LOG_TRACE, "mod", "should not appear");

    long sz = ftell(tmp);
    fclose(tmp);

    if (sz != 0) { FAIL("suppressed message appeared"); return; }
    PASS();
}

static void test_log_filtering_passed(void)
{
    TEST(log_filtering_passed);
    /* Set level to WARN; ERROR should pass through */
    eni_log_set_level(ENI_LOG_WARN);
    if (!log_contains(ENI_LOG_ERROR, "mod", "critical", "ERROR")) { FAIL("ERROR not found"); return; }
    PASS();
}

/* ---------- Null module ---------- */

static void test_log_null_module(void)
{
    TEST(log_null_module);
    eni_log_set_level(ENI_LOG_TRACE);
    /* module == NULL should fall back to "eni" in the formatted output */
    if (!log_contains(ENI_LOG_INFO, NULL, "test msg", "eni")) { FAIL("null module fallback not found"); return; }
    PASS();
}

/* ---------- Output redirect ---------- */

static void test_log_output_redirect(void)
{
    TEST(log_output_redirect);
    eni_log_set_level(ENI_LOG_TRACE);

    FILE *tmp = tmpfile();
    if (!tmp) { FAIL("tmpfile failed"); return; }
    eni_log_set_output(tmp);

    eni_log_write(ENI_LOG_INFO, "redirect", "redirected message");

    rewind(tmp);
    char buf[512];
    size_t rd = fread(buf, 1, sizeof(buf) - 1, tmp);
    buf[rd] = '\0';
    fclose(tmp);

    if (!strstr(buf, "redirected message")) { FAIL("message not in redirected output"); return; }
    if (!strstr(buf, "redirect"))           { FAIL("module not in redirected output"); return; }
    PASS();
}

/* ---------- stderr default (s_log_out == NULL) ---------- */

static void test_log_stderr_default(void)
{
    TEST(log_stderr_default);
    /* Reset output to NULL → should write to stderr (just verify no crash) */
    eni_log_set_output(NULL);
    eni_log_set_level(ENI_LOG_TRACE);
    eni_log_write(ENI_LOG_INFO, "test", "stderr default check");
    /* If we get here without crashing, it works */
    PASS();
}

/* ---------- Log macro wrappers ---------- */

static void test_log_macros(void)
{
    TEST(log_macros);
    eni_log_set_level(ENI_LOG_TRACE);

    FILE *tmp = tmpfile();
    if (!tmp) { FAIL("tmpfile failed"); return; }
    eni_log_set_output(tmp);

    ENI_LOG_TRACE("mac", "trace %d", 1);
    ENI_LOG_DEBUG("mac", "debug %d", 2);
    ENI_LOG_INFO("mac", "info %d", 3);
    ENI_LOG_WARN("mac", "warn %d", 4);
    ENI_LOG_ERROR("mac", "error %d", 5);
    ENI_LOG_FATAL("mac", "fatal %d", 6);

    rewind(tmp);
    char buf[4096];
    size_t rd = fread(buf, 1, sizeof(buf) - 1, tmp);
    buf[rd] = '\0';
    fclose(tmp);

    if (!strstr(buf, "trace 1")) { FAIL("TRACE macro"); return; }
    if (!strstr(buf, "debug 2")) { FAIL("DEBUG macro"); return; }
    if (!strstr(buf, "info 3"))  { FAIL("INFO macro"); return; }
    if (!strstr(buf, "warn 4"))  { FAIL("WARN macro"); return; }
    if (!strstr(buf, "error 5")) { FAIL("ERROR macro"); return; }
    if (!strstr(buf, "fatal 6")) { FAIL("FATAL macro"); return; }
    PASS();
}

/* ---------- Exact output, boundaries, sink switching ---------- */

/* Read everything written to fp so far into buf (NUL-terminated).
   Returns the number of bytes read. */
static size_t read_all(FILE *fp, char *buf, size_t cap)
{
    fflush(fp);
    rewind(fp);
    size_t rd = fread(buf, 1, cap - 1, fp);
    buf[rd] = '\0';
    return rd;
}

/* Length of the "YYYY-MM-DD HH:MM:SS" prefix. */
#define STAMP_LEN 19

/* 1 if line starts with a well-formed "YYYY-MM-DD HH:MM:SS" stamp. */
static int has_stamp(const char *line)
{
    const char *pat = "dddd-dd-dd dd:dd:dd";
    for (int i = 0; i < STAMP_LEN; i++) {
        if (pat[i] == 'd') {
            if (line[i] < '0' || line[i] > '9') return 0;
        } else if (line[i] != pat[i]) {
            return 0;
        }
    }
    return 1;
}

/* Before any eni_log_set_level() call the threshold is INFO.
   Must run first in main(). */
static void test_log_default_level_info(void)
{
    TEST(log_default_level_info);
    FILE *tmp = tmpfile();
    if (!tmp) { FAIL("tmpfile failed"); return; }
    eni_log_set_output(tmp);

    eni_log_write(ENI_LOG_DEBUG, "dflt", "debug-line");
    eni_log_write(ENI_LOG_INFO,  "dflt", "info-line");

    char buf[512];
    read_all(tmp, buf, sizeof(buf));
    eni_log_set_output(NULL);
    fclose(tmp);

    if (strstr(buf, "debug-line")) { FAIL("DEBUG written at the default level"); return; }
    if (!strstr(buf, "info-line"))  { FAIL("INFO suppressed at the default level"); return; }
    PASS();
}

/* For every threshold, a level is written iff level >= threshold. */
static void test_log_threshold_boundaries(void)
{
    TEST(log_threshold_boundaries);
    for (int t = ENI_LOG_TRACE; t <= ENI_LOG_FATAL; t++) {
        eni_log_set_level((eni_log_level_t)t);
        for (int l = ENI_LOG_TRACE; l <= ENI_LOG_FATAL; l++) {
            FILE *tmp = tmpfile();
            if (!tmp) { FAIL("tmpfile failed"); return; }
            eni_log_set_output(tmp);
            eni_log_write((eni_log_level_t)l, "thr", "x");
            long sz = ftell(tmp);
            eni_log_set_output(NULL);
            fclose(tmp);
            int written = sz > 0;
            if (written != (l >= t)) {
                printf("(threshold %d, level %d, written %d) ", t, l, written);
                FAIL("level filter boundary");
                return;
            }
        }
    }
    /* A level above FATAL is not filtered out even at the FATAL threshold. */
    eni_log_set_level(ENI_LOG_FATAL);
    if (!log_contains((eni_log_level_t)(ENI_LOG_FATAL + 1), "thr", "hi", "[???] [thr] hi")) {
        FAIL("level above FATAL suppressed"); return;
    }
    PASS();
}

/* One call writes exactly one line: stamp, " [LEVEL] [module] ", the
   formatted message and one '\n'. */
static void test_log_exact_line_format(void)
{
    TEST(log_exact_line_format);
    eni_log_set_level(ENI_LOG_TRACE);
    FILE *tmp = tmpfile();
    if (!tmp) { FAIL("tmpfile failed"); return; }
    eni_log_set_output(tmp);

    eni_log_write(ENI_LOG_WARN, "net", "value=%d name=%s pct=%.1f%%", 42, "x", 2.5);

    char buf[512];
    size_t n = read_all(tmp, buf, sizeof(buf));
    eni_log_set_output(NULL);
    fclose(tmp);

    const char *want = " [WARN] [net] value=42 name=x pct=2.5%\n";
    if (n != STAMP_LEN + strlen(want))     { FAIL("wrong line length"); return; }
    if (!has_stamp(buf))                   { FAIL("bad timestamp prefix"); return; }
    if (strcmp(buf + STAMP_LEN, want) != 0) { FAIL("wrong line text"); return; }
    PASS();
}

/* The module is printed as text, never used as a format; an empty module
   is kept as "[]" (only NULL falls back to "eni"); an empty message still
   ends the line. */
static void test_log_module_and_empty_message(void)
{
    TEST(log_module_and_empty_message);
    eni_log_set_level(ENI_LOG_TRACE);
    FILE *tmp = tmpfile();
    if (!tmp) { FAIL("tmpfile failed"); return; }
    eni_log_set_output(tmp);

    eni_log_write(ENI_LOG_INFO, "%s%d", "m1");
    eni_log_write(ENI_LOG_INFO, "", "m2");
    eni_log_write(ENI_LOG_ERROR, "mod", "%s", "");

    char buf[1024];
    read_all(tmp, buf, sizeof(buf));
    eni_log_set_output(NULL);
    fclose(tmp);

    if (!strstr(buf, " [INFO] [%s%d] m1\n")) { FAIL("module was formatted"); return; }
    if (!strstr(buf, " [INFO] [] m2\n"))     { FAIL("empty module not kept"); return; }
    if (!strstr(buf, " [ERROR] [mod] \n"))   { FAIL("empty message line"); return; }
    PASS();
}

/* A message far longer than any internal buffer is written in full. */
static void test_log_long_message_not_truncated(void)
{
    TEST(log_long_message_not_truncated);
    eni_log_set_level(ENI_LOG_TRACE);

    enum { LONG_LEN = 5000 };
    static char msg[LONG_LEN + 1];
    for (int i = 0; i < LONG_LEN; i++) msg[i] = (char)('a' + i % 26);
    msg[LONG_LEN] = '\0';

    FILE *tmp = tmpfile();
    if (!tmp) { FAIL("tmpfile failed"); return; }
    eni_log_set_output(tmp);
    eni_log_write(ENI_LOG_INFO, "big", "%s", msg);

    static char buf[LONG_LEN + 256];
    size_t n = read_all(tmp, buf, sizeof(buf));
    eni_log_set_output(NULL);
    fclose(tmp);

    const char *prefix = " [INFO] [big] ";
    size_t want = STAMP_LEN + strlen(prefix) + LONG_LEN + 1;
    if (n != want)                                    { FAIL("message truncated or padded"); return; }
    if (strncmp(buf + STAMP_LEN + strlen(prefix), msg, LONG_LEN) != 0) { FAIL("message text changed"); return; }
    if (buf[n - 1] != '\n')                           { FAIL("no newline after long message"); return; }
    PASS();
}

/* Several calls append lines in call order; suppressed calls leave no
   trace between them. */
static void test_log_lines_in_order(void)
{
    TEST(log_lines_in_order);
    eni_log_set_level(ENI_LOG_INFO);
    FILE *tmp = tmpfile();
    if (!tmp) { FAIL("tmpfile failed"); return; }
    eni_log_set_output(tmp);

    eni_log_write(ENI_LOG_INFO,  "seq", "first");
    eni_log_write(ENI_LOG_DEBUG, "seq", "hidden");
    eni_log_write(ENI_LOG_WARN,  "seq", "second");
    eni_log_write(ENI_LOG_ERROR, "seq", "third");

    char buf[1024];
    read_all(tmp, buf, sizeof(buf));
    eni_log_set_output(NULL);
    fclose(tmp);

    int lines = 0;
    for (const char *p = buf; *p; p++) if (*p == '\n') lines++;
    const char *a = strstr(buf, "first\n");
    const char *b = strstr(buf, "second\n");
    const char *c = strstr(buf, "third\n");
    if (lines != 3)                  { FAIL("expected exactly 3 lines"); return; }
    if (strstr(buf, "hidden"))       { FAIL("suppressed line written"); return; }
    if (!a || !b || !c || !(a < b && b < c)) { FAIL("lines out of order"); return; }
    PASS();
}

/* Switching the sink sends later lines to the new stream only. */
static void test_log_switch_output(void)
{
    TEST(log_switch_output);
    eni_log_set_level(ENI_LOG_TRACE);
    FILE *a = tmpfile();
    FILE *b = tmpfile();
    if (!a || !b) { FAIL("tmpfile failed"); if (a) fclose(a); if (b) fclose(b); return; }

    eni_log_set_output(a);
    eni_log_write(ENI_LOG_INFO, "sw", "to-a");
    eni_log_set_output(b);
    eni_log_write(ENI_LOG_INFO, "sw", "to-b");
    eni_log_set_output(NULL);
    eni_log_write(ENI_LOG_INFO, "sw", "to-stderr");

    char ba[512], bb[512];
    read_all(a, ba, sizeof(ba));
    read_all(b, bb, sizeof(bb));
    fclose(a);
    fclose(b);

    if (!strstr(ba, "to-a") || strstr(ba, "to-b") || strstr(ba, "to-stderr")) { FAIL("first sink content"); return; }
    if (!strstr(bb, "to-b") || strstr(bb, "to-a") || strstr(bb, "to-stderr")) { FAIL("second sink content"); return; }
    PASS();
}

/* ---------- main ---------- */

int main(void)
{
    printf("=== log.c Coverage Tests ===\n\n");

    /* Must run before any eni_log_set_level() call. */
    test_log_default_level_info();

    test_log_level_trace();
    test_log_level_debug();
    test_log_level_info();
    test_log_level_warn();
    test_log_level_error();
    test_log_level_fatal();
    test_log_level_default();

    test_log_filtering_suppressed();
    test_log_filtering_passed();

    test_log_null_module();
    test_log_output_redirect();
    test_log_stderr_default();
    test_log_macros();

    test_log_threshold_boundaries();
    test_log_exact_line_format();
    test_log_module_and_empty_message();
    test_log_long_message_not_truncated();
    test_log_lines_in_order();
    test_log_switch_output();

    /* Reset to defaults for other test suites */
    eni_log_set_output(NULL);
    eni_log_set_level(ENI_LOG_INFO);

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);

    return tests_failed > 0 ? 1 : 0;
}
