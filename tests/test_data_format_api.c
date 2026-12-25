// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_data_format_api.c
 * @brief Unit tests for the data format abstraction: magic-byte detection
 *        bounds, file detection (including files written by each writer),
 *        format names and header init.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eni/data_format.h"
#include "eni/edf.h"
#include "eni/bdf.h"
#include "eni/xdf.h"
#include "eni/eni_format.h"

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

/* Writer state is large (EDF ~324 KiB): keep it off the stack. */
static eni_data_header_t g_hdr;
static eni_edf_file_t    g_edf;
static eni_bdf_file_t    g_bdf;
static eni_xdf_file_t    g_xdf;
static eni_native_file_t g_native;

static char g_path[512];

/* Build a path in the system temp directory, not a hardcoded /tmp. */
static const char *temp_path(const char *name)
{
    const char *dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = getenv("TEMP");
    if (!dir || !*dir) dir = getenv("TMP");
    if (!dir || !*dir) dir = ".";
    snprintf(g_path, sizeof(g_path), "%s/%s", dir, name);
    return g_path;
}

static int write_bytes(const char *path, const uint8_t *data, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return 0;
    size_t n = len ? fwrite(data, 1, len, fp) : 0;
    fclose(fp);
    return n == len;
}

static void one_channel_header(eni_data_header_t *hdr)
{
    eni_data_header_init(hdr);
    hdr->num_channels = 1;
    hdr->record_duration = 1.0;
    snprintf(hdr->channels[0].label, ENI_DATA_MAX_LABEL, "Ch0");
    hdr->channels[0].physical_min = -100.0;
    hdr->channels[0].physical_max = 100.0;
    hdr->channels[0].digital_min = -32768;
    hdr->channels[0].digital_max = 32767;
    hdr->channels[0].samples_per_record = 2;
    hdr->channels[0].sample_rate = 2.0;
}

static void test_detect_null_and_short(void)
{
    TEST(detect_null_and_short_buffers);
    const uint8_t xdf[4] = { 'X', 'D', 'F', ':' };
    const uint8_t eni[4] = { 'E', 'N', 'I', '1' };
    CHECK(eni_data_format_detect(NULL, 256) == ENI_FORMAT_UNKNOWN, "NULL data");
    CHECK(eni_data_format_detect(xdf, 0) == ENI_FORMAT_UNKNOWN, "len 0");
    CHECK(eni_data_format_detect(xdf, 3) == ENI_FORMAT_UNKNOWN, "XDF magic with len 3");
    CHECK(eni_data_format_detect(eni, 3) == ENI_FORMAT_UNKNOWN, "ENI magic with len 3");
    CHECK(eni_data_format_detect(xdf, 4) == ENI_FORMAT_XDF, "XDF magic with len 4");
    CHECK(eni_data_format_detect(eni, 4) == ENI_FORMAT_ENI, "ENI magic with len 4");
    PASS();
}

static void test_detect_edf_needs_full_header(void)
{
    TEST(detect_edf_needs_full_header);
    uint8_t buf[300];
    memset(buf, ' ', sizeof(buf));
    buf[0] = '0';
    /* An EDF fixed header is 256 bytes: anything shorter is not EDF. */
    CHECK(eni_data_format_detect(buf, 4) == ENI_FORMAT_UNKNOWN, "EDF len 4");
    CHECK(eni_data_format_detect(buf, 255) == ENI_FORMAT_UNKNOWN, "EDF len 255");
    CHECK(eni_data_format_detect(buf, 256) == ENI_FORMAT_EDF, "EDF len 256");
    CHECK(eni_data_format_detect(buf, sizeof(buf)) == ENI_FORMAT_EDF, "EDF len 300");
    buf[0] = '1';
    CHECK(eni_data_format_detect(buf, 256) == ENI_FORMAT_UNKNOWN, "version '1' taken as EDF");
    PASS();
}

static void test_detect_bdf_magic(void)
{
    TEST(detect_bdf_magic_exact);
    uint8_t bdf[8] = { 0xFF, 'B', 'I', 'O', 'S', 'E', 'M', 'I' };
    CHECK(eni_data_format_detect(bdf, 8) == ENI_FORMAT_BDF, "BDF len 8");
    CHECK(eni_data_format_detect(bdf, 7) == ENI_FORMAT_UNKNOWN, "BDF truncated to 7");
    bdf[7] = 'X';
    CHECK(eni_data_format_detect(bdf, 8) == ENI_FORMAT_UNKNOWN, "BDF last magic byte wrong");
    bdf[7] = 'I';
    bdf[0] = 0xFE;
    CHECK(eni_data_format_detect(bdf, 8) == ENI_FORMAT_UNKNOWN, "BDF lead byte wrong");
    PASS();
}

static void test_detect_magic_case_and_near_miss(void)
{
    TEST(detect_magic_near_miss);
    CHECK(eni_data_format_detect((const uint8_t *)"xdf:", 4) == ENI_FORMAT_UNKNOWN, "lowercase xdf");
    CHECK(eni_data_format_detect((const uint8_t *)"XDF;", 4) == ENI_FORMAT_UNKNOWN, "XDF; accepted");
    CHECK(eni_data_format_detect((const uint8_t *)"ENI2", 4) == ENI_FORMAT_UNKNOWN, "ENI2 accepted");
    CHECK(eni_data_format_detect((const uint8_t *)"eni1", 4) == ENI_FORMAT_UNKNOWN, "lowercase eni");
    /* Magic must be at offset 0. */
    CHECK(eni_data_format_detect((const uint8_t *)" XDF:", 5) == ENI_FORMAT_UNKNOWN, "offset magic");
    PASS();
}

static void test_format_names(void)
{
    TEST(format_name_all_values);
    CHECK(strcmp(eni_data_format_name(ENI_FORMAT_EDF), "EDF+") == 0, "EDF");
    CHECK(strcmp(eni_data_format_name(ENI_FORMAT_BDF), "BDF+") == 0, "BDF");
    CHECK(strcmp(eni_data_format_name(ENI_FORMAT_XDF), "XDF") == 0, "XDF");
    CHECK(strcmp(eni_data_format_name(ENI_FORMAT_ENI), "ENI") == 0, "ENI");
    CHECK(strcmp(eni_data_format_name(ENI_FORMAT_UNKNOWN), "unknown") == 0, "UNKNOWN");
    CHECK(strcmp(eni_data_format_name((eni_data_format_t)99), "unknown") == 0, "out of range");
    PASS();
}

static void test_header_init(void)
{
    TEST(header_init_zeroes);
    memset(&g_hdr, 0x5A, sizeof(g_hdr));
    eni_data_header_init(&g_hdr);
    const unsigned char *p = (const unsigned char *)&g_hdr;
    for (size_t i = 0; i < sizeof(g_hdr); i++)
        CHECK(p[i] == 0, "header byte not zeroed");
    CHECK(g_hdr.format == ENI_FORMAT_UNKNOWN, "format not UNKNOWN");
    eni_data_header_init(NULL); /* must not crash */
    PASS();
}

static void test_detect_file_errors(void)
{
    TEST(detect_file_missing_empty_short);
    CHECK(eni_data_format_detect_file(NULL) == ENI_FORMAT_UNKNOWN, "NULL path");
    const char *path = temp_path("eni_test_dfapi_no_such_file_7f3a.bin");
    remove(path);
    CHECK(eni_data_format_detect_file(path) == ENI_FORMAT_UNKNOWN, "missing file");

    path = temp_path("eni_test_dfapi_empty.bin");
    CHECK(write_bytes(path, NULL, 0), "write empty file");
    eni_data_format_t f = eni_data_format_detect_file(path);
    remove(path);
    CHECK(f == ENI_FORMAT_UNKNOWN, "empty file");

    path = temp_path("eni_test_dfapi_short.bin");
    CHECK(write_bytes(path, (const uint8_t *)"XDF", 3), "write short file");
    f = eni_data_format_detect_file(path);
    remove(path);
    CHECK(f == ENI_FORMAT_UNKNOWN, "3-byte file");

    /* 255 bytes starting with '0': too short for an EDF header. */
    uint8_t buf[600];
    memset(buf, ' ', sizeof(buf));
    buf[0] = '0';
    path = temp_path("eni_test_dfapi_edf255.bin");
    CHECK(write_bytes(path, buf, 255), "write 255-byte file");
    f = eni_data_format_detect_file(path);
    remove(path);
    CHECK(f == ENI_FORMAT_UNKNOWN, "255-byte '0' file detected as EDF");

    /* A file longer than the 256-byte probe is still detected. */
    path = temp_path("eni_test_dfapi_edf600.bin");
    CHECK(write_bytes(path, buf, sizeof(buf)), "write 600-byte file");
    f = eni_data_format_detect_file(path);
    remove(path);
    CHECK(f == ENI_FORMAT_EDF, "600-byte '0' file not EDF");
    PASS();
}

/* Each writer's output must be recognised as its own format. */
static void test_detect_file_from_writers(void)
{
    TEST(detect_file_from_each_writer);
    const double rec[2] = { 1.0, -1.0 };
    eni_data_format_t f;
    const char *path;

    one_channel_header(&g_hdr);
    path = temp_path("eni_test_dfapi_w.edf");
    CHECK(eni_edf_create(&g_edf, path, &g_hdr) == ENI_OK, "edf create");
    CHECK(eni_edf_write_record(&g_edf, rec, 2) == ENI_OK, "edf write");
    CHECK(eni_edf_finalize(&g_edf) == ENI_OK, "edf finalize");
    f = eni_data_format_detect_file(path);
    remove(path);
    CHECK(f == ENI_FORMAT_EDF, "EDF writer output not detected as EDF");

    one_channel_header(&g_hdr);
    path = temp_path("eni_test_dfapi_w.bdf");
    CHECK(eni_bdf_create(&g_bdf, path, &g_hdr) == ENI_OK, "bdf create");
    CHECK(eni_bdf_write_record(&g_bdf, rec, 2) == ENI_OK, "bdf write");
    CHECK(eni_bdf_finalize(&g_bdf) == ENI_OK, "bdf finalize");
    f = eni_data_format_detect_file(path);
    remove(path);
    CHECK(f == ENI_FORMAT_BDF, "BDF writer output not detected as BDF");

    path = temp_path("eni_test_dfapi_w.xdf");
    CHECK(eni_xdf_create(&g_xdf, path) == ENI_OK, "xdf create");
    CHECK(eni_xdf_finalize(&g_xdf) == ENI_OK, "xdf finalize");
    f = eni_data_format_detect_file(path);
    remove(path);
    CHECK(f == ENI_FORMAT_XDF, "XDF writer output not detected as XDF");

    one_channel_header(&g_hdr);
    path = temp_path("eni_test_dfapi_w.eni");
    CHECK(eni_native_create(&g_native, path, &g_hdr, 0) == ENI_OK, "native create");
    CHECK(eni_native_write_samples(&g_native, rec, 2) == ENI_OK, "native write");
    CHECK(eni_native_finalize(&g_native) == ENI_OK, "native finalize");
    f = eni_data_format_detect_file(path);
    remove(path);
    CHECK(f == ENI_FORMAT_ENI, "ENI writer output not detected as ENI");
    PASS();
}

int main(void)
{
    printf("=== ENI Data Format API Tests ===\n\n");

    test_detect_null_and_short();
    test_detect_edf_needs_full_header();
    test_detect_bdf_magic();
    test_detect_magic_case_and_near_miss();
    test_format_names();
    test_header_init();
    test_detect_file_errors();
    test_detect_file_from_writers();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);

    return tests_failed > 0 ? 1 : 0;
}
