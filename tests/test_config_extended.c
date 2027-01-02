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

/* ── Helpers for the tests below: files in the working directory ── */

/* Binary mode, so "\r\n" reaches the parser unchanged on every platform */
static int write_cfgx(const char *path, const char *content)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return -1;
    fputs(content, fp);
    fclose(fp);
    return 0;
}

/* Write content to path, load it into cfg, remove the file */
static eni_status_t load_cfgx(eni_config_t *cfg, const char *path, const char *content)
{
    if (write_cfgx(path, content) != 0) return ENI_ERR_IO;
    eni_status_t rc = eni_config_load_file(cfg, path);
    remove(path);
    return rc;
}

#define EXPECT(cond) do { if (!(cond)) { \
    tests_failed++; printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    return; } } while (0)

/* ── Test: init clears every field it does not set ── */
static void test_config_init_clears_all(void)
{
    TEST(config_init_clears_all);
    eni_config_t cfg;
    memset(&cfg, 0xA5, sizeof(cfg));
    EXPECT(eni_config_init(&cfg) == ENI_OK);
    EXPECT(cfg.filter.min_confidence == 0.80f);
    EXPECT(cfg.filter.debounce_ms == 100);
    EXPECT(cfg.provider_count == 0);
    EXPECT(cfg.providers[0].name == NULL);
    EXPECT(cfg.policy.require_confirmation == false);
    EXPECT(cfg.policy.allow_count == 0 && cfg.policy.deny_count == 0);
    EXPECT(cfg.routing.max_latency_ms == 0 && cfg.routing.local_only == false);
    EXPECT(!cfg.observability.metrics && !cfg.observability.audit && !cfg.observability.trace);
    EXPECT(cfg.dsp.epoch_size == 0 && cfg.dsp.sample_rate == 0);
    EXPECT(cfg.decoder.model_path[0] == '\0' && cfg.decoder.num_classes == 0);
    EXPECT(cfg.stimulator.max_amplitude == 0.0f);
    PASS();
}

/* ── Test: per-variant defaults, and that they replace old contents ── */
static void test_config_defaults_details(void)
{
    TEST(config_defaults_details);
    eni_config_t cfg;
    memset(&cfg, 0xA5, sizeof(cfg));
    EXPECT(eni_config_load_defaults(&cfg, ENI_VARIANT_MIN) == ENI_OK);
    EXPECT(cfg.providers[0].name != NULL);
    EXPECT(strcmp(cfg.providers[0].name, "simulator") == 0);
    EXPECT(cfg.providers[0].transport == ENI_TRANSPORT_UNIX_SOCKET);
    EXPECT(cfg.filter.min_confidence == 0.80f && cfg.filter.debounce_ms == 100);
    EXPECT(cfg.routing.max_latency_ms == 0 && !cfg.routing.local_only);
    EXPECT(!cfg.observability.metrics && !cfg.observability.audit);
    EXPECT(cfg.decoder.model_path[0] == '\0');

    memset(&cfg, 0xA5, sizeof(cfg));
    EXPECT(eni_config_load_defaults(&cfg, ENI_VARIANT_FRAMEWORK) == ENI_OK);
    EXPECT(cfg.provider_count == 1);
    EXPECT(cfg.providers[0].name != NULL);
    EXPECT(strcmp(cfg.providers[0].name, "generic-decoder") == 0);
    EXPECT(cfg.providers[0].transport == ENI_TRANSPORT_GRPC);
    EXPECT(cfg.routing.max_latency_ms == 20);
    EXPECT(cfg.routing.local_only == true);
    EXPECT(cfg.observability.trace == false);
    EXPECT(cfg.filter.min_confidence == 0.80f && cfg.filter.debounce_ms == 100);
    EXPECT(cfg.dsp.epoch_size == 0 && cfg.decoder.model_path[0] == '\0');
    PASS();
}

/* ── Test: loading starts from init defaults, not the old contents ── */
static void test_config_load_resets_first(void)
{
    TEST(config_load_resets_first);
    eni_config_t cfg;
    eni_config_load_defaults(&cfg, ENI_VARIANT_FRAMEWORK);
    strcpy(cfg.decoder.model_path, "stale.bin");
    cfg.dsp.epoch_size = 999;
    EXPECT(load_cfgx(&cfg, "eni_cfgx_reset.cfg", "mode = raw\n") == ENI_OK);
    EXPECT(cfg.mode == ENI_MODE_RAW);
    EXPECT(cfg.variant == ENI_VARIANT_MIN);
    EXPECT(cfg.provider_count == 0);
    EXPECT(cfg.decoder.model_path[0] == '\0');
    EXPECT(cfg.dsp.epoch_size == 0);
    EXPECT(!cfg.observability.metrics);
    EXPECT(cfg.filter.min_confidence == 0.80f && cfg.filter.debounce_ms == 100);
    PASS();
}

/* ── Test: max_providers keeps 1..ENI_CONFIG_MAX_PROVIDERS, else 0 ── */
static void test_config_kv_max_providers_bounds(void)
{
    TEST(config_kv_max_providers_bounds);
    static const struct { const char *text; int want; } cases[] = {
        { "max_providers = 0\n", 0 },
        { "max_providers = 1\n", 1 },
        { "max_providers = 8\n", ENI_CONFIG_MAX_PROVIDERS },
        { "max_providers = 9\n", 0 },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        eni_config_t cfg;
        EXPECT(load_cfgx(&cfg, "eni_cfgx_maxprov.cfg", cases[i].text) == ENI_OK);
        EXPECT(cfg.provider_count == cases[i].want);
    }
    PASS();
}

/* ── Test: lines the parser skips, and the last value of a key winning ── */
static void test_config_kv_skipped_lines(void)
{
    TEST(config_kv_skipped_lines);
    const char *content =
        "debounce_ms = 300\n"
        "no equals sign here\n"
        "= 42\n"                         /* empty key */
        "unknown_key = 7\n"
        "debounce ms = 9\n"              /* not a known key */
        "Mode = raw\n"                   /* keys are case-sensitive */
        "variant = huge\n"               /* unknown value: default kept */
        "mode = sideways\n"
        "  ; indented comment = 1\n"
        "  # indented comment = 1\n"
        "num_classes = 3\n"
        "num_classes = 5\n";             /* last one wins */
    eni_config_t cfg;
    EXPECT(load_cfgx(&cfg, "eni_cfgx_skip.cfg", content) == ENI_OK);
    EXPECT(cfg.filter.debounce_ms == 300);
    EXPECT(cfg.mode == ENI_MODE_INTENT);
    EXPECT(cfg.variant == ENI_VARIANT_MIN);
    EXPECT(cfg.decoder.num_classes == 5);
    EXPECT(cfg.filter.min_confidence == 0.80f);
    PASS();
}

/* ── Test: value text: '=' inside, CRLF endings, no final newline ── */
static void test_config_kv_value_text(void)
{
    TEST(config_kv_value_text);
    eni_config_t cfg;
    EXPECT(load_cfgx(&cfg, "eni_cfgx_text.cfg",
                     "model_path = a=b.bin\r\n"
                     "mode = raw\r\n"
                     "default_deny = true\r\n"
                     "sample_rate = 250") == ENI_OK);
    EXPECT(strcmp(cfg.decoder.model_path, "a=b.bin") == 0);
    EXPECT(cfg.mode == ENI_MODE_RAW);
    EXPECT(cfg.policy.require_confirmation == true);
    EXPECT(cfg.dsp.sample_rate == 250);

    /* default_deny is set only by "true"; a later "false" clears it */
    EXPECT(load_cfgx(&cfg, "eni_cfgx_text.cfg",
                     "default_deny = true\ndefault_deny = false\n") == ENI_OK);
    EXPECT(cfg.policy.require_confirmation == false);

    /* a new model_path replaces a longer one completely */
    EXPECT(load_cfgx(&cfg, "eni_cfgx_text.cfg",
                     "model_path = /long/path/model.bin\nmodel_path = m\n") == ENI_OK);
    EXPECT(strcmp(cfg.decoder.model_path, "m") == 0);

    /* artifact_threshold and confidence_threshold take decimals */
    EXPECT(load_cfgx(&cfg, "eni_cfgx_text.cfg",
                     "artifact_threshold = 12.5\nconfidence_threshold = 0.25\n") == ENI_OK);
    EXPECT(cfg.dsp.artifact_threshold == 12.5f);
    EXPECT(cfg.filter.min_confidence == 0.25f);
    PASS();
}

/* ── Test: an empty or comment-only file loads as the defaults ── */
static void test_config_kv_empty_file(void)
{
    TEST(config_kv_empty_file);
    eni_config_t cfg;
    EXPECT(load_cfgx(&cfg, "eni_cfgx_empty.cfg", "") == ENI_OK);
    EXPECT(cfg.variant == ENI_VARIANT_MIN && cfg.mode == ENI_MODE_INTENT);
    EXPECT(cfg.filter.debounce_ms == 100);
    EXPECT(load_cfgx(&cfg, "eni_cfgx_empty.cfg", "# only\n; comments\n\n") == ENI_OK);
    EXPECT(cfg.filter.min_confidence == 0.80f && cfg.provider_count == 0);
    PASS();
}

/* ── Test: JSON config with every key it reads ── */
static void test_config_json_full(void)
{
    TEST(config_json_full);
    const char *content =
        "{\n"
        "  \"variant\": \"framework\",\n"
        "  \"mode\": \"features\",\n"
        "  \"confidence_threshold\": 0.5,\n"
        "  \"debounce_ms\": 250,\n"
        "  \"default_deny\": true,\n"
        "  \"metrics\": true,\n"
        "  \"audit\": false,\n"
        "  \"trace\": true,\n"
        "  \"dsp\": { \"epoch_size\": 128, \"sample_rate\": 512, \"artifact_threshold\": 75.5 },\n"
        "  \"decoder\": { \"model_path\": \"m/x.onnx\", \"num_classes\": 4,"
        " \"confidence_threshold\": 0.65 }\n"
        "}\n";
    eni_config_t cfg;
    EXPECT(load_cfgx(&cfg, "eni_cfgx_full.json", content) == ENI_OK);
    EXPECT(cfg.variant == ENI_VARIANT_FRAMEWORK);
    EXPECT(cfg.mode == ENI_MODE_FEATURES);
    EXPECT(cfg.filter.min_confidence == 0.5f);
    EXPECT(cfg.filter.debounce_ms == 250);
    EXPECT(cfg.policy.require_confirmation == true);
    EXPECT(cfg.observability.metrics == true);
    EXPECT(cfg.observability.audit == false);
    EXPECT(cfg.observability.trace == true);
    EXPECT(cfg.dsp.epoch_size == 128);
    EXPECT(cfg.dsp.sample_rate == 512);
    EXPECT(cfg.dsp.artifact_threshold == 75.5f);
    EXPECT(strcmp(cfg.decoder.model_path, "m/x.onnx") == 0);
    EXPECT(cfg.decoder.num_classes == 4);
    EXPECT(cfg.decoder.confidence_threshold == 0.65f);
    PASS();
}

/* ── Test: JSON values that are ignored keep the defaults ── */
static void test_config_json_ignored_values(void)
{
    TEST(config_json_ignored_values);
    const char *content =
        "{\n"
        "  \"variant\": 5,\n"                     /* not a string */
        "  \"mode\": \"sideways\",\n"             /* unknown name */
        "  \"confidence_threshold\": -0.5,\n"     /* negative */
        "  \"debounce_ms\": \"fast\",\n"          /* not a number */
        "  \"dsp\": { \"epoch_size\": 0, \"sample_rate\": -1 },\n"
        "  \"decoder\": [1, 2]\n"                 /* not an object */
        "}\n";
    eni_config_t cfg;
    EXPECT(load_cfgx(&cfg, "eni_cfgx_ignored.json", content) == ENI_OK);
    EXPECT(cfg.variant == ENI_VARIANT_MIN);
    EXPECT(cfg.mode == ENI_MODE_INTENT);
    EXPECT(cfg.filter.min_confidence == 0.80f);
    EXPECT(cfg.filter.debounce_ms == 100);
    EXPECT(cfg.dsp.epoch_size == 0 && cfg.dsp.sample_rate == 0);
    EXPECT(cfg.decoder.num_classes == 0 && cfg.decoder.model_path[0] == '\0');

    /* zero is a valid confidence and debounce at the top level */
    EXPECT(load_cfgx(&cfg, "eni_cfgx_ignored.json",
                     "{ \"confidence_threshold\": 0, \"debounce_ms\": 0 }") == ENI_OK);
    EXPECT(cfg.filter.min_confidence == 0.0f);
    EXPECT(cfg.filter.debounce_ms == 0);
    PASS();
}

/* ── Test: JSON files that cannot be used ── */
static void test_config_json_errors(void)
{
    TEST(config_json_errors);
    eni_config_t cfg;
    /* root is not an object */
    EXPECT(load_cfgx(&cfg, "eni_cfgx_err.json", "[1, 2, 3]") == ENI_ERR_CONFIG);
    /* empty file */
    EXPECT(load_cfgx(&cfg, "eni_cfgx_err.json", "") == ENI_ERR_IO);
    /* malformed */
    EXPECT(load_cfgx(&cfg, "eni_cfgx_err.json", "{ \"mode\": ") != ENI_OK);
    /* missing file */
    remove("eni_cfgx_missing.json");
    EXPECT(eni_config_load_file(&cfg, "eni_cfgx_missing.json") == ENI_ERR_IO);
    PASS();
}

/* ── Test: only a ".json" ending selects the JSON parser ── */
static void test_config_json_extension(void)
{
    TEST(config_json_extension);
    eni_config_t cfg;
    /* KV text in a file named *.json is not KV: JSON parse fails */
    EXPECT(load_cfgx(&cfg, "eni_cfgx_ext.json", "mode = raw\n") != ENI_OK);
    /* JSON text in a file not ending in .json is read as KV: nothing applies */
    EXPECT(load_cfgx(&cfg, "eni_cfgx_ext.json.cfg", "{ \"mode\": \"raw\" }\n") == ENI_OK);
    EXPECT(cfg.mode == ENI_MODE_INTENT);
    /* "json" without the dot is not the extension */
    EXPECT(load_cfgx(&cfg, "eni_cfgx_extjson", "mode = raw\n") == ENI_OK);
    EXPECT(cfg.mode == ENI_MODE_RAW);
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
    test_config_init_clears_all();
    test_config_defaults_details();
    test_config_load_resets_first();
    test_config_kv_max_providers_bounds();
    test_config_kv_skipped_lines();
    test_config_kv_value_text();
    test_config_kv_empty_file();
    test_config_json_full();
    test_config_json_ignored_values();
    test_config_json_errors();
    test_config_json_extension();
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
