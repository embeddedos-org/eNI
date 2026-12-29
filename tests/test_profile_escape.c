// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "eni/profile.h"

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

static void test_profile_roundtrip_with_quotes(void)
{
    TEST(profile_roundtrip_with_quotes);

    eni_profile_t p;
    eni_profile_init(&p, "user\"quote");
    strncpy(p.name, "John \"JD\" Doe", sizeof(p.name) - 1);
    strncpy(p.device_id, "dev\\slash", sizeof(p.device_id) - 1);
    strncpy(p.decoder_model, "model\ttab", sizeof(p.decoder_model) - 1);

    const char *path = "/tmp/eni_profile_escape_test.json";
    eni_status_t rc = eni_profile_save(&p, path);
    if (rc != ENI_OK) { FAIL("save returned error"); return; }

    eni_profile_t loaded;
    rc = eni_profile_load(&loaded, path);
    if (rc != ENI_OK) { FAIL("load returned error (invalid JSON?)"); return; }

    if (strcmp(loaded.user_id, "user\"quote") != 0) {
        FAIL("user_id mismatch after roundtrip");
        fprintf(stderr, "    expected: user\"quote\n    got:      %s\n", loaded.user_id);
        return;
    }
    if (strcmp(loaded.name, "John \"JD\" Doe") != 0) {
        FAIL("name mismatch after roundtrip");
        fprintf(stderr, "    expected: John \"JD\" Doe\n    got:      %s\n", loaded.name);
        return;
    }
    if (strcmp(loaded.device_id, "dev\\slash") != 0) {
        FAIL("device_id mismatch after roundtrip");
        return;
    }
    if (strcmp(loaded.decoder_model, "model\ttab") != 0) {
        FAIL("decoder_model mismatch after roundtrip");
        return;
    }

    remove(path);
    PASS();
}

int main(void)
{
    printf("Profile escape tests\n");
    test_profile_roundtrip_with_quotes();
    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
