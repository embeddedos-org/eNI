// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: common/src/config.c — KV config loading, JSON config, new keys

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "eni/common.h"
#include "eni/config.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* Helper: write a temp file with given content */
static int write_temp_file(const char *path, const char *content)
{
    FILE *fp = fopen(path, "w");
    if (!fp) return -1;
    fputs(content, fp);
    fclose(fp);
    return 0;
}

/* ── Test: config init defaults ── */
static void test_config_init(void)
{
    TEST(config_init);
    eni_config_t cfg;
    eni_status_t rc = eni_config_init(&cfg);
    if (rc != ENI_OK) { FAIL("init failed"); return; }
    if (cfg.variant != ENI_VARIANT_MIN) { FAIL("wrong variant"); return; }
    if (cfg.mode != ENI_MODE_INTENT) { FAIL("wrong mode"); return; }
    PASS();
}

/* ── Test: config init null ── */
static void test_config_init_null(void)
{
    TEST(config_init_null);
    if (eni_config_init(NULL) != ENI_ERR_INVALID) { FAIL("should reject NULL"); return; }
    PASS();
}

/* ── Test: load KV config file ── */
static void test_config_load_kv(void)
{
    TEST(config_load_kv);
    const char *path = "/tmp/eni_test_config.cfg";
    const char *content =
        "# Test config\n"
        "variant = framework\n"
        "mode = features_intent\n"
        "confidence_threshold = 0.75\n"
        "debounce_ms = 200\n"
        "max_providers = 3\n"
        "default_deny = true\n"
        "epoch_size = 256\n"
        "sample_rate = 500\n"
        "artifact_threshold = 100.0\n"
        "model_path = /models/test.bin\n"
        "num_classes = 8\n";

    if (write_temp_file(path, content) != 0) { FAIL("cannot write temp file"); return; }

    eni_config_t cfg;
    eni_status_t rc = eni_config_load_file(&cfg, path);
    if (rc != ENI_OK) { FAIL("load_file failed"); remove(path); return; }
    if (cfg.variant != ENI_VARIANT_FRAMEWORK) { FAIL("wrong variant"); remove(path); return; }
    if (cfg.mode != ENI_MODE_FEATURES_INTENT) { FAIL("wrong mode"); remove(path); return; }
    if (cfg.filter.debounce_ms != 200) { FAIL("wrong debounce"); remove(path); return; }
    if (cfg.provider_count != 3) { FAIL("wrong provider count"); remove(path); return; }
    if (!cfg.policy.require_confirmation) { FAIL("default_deny not set"); remove(path); return; }
    if (cfg.dsp.epoch_size != 256) { FAIL("wrong epoch_size"); remove(path); return; }
    if (cfg.dsp.sample_rate != 500) { FAIL("wrong sample_rate"); remove(path); return; }
    if (cfg.decoder.num_classes != 8) { FAIL("wrong num_classes"); remove(path); return; }
    if (strcmp(cfg.decoder.model_path, "/models/test.bin") != 0) { FAIL("wrong model_path"); remove(path); return; }
    remove(path);
    PASS();
}

/* ── Test: KV config with mode variants ── */
static void test_config_kv_modes(void)
{
    TEST(config_kv_modes);
    const char *path = "/tmp/eni_test_modes.cfg";

    /* Test mode=features */
    write_temp_file(path, "mode = features\n");
    eni_config_t cfg;
    eni_config_load_file(&cfg, path);
    if (cfg.mode != ENI_MODE_FEATURES) { FAIL("features mode"); remove(path); return; }

    /* Test mode=raw */
    write_temp_file(path, "mode = raw\n");
    eni_config_load_file(&cfg, path);
    if (cfg.mode != ENI_MODE_RAW) { FAIL("raw mode"); remove(path); return; }

    /* Test mode=intent */
    write_temp_file(path, "mode = intent\n");
    eni_config_load_file(&cfg, path);
    if (cfg.mode != ENI_MODE_INTENT) { FAIL("intent mode"); remove(path); return; }

    /* Test variant=min */
    write_temp_file(path, "variant = min\n");
    eni_config_load_file(&cfg, path);
    if (cfg.variant != ENI_VARIANT_MIN) { FAIL("min variant"); remove(path); return; }

    remove(path);
    PASS();
}

/* ── Test: KV config with comments and whitespace ── */
static void test_config_kv_whitespace(void)
{
    TEST(config_kv_whitespace);
    const char *path = "/tmp/eni_test_ws.cfg";
    const char *content =
        "# comment line\n"
        "; another comment\n"
        "\n"
        "  variant = min  \n"
        "\tmode = intent\t\n";

    write_temp_file(path, content);
    eni_config_t cfg;
    eni_status_t rc = eni_config_load_file(&cfg, path);
    if (rc != ENI_OK) { FAIL("load failed"); remove(path); return; }
    if (cfg.variant != ENI_VARIANT_MIN) { FAIL("wrong variant"); remove(path); return; }
    remove(path);
    PASS();
}

/* ── Test: load nonexistent file ── */
static void test_config_load_nonexistent(void)
{
    TEST(config_load_nonexistent);
    eni_config_t cfg;
    eni_status_t rc = eni_config_load_file(&cfg, "/tmp/eni_does_not_exist_12345.cfg");
    if (rc != ENI_ERR_IO) { FAIL("should return IO error"); return; }
    PASS();
}

/* ── Test: load file with NULL args ── */
static void test_config_load_null_args(void)
{
    TEST(config_load_null_args);
    eni_config_t cfg;
    if (eni_config_load_file(NULL, "/tmp/test.cfg") != ENI_ERR_INVALID) { FAIL("null cfg"); return; }
    if (eni_config_load_file(&cfg, NULL) != ENI_ERR_INVALID) { FAIL("null path"); return; }
    PASS();
}

/* ── Test: load defaults min ── */
static void test_config_defaults_min(void)
{
    TEST(config_defaults_min);
    eni_config_t cfg;
    eni_config_load_defaults(&cfg, ENI_VARIANT_MIN);
    if (cfg.variant != ENI_VARIANT_MIN) { FAIL("wrong variant"); return; }
    if (cfg.mode != ENI_MODE_INTENT) { FAIL("wrong mode"); return; }
    if (cfg.provider_count != 1) { FAIL("wrong count"); return; }
    PASS();
}

/* ── Test: load defaults framework ── */
static void test_config_defaults_framework(void)
{
    TEST(config_defaults_framework);
    eni_config_t cfg;
    eni_config_load_defaults(&cfg, ENI_VARIANT_FRAMEWORK);
    if (cfg.variant != ENI_VARIANT_FRAMEWORK) { FAIL("wrong variant"); return; }
    if (cfg.mode != ENI_MODE_FEATURES_INTENT) { FAIL("wrong mode"); return; }
    if (!cfg.observability.metrics) { FAIL("metrics should be on"); return; }
    if (!cfg.observability.audit) { FAIL("audit should be on"); return; }
    PASS();
}

/* ── Test: load defaults null ── */
static void test_config_defaults_null(void)
{
    TEST(config_defaults_null);
    if (eni_config_load_defaults(NULL, ENI_VARIANT_MIN) != ENI_ERR_INVALID) { FAIL("should reject NULL"); return; }
    PASS();
}

/* ── Test: config dump (just verify no crash) ── */
static void test_config_dump(void)
{
    TEST(config_dump);
    eni_config_t cfg;
    eni_config_load_defaults(&cfg, ENI_VARIANT_FRAMEWORK);
    eni_config_dump(&cfg);
    eni_config_dump(NULL); /* Should not crash */
    PASS();
}

/* Write prefix, count times fill, then suffix, as one stretch of text */
static int write_long_line(const char *path, const char *prefix,
                           char fill, int count, const char *suffix)
{
    FILE *fp = fopen(path, "w");
    if (!fp) return -1;
    fputs(prefix, fp);
    for (int i = 0; i < count; i++) fputc(fill, fp);
    fputs(suffix, fp);
    fclose(fp);
    return 0;
}

/* The end of a long comment is still a comment, wherever the line is cut */
static void test_kv_long_comment(void)
{
    TEST(kv_long_comment);
    const char *path = "eni_test_long_comment.cfg";
    for (int count = 200; count <= 1100; count++) {
        if (write_long_line(path, "debounce_ms = 200\n#", 'x', count,
                            "debounce_ms = 5000\nepoch_size = 128\n") != 0) {
            FAIL("cannot write temp file"); return;
        }
        eni_config_t cfg;
        eni_status_t rc = eni_config_load_file(&cfg, path);
        remove(path);
        if (rc != ENI_OK) { FAIL("load_file failed"); return; }
        if (cfg.filter.debounce_ms != 200) { FAIL("comment text was applied"); return; }
        if (cfg.dsp.epoch_size != 128) { FAIL("line after the comment was lost"); return; }
    }
    PASS();
}

/* model_path holds 255 characters, so a line that long must be read whole */
static void test_kv_longest_model_path(void)
{
    TEST(kv_longest_model_path);
    const char *path = "eni_test_long_path.cfg";
    const char *endings[] = { "\nnum_classes = 4\n", "" };
    for (int i = 0; i < 2; i++) {
        if (write_long_line(path, "model_path = ", 'm', 255, endings[i]) != 0) {
            FAIL("cannot write temp file"); return;
        }
        eni_config_t cfg;
        eni_status_t rc = eni_config_load_file(&cfg, path);
        remove(path);
        if (rc != ENI_OK) { FAIL("load_file failed"); return; }
        if (strlen(cfg.decoder.model_path) != 255) { FAIL("model_path was cut"); return; }
        if (i == 0 && cfg.decoder.num_classes != 4) { FAIL("next line was lost"); return; }
    }
    PASS();
}

/* A setting that does not fit is ignored as a whole, not applied in part */
static void test_kv_too_long_setting(void)
{
    TEST(kv_too_long_setting);
    const char *path = "eni_test_long_setting.cfg";
    if (write_long_line(path, "model_path = ", 'm', 2000,
                        "debounce_ms = 5000\nnum_classes = 4\n") != 0) {
        FAIL("cannot write temp file"); return;
    }
    eni_config_t cfg;
    eni_status_t rc = eni_config_load_file(&cfg, path);
    remove(path);
    if (rc != ENI_OK) { FAIL("load_file failed"); return; }
    if (cfg.decoder.model_path[0] != '\0') { FAIL("part of the path was applied"); return; }
    if (cfg.filter.debounce_ms != 100) { FAIL("end of the line was applied"); return; }
    if (cfg.decoder.num_classes != 4) { FAIL("next line was lost"); return; }
    PASS();
}

/* A NUL byte in a line must not hide its end: the next line still counts */
static void test_kv_nul_byte(void)
{
    TEST(kv_nul_byte);
    const char *path = "eni_test_nul_byte.cfg";
    static const char content[] = "# hello\0hidden\nepoch_size = 128\nnum_classes = 4\n";
    FILE *fp = fopen(path, "wb");
    if (!fp) { FAIL("cannot write temp file"); return; }
    fwrite(content, 1, sizeof(content) - 1, fp);
    fclose(fp);
    eni_config_t cfg;
    eni_status_t rc = eni_config_load_file(&cfg, path);
    remove(path);
    if (rc != ENI_OK) { FAIL("load_file failed"); return; }
    if (cfg.dsp.epoch_size != 128) { FAIL("line after the NUL byte was lost"); return; }
    if (cfg.decoder.num_classes != 4) { FAIL("last line was lost"); return; }
    PASS();
}

/* A setting is never dropped silently, even when only spaces fit */
static void test_kv_long_indent_warns(void)
{
    TEST(kv_long_indent_warns);
    const char *path = "eni_test_long_indent.cfg";
    if (write_long_line(path, "", ' ', 600, "debounce_ms = 5000\nnum_classes = 4\n") != 0) {
        FAIL("cannot write temp file"); return;
    }
    FILE *log = tmpfile();
    if (!log) { FAIL("cannot open log file"); remove(path); return; }
    eni_log_set_output(log);
    eni_config_t cfg;
    eni_status_t rc = eni_config_load_file(&cfg, path);
    eni_log_set_output(stderr);
    remove(path);
    char text[512];
    rewind(log);
    text[fread(text, 1, sizeof(text) - 1, log)] = '\0';
    fclose(log);
    if (rc != ENI_OK) { FAIL("load_file failed"); return; }
    if (!strstr(text, "ignoring a line longer")) { FAIL("no warning"); return; }
    if (cfg.filter.debounce_ms != 100) { FAIL("end of the line was applied"); return; }
    if (cfg.decoder.num_classes != 4) { FAIL("next line was lost"); return; }
    PASS();
}

int main(void)
{
    printf("=== ENI Config Extended Tests ===\n\n");
    test_config_init();
    test_config_init_null();
    test_config_load_kv();
    test_config_kv_modes();
    test_config_kv_whitespace();
    test_config_load_nonexistent();
    test_config_load_null_args();
    test_config_defaults_min();
    test_config_defaults_framework();
    test_config_defaults_null();
    test_config_dump();
    test_kv_long_comment();
    test_kv_longest_model_path();
    test_kv_too_long_setting();
    test_kv_nul_byte();
    test_kv_long_indent_warns();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
