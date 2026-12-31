// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Tests for common/src/bdf.c (BDF+ 24-bit reader/writer), through eni/bdf.h.
// Covers: digital <-> physical conversion (rounding, 24-bit clamp, NULL
//         channel), multi-channel multi-record round trip, the 24-bit
//         little-endian sample encoding and its sign extension, header fields
//         and their defaults, read_record bounds and short buffers, and the
//         error paths of every entry point.
//
// tests/test_data_formats.c already covers full-width header text, short and
// long records refused by write_record, and record_samples; they are not
// repeated here.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "eni/bdf.h"
#include "eni/data_format.h"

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

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            tests_failed++; \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return; \
        } \
    } while (0)

/* Header and file structs hold ENI_DATA_MAX_CHANNELS channels: keep them off
 * the stack. */
static eni_data_header_t g_hdr;
static eni_bdf_file_t    g_wr;
static eni_bdf_file_t    g_rd;

/* Build a path in the system temp directory, not a hard-coded /tmp. */
static void temp_path(char *out, size_t cap, const char *name)
{
    const char *dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = getenv("TEMP");
    if (!dir || !*dir) dir = getenv("TMP");
    if (!dir || !*dir) dir = ".";
    snprintf(out, cap, "%s/%s", dir, name);
}

static long read_file(const char *path, unsigned char *buf, long cap)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    long n = (long)fread(buf, 1, (size_t)cap, fp);
    fclose(fp);
    return n;
}

/* One channel per label, with a different samples_per_record each so that a
 * reader mixing up channels or record offsets reads the wrong values. Every
 * number written to the header fits its 8-character field. */
static void make_header(eni_data_header_t *h, int ns)
{
    eni_data_header_init(h);
    strcpy(h->patient, "X F 01-JAN-1990 Test_Subject");
    strcpy(h->recording, "Startdate 30-DEC-2026 rec-bdf-01");
    strcpy(h->start_date, "30.12.26");
    strcpy(h->start_time, "13.45.07");
    h->num_channels = ns;
    h->record_duration = 0.5;
    for (int i = 0; i < ns; i++) {
        eni_channel_info_t *ch = &h->channels[i];
        snprintf(ch->label, sizeof(ch->label), "EEG C%d", i + 1);
        strcpy(ch->transducer, "AgAgCl electrode");
        strcpy(ch->physical_dim, "uV");
        ch->physical_min = -500.0;
        ch->physical_max = 500.0;
        ch->digital_min = -8388608;
        ch->digital_max = 8388607;
        ch->samples_per_record = 2 + i;
    }
}

/* ---------- conversion ---------- */

static void test_conversion_null_channel(void)
{
    TEST(conversion_null_channel);
    CHECK(eni_bdf_digital_to_physical(NULL, 1234) == 0.0);
    CHECK(eni_bdf_physical_to_digital(NULL, 12.5) == 0);
    PASS();
}

static void test_conversion_range_ends(void)
{
    TEST(conversion_range_ends);
    eni_channel_info_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.physical_min = -500.0; ch.physical_max = 500.0;
    ch.digital_min = -8388608; ch.digital_max = 8388607;
    CHECK(eni_bdf_physical_to_digital(&ch, -500.0) == -8388608);
    CHECK(eni_bdf_physical_to_digital(&ch, 500.0) == 8388607);
    CHECK(fabs(eni_bdf_digital_to_physical(&ch, -8388608) - -500.0) < 1e-9);
    CHECK(fabs(eni_bdf_digital_to_physical(&ch, 8388607) - 500.0) < 1e-9);
    PASS();
}

/* physical_to_digital rounds to the nearest step, not toward zero. */
static void test_conversion_rounds_to_nearest(void)
{
    TEST(conversion_rounds_to_nearest);
    eni_channel_info_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.physical_min = -100.0; ch.physical_max = 100.0;
    ch.digital_min = -1000; ch.digital_max = 1000;       /* 10 steps per unit */
    CHECK(eni_bdf_physical_to_digital(&ch, 12.36) == 124);
    CHECK(eni_bdf_physical_to_digital(&ch, 12.34) == 123);
    CHECK(eni_bdf_physical_to_digital(&ch, -12.36) == -124);
    CHECK(eni_bdf_physical_to_digital(&ch, -12.34) == -123);
    CHECK(fabs(eni_bdf_digital_to_physical(&ch, 124) - 12.4) < 1e-9);
    CHECK(fabs(eni_bdf_digital_to_physical(&ch, -124) - -12.4) < 1e-9);
    PASS();
}

/* A physical value outside the channel range is clamped to the 24-bit
 * limits, the widest a BDF sample can hold. */
static void test_conversion_clamps_to_24_bits(void)
{
    TEST(conversion_clamps_to_24_bits);
    eni_channel_info_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.physical_min = -1.0; ch.physical_max = 1.0;
    ch.digital_min = -8388608; ch.digital_max = 8388607;
    CHECK(eni_bdf_physical_to_digital(&ch, 2.0) == 8388607);
    CHECK(eni_bdf_physical_to_digital(&ch, 1e9) == 8388607);
    CHECK(eni_bdf_physical_to_digital(&ch, -2.0) == -8388608);
    CHECK(eni_bdf_physical_to_digital(&ch, -1e9) == -8388608);
    PASS();
}

/* ---------- round trip ---------- */

static double sample_value(int rec, int ch, int s)
{
    /* Distinct per record, channel and sample; negative and positive. */
    return (double)(rec * 100 + ch * 20 + s * 3) - 150.25;
}

static void test_roundtrip_multi_channel_multi_record(void)
{
    TEST(roundtrip_multi_channel_multi_record);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_bdf_roundtrip.bdf");
    make_header(&g_hdr, 3);                  /* 2 + 3 + 4 = 9 samples */
    CHECK(eni_bdf_create(&g_wr, path, &g_hdr) == ENI_OK);
    CHECK(g_wr.record_samples == 9);
    CHECK(g_wr.record_size == 27);
    CHECK(g_wr.data_offset == 256 + 3 * 256);
    for (int r = 0; r < 3; r++) {
        double rec[9];
        int k = 0;
        for (int c = 0; c < 3; c++)
            for (int s = 0; s < 2 + c; s++) rec[k++] = sample_value(r, c, s);
        CHECK(eni_bdf_write_record(&g_wr, rec, 9) == ENI_OK);
    }
    CHECK(g_wr.header.num_records == 3);
    CHECK(eni_bdf_finalize(&g_wr) == ENI_OK);

    CHECK(eni_bdf_open(&g_rd, path) == ENI_OK);
    CHECK(g_rd.header.format == ENI_FORMAT_BDF);
    CHECK(g_rd.header.num_channels == 3);
    CHECK(g_rd.header.num_records == 3);
    CHECK(g_rd.record_samples == 9);
    CHECK(g_rd.record_size == 27);
    CHECK(g_rd.data_offset == 256 + 3 * 256);
    /* Records read out of order: each is found at its own offset. */
    int order[3] = {2, 0, 1};
    for (int i = 0; i < 3; i++) {
        int r = order[i];
        double got[9];
        CHECK(eni_bdf_read_record(&g_rd, r, got, 9) == ENI_OK);
        int k = 0;
        for (int c = 0; c < 3; c++)
            for (int s = 0; s < 2 + c; s++, k++)
                CHECK(fabs(got[k] - sample_value(r, c, s)) < 1e-4);
    }
    eni_bdf_close(&g_rd);
    remove(path);
    PASS();
}

/* Samples are 3 bytes, little-endian, two's complement; the reader sign
 * extends bit 23. */
static void test_24bit_encoding_and_sign_extension(void)
{
    TEST(24bit_encoding_and_sign_extension);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_bdf_24bit.bdf");
    eni_data_header_init(&g_hdr);
    g_hdr.num_channels = 1;
    g_hdr.record_duration = 1.0;
    strcpy(g_hdr.channels[0].label, "EEG Fz");
    g_hdr.channels[0].physical_min = -1.0;
    g_hdr.channels[0].physical_max = 1.0;
    g_hdr.channels[0].digital_min = -8388608;
    g_hdr.channels[0].digital_max = 8388607;
    g_hdr.channels[0].samples_per_record = 4;
    /* -1 -> -8388608, 1 -> 8388607, -0.5 -> -4194304, 0.5 -> 4194303 (the
     * range has one more step below 0 than above) */
    double rec[4] = {-1.0, 1.0, -0.5, 0.5};
    CHECK(eni_bdf_create(&g_wr, path, &g_hdr) == ENI_OK);
    CHECK(eni_bdf_write_record(&g_wr, rec, 4) == ENI_OK);
    CHECK(eni_bdf_finalize(&g_wr) == ENI_OK);

    unsigned char raw[1024];
    long n = read_file(path, raw, (long)sizeof(raw));
    CHECK(n == 512 + 12);
    const unsigned char want[12] = {
        0x00, 0x00, 0x80,   /* -8388608 */
        0xFF, 0xFF, 0x7F,   /*  8388607 */
        0x00, 0x00, 0xC0,   /* -4194304 */
        0xFF, 0xFF, 0x3F,   /*  4194303 */
    };
    CHECK(memcmp(raw + 512, want, sizeof(want)) == 0);

    CHECK(eni_bdf_open(&g_rd, path) == ENI_OK);
    double got[4] = {0};
    CHECK(eni_bdf_read_record(&g_rd, 0, got, 4) == ENI_OK);
    eni_bdf_close(&g_rd);
    remove(path);
    CHECK(fabs(got[0] - -1.0) < 1e-6);
    CHECK(fabs(got[1] - 1.0) < 1e-6);
    CHECK(fabs(got[2] - -0.5) < 1e-6);
    CHECK(fabs(got[3] - 0.5) < 1e-6);
    PASS();
}

/* ---------- header ---------- */

static void test_header_fields_roundtrip(void)
{
    TEST(header_fields_roundtrip);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_bdf_header.bdf");
    make_header(&g_hdr, 2);
    g_hdr.channels[1].physical_min = -0.5;
    g_hdr.channels[1].physical_max = 2.25;
    g_hdr.channels[1].digital_min = -1000;
    g_hdr.channels[1].digital_max = 1000;
    strcpy(g_hdr.channels[1].physical_dim, "mV");
    strcpy(g_hdr.channels[1].transducer, "Ref");
    CHECK(eni_bdf_create(&g_wr, path, &g_hdr) == ENI_OK);
    double rec[5] = {1, 2, 0.1, 0.2, 0.3};
    CHECK(eni_bdf_write_record(&g_wr, rec, 5) == ENI_OK);
    CHECK(eni_bdf_finalize(&g_wr) == ENI_OK);

    CHECK(eni_bdf_open(&g_rd, path) == ENI_OK);
    eni_bdf_close(&g_rd);
    remove(path);
    const eni_data_header_t *h = &g_rd.header;
    CHECK(strcmp(h->patient, "X F 01-JAN-1990 Test_Subject") == 0);
    CHECK(strcmp(h->recording, "Startdate 30-DEC-2026 rec-bdf-01") == 0);
    CHECK(strcmp(h->start_date, "30.12.26") == 0);
    CHECK(strcmp(h->start_time, "13.45.07") == 0);
    CHECK(fabs(h->record_duration - 0.5) < 1e-12);
    CHECK(h->num_records == 1);
    CHECK(strcmp(h->channels[0].label, "EEG C1") == 0);
    CHECK(strcmp(h->channels[1].label, "EEG C2") == 0);
    CHECK(strcmp(h->channels[0].transducer, "AgAgCl electrode") == 0);
    CHECK(strcmp(h->channels[1].transducer, "Ref") == 0);
    CHECK(strcmp(h->channels[0].physical_dim, "uV") == 0);
    CHECK(strcmp(h->channels[1].physical_dim, "mV") == 0);
    CHECK(h->channels[0].physical_min == -500.0);
    CHECK(h->channels[0].physical_max == 500.0);
    CHECK(h->channels[1].physical_min == -0.5);
    CHECK(h->channels[1].physical_max == 2.25);
    CHECK(h->channels[0].digital_min == -8388608);
    CHECK(h->channels[0].digital_max == 8388607);
    CHECK(h->channels[1].digital_min == -1000);
    CHECK(h->channels[1].digital_max == 1000);
    CHECK(h->channels[0].samples_per_record == 2);
    CHECK(h->channels[1].samples_per_record == 3);
    /* sample_rate = samples_per_record / record_duration */
    CHECK(fabs(h->channels[0].sample_rate - 4.0) < 1e-12);
    CHECK(fabs(h->channels[1].sample_rate - 6.0) < 1e-12);
    PASS();
}

/* An empty start date/time and a zero record duration are written as
 * defaults; the file starts with the BioSemi signature and its header-size
 * field says 256 + 256 per channel. */
static void test_header_defaults_and_signature(void)
{
    TEST(header_defaults_and_signature);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_bdf_defaults.bdf");
    make_header(&g_hdr, 1);
    g_hdr.start_date[0] = '\0';
    g_hdr.start_time[0] = '\0';
    g_hdr.record_duration = 0.0;
    CHECK(eni_bdf_create(&g_wr, path, &g_hdr) == ENI_OK);
    double rec[2] = {10.0, -10.0};
    CHECK(eni_bdf_write_record(&g_wr, rec, 2) == ENI_OK);
    CHECK(eni_bdf_finalize(&g_wr) == ENI_OK);

    unsigned char raw[600];
    long n = read_file(path, raw, (long)sizeof(raw));
    CHECK(n == 512 + 6);
    CHECK(raw[0] == 0xFF && memcmp(raw + 1, "BIOSEMI", 7) == 0);
    CHECK(memcmp(raw + 184, "512     ", 8) == 0);   /* header bytes */
    CHECK(eni_data_format_detect_file(path) == ENI_FORMAT_BDF);

    CHECK(eni_bdf_open(&g_rd, path) == ENI_OK);
    eni_bdf_close(&g_rd);
    remove(path);
    CHECK(strcmp(g_rd.header.start_date, "01.01.26") == 0);
    CHECK(strcmp(g_rd.header.start_time, "00.00.00") == 0);
    CHECK(fabs(g_rd.header.record_duration - 1.0) < 1e-12);
    CHECK(fabs(g_rd.header.channels[0].sample_rate - 2.0) < 1e-12);
    PASS();
}

/* ---------- read_record ---------- */

static void test_read_record_index_bounds(void)
{
    TEST(read_record_index_bounds);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_bdf_bounds.bdf");
    make_header(&g_hdr, 1);
    CHECK(eni_bdf_create(&g_wr, path, &g_hdr) == ENI_OK);
    double r0[2] = {1.0, 2.0}, r1[2] = {3.0, 4.0};
    CHECK(eni_bdf_write_record(&g_wr, r0, 2) == ENI_OK);
    CHECK(eni_bdf_write_record(&g_wr, r1, 2) == ENI_OK);
    CHECK(eni_bdf_finalize(&g_wr) == ENI_OK);

    CHECK(eni_bdf_open(&g_rd, path) == ENI_OK);
    double got[2] = {0};
    eni_status_t neg  = eni_bdf_read_record(&g_rd, -1, got, 2);
    eni_status_t last = eni_bdf_read_record(&g_rd, 1, got, 2);
    double last0 = got[0], last1 = got[1];
    eni_status_t past = eni_bdf_read_record(&g_rd, 2, got, 2);
    eni_bdf_close(&g_rd);
    remove(path);
    CHECK(neg == ENI_ERR_INVALID);
    CHECK(last == ENI_OK);
    CHECK(fabs(last0 - 3.0) < 1e-4 && fabs(last1 - 4.0) < 1e-4);
    CHECK(past == ENI_ERR_INVALID);
    PASS();
}

/* max_samples smaller than a record: only that many are stored, in channel
 * order, and the rest of the caller's buffer is untouched. */
static void test_read_record_short_buffer(void)
{
    TEST(read_record_short_buffer);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_bdf_shortbuf.bdf");
    make_header(&g_hdr, 2);                    /* 2 + 3 = 5 samples */
    CHECK(eni_bdf_create(&g_wr, path, &g_hdr) == ENI_OK);
    double rec[5] = {11.0, 12.0, 21.0, 22.0, 23.0};
    CHECK(eni_bdf_write_record(&g_wr, rec, 5) == ENI_OK);
    CHECK(eni_bdf_finalize(&g_wr) == ENI_OK);

    CHECK(eni_bdf_open(&g_rd, path) == ENI_OK);
    double got[5] = {-7.0, -7.0, -7.0, -7.0, -7.0};
    eni_status_t st = eni_bdf_read_record(&g_rd, 0, got, 3);
    double zero[5] = {-7.0, -7.0, -7.0, -7.0, -7.0};
    eni_status_t st0 = eni_bdf_read_record(&g_rd, 0, zero, 0);
    eni_bdf_close(&g_rd);
    remove(path);
    CHECK(st == ENI_OK);
    CHECK(fabs(got[0] - 11.0) < 1e-4);
    CHECK(fabs(got[1] - 12.0) < 1e-4);
    CHECK(fabs(got[2] - 21.0) < 1e-4);
    CHECK(got[3] == -7.0 && got[4] == -7.0);
    CHECK(st0 == ENI_OK);
    for (int i = 0; i < 5; i++) CHECK(zero[i] == -7.0);
    PASS();
}

/* ---------- error paths ---------- */

static void test_open_errors(void)
{
    TEST(open_errors);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_bdf_no_such_file_5c1e.bdf");
    remove(path);
    CHECK(eni_bdf_open(NULL, path) == ENI_ERR_INVALID);
    CHECK(eni_bdf_open(&g_rd, NULL) == ENI_ERR_INVALID);
    CHECK(eni_bdf_open(&g_rd, path) == ENI_ERR_IO);
    PASS();
}

/* Patch the 4-byte channel-count field (offset 252) of a valid file. */
static int patch_channel_count(const char *path, const char *field)
{
    FILE *fp = fopen(path, "r+b");
    if (!fp) return 0;
    int ok = fseek(fp, 252, SEEK_SET) == 0 && fwrite(field, 1, 4, fp) == 4;
    fclose(fp);
    return ok;
}

static void test_open_rejects_channel_count_out_of_range(void)
{
    TEST(open_rejects_channel_count_out_of_range);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_bdf_badns.bdf");
    make_header(&g_hdr, 1);
    CHECK(eni_bdf_create(&g_wr, path, &g_hdr) == ENI_OK);
    double rec[2] = {1.0, 2.0};
    CHECK(eni_bdf_write_record(&g_wr, rec, 2) == ENI_OK);
    CHECK(eni_bdf_finalize(&g_wr) == ENI_OK);

    CHECK(patch_channel_count(path, "0   "));
    eni_status_t zero = eni_bdf_open(&g_rd, path);
    CHECK(patch_channel_count(path, "257 "));
    eni_status_t over = eni_bdf_open(&g_rd, path);
    CHECK(patch_channel_count(path, "1   "));
    eni_status_t one = eni_bdf_open(&g_rd, path);
    eni_bdf_close(&g_rd);
    remove(path);
    CHECK(zero == ENI_ERR_CONFIG);
    CHECK(over == ENI_ERR_CONFIG);
    CHECK(one == ENI_OK);
    PASS();
}

static void test_create_errors(void)
{
    TEST(create_errors);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_bdf_create_err.bdf");
    make_header(&g_hdr, 1);
    CHECK(eni_bdf_create(NULL, path, &g_hdr) == ENI_ERR_INVALID);
    CHECK(eni_bdf_create(&g_wr, NULL, &g_hdr) == ENI_ERR_INVALID);
    CHECK(eni_bdf_create(&g_wr, path, NULL) == ENI_ERR_INVALID);
    char bad[600];
    temp_path(bad, sizeof(bad), "eni_no_such_dir_5c1e/x.bdf");
    CHECK(eni_bdf_create(&g_wr, bad, &g_hdr) == ENI_ERR_IO);
    PASS();
}

/* Writer-only calls refuse a reader and a finalized writer; reader-only
 * calls refuse a writer and a closed reader. */
static void test_wrong_mode_and_closed_handles(void)
{
    TEST(wrong_mode_and_closed_handles);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_bdf_modes.bdf");
    make_header(&g_hdr, 1);
    double rec[2] = {5.0, 6.0};
    double got[2];
    CHECK(eni_bdf_create(&g_wr, path, &g_hdr) == ENI_OK);
    CHECK(eni_bdf_write_record(NULL, rec, 2) == ENI_ERR_INVALID);
    CHECK(eni_bdf_write_record(&g_wr, NULL, 2) == ENI_ERR_INVALID);
    CHECK(eni_bdf_read_record(&g_wr, 0, got, 2) == ENI_ERR_INVALID);
    CHECK(eni_bdf_write_record(&g_wr, rec, 2) == ENI_OK);
    CHECK(eni_bdf_finalize(&g_wr) == ENI_OK);
    CHECK(eni_bdf_finalize(&g_wr) == ENI_ERR_INVALID);
    CHECK(eni_bdf_write_record(&g_wr, rec, 2) == ENI_ERR_INVALID);
    CHECK(eni_bdf_finalize(NULL) == ENI_ERR_INVALID);

    CHECK(eni_bdf_open(&g_rd, path) == ENI_OK);
    eni_status_t w_on_r   = eni_bdf_write_record(&g_rd, rec, 2);
    eni_status_t fin_on_r = eni_bdf_finalize(&g_rd);
    eni_status_t null_out = eni_bdf_read_record(&g_rd, 0, NULL, 2);
    eni_status_t null_bdf = eni_bdf_read_record(NULL, 0, got, 2);
    eni_bdf_close(&g_rd);
    eni_bdf_close(&g_rd);                   /* second close is a no-op */
    eni_bdf_close(NULL);
    eni_status_t closed = eni_bdf_read_record(&g_rd, 0, got, 2);
    remove(path);
    CHECK(w_on_r == ENI_ERR_INVALID);
    CHECK(fin_on_r == ENI_ERR_INVALID);
    CHECK(null_out == ENI_ERR_INVALID);
    CHECK(null_bdf == ENI_ERR_INVALID);
    CHECK(closed == ENI_ERR_INVALID);
    PASS();
}

int main(void)
{
    printf("=== BDF+ reader/writer tests ===\n");

    test_conversion_null_channel();
    test_conversion_range_ends();
    test_conversion_rounds_to_nearest();
    test_conversion_clamps_to_24_bits();

    test_roundtrip_multi_channel_multi_record();
    test_24bit_encoding_and_sign_extension();

    test_header_fields_roundtrip();
    test_header_defaults_and_signature();

    test_read_record_index_bounds();
    test_read_record_short_buffer();

    test_open_errors();
    test_open_rejects_channel_count_out_of_range();
    test_create_errors();
    test_wrong_mode_and_closed_handles();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
