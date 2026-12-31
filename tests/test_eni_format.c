// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Tests for common/src/eni_format.c (eNI native format), through
// eni/eni_format.h.
// Covers: header and channel round trip, the on-disk header, channel, data
//         and event chunk layout, float32 sample storage, chunks the reader
//         must skip (events, unknown tags, empty data, a trailing partial
//         sample, oversized channel chunks), read limits, and the error paths
//         of every entry point.
//
// tests/test_data_formats.c already covers reading one file in calls smaller
// than a data chunk; it is not repeated here.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "eni/eni_format.h"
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
static eni_native_file_t g_wr;
static eni_native_file_t g_rd;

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

static int write_bytes(const char *path, const void *data, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return 0;
    size_t n = len ? fwrite(data, 1, len, fp) : 0;
    fclose(fp);
    return n == len;
}

/* Little-endian helpers for building and checking files byte by byte. */
static size_t put_u16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)(v & 0xFF); p[1] = (unsigned char)(v >> 8);
    return 2;
}

static size_t put_u32(unsigned char *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) p[i] = (unsigned char)((v >> (8 * i)) & 0xFF);
    return 4;
}

static size_t put_f32(unsigned char *p, float f)
{
    uint32_t v;
    memcpy(&v, &f, 4);
    return put_u32(p, v);
}

static uint16_t get_u16(const unsigned char *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static uint32_t get_u32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* A 32-byte file header with every reserved byte zero. */
static size_t put_header(unsigned char *p, uint32_t channels, uint32_t rate)
{
    memset(p, 0, 32);
    memcpy(p, "ENI1", 4);
    put_u16(p + 4, 1);
    put_u16(p + 6, 0);
    put_u32(p + 8, channels);
    put_u32(p + 12, rate);
    return 32;
}

static size_t put_chunk_head(unsigned char *p, uint16_t tag, uint32_t len)
{
    put_u16(p, tag);
    put_u32(p + 2, len);
    return 6;
}

/* Sample rates are whole numbers: the header stores whole Hz. */
static void make_header(eni_data_header_t *h, int ns, double rate)
{
    eni_data_header_init(h);
    h->num_channels = ns;
    for (int i = 0; i < ns; i++) {
        snprintf(h->channels[i].label, sizeof(h->channels[i].label), "EEG %d", i + 1);
        h->channels[i].sample_rate = rate;
    }
}

/* ---------- round trip ---------- */

static void test_header_roundtrip(void)
{
    TEST(header_roundtrip);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_native_header.eni");
    make_header(&g_hdr, 3, 500.0);
    strcpy(g_hdr.channels[0].label, "Fp1");
    strcpy(g_hdr.channels[1].label, "Fp2");
    strcpy(g_hdr.channels[2].label, "Cz");
    CHECK(eni_native_create(&g_wr, path, &g_hdr, 0x0002) == ENI_OK);
    CHECK(g_wr.writing && g_wr.flags == 0x0002);
    CHECK(g_wr.header.format == ENI_FORMAT_ENI);
    CHECK(eni_native_finalize(&g_wr) == ENI_OK);
    CHECK(g_wr.fp == NULL && !g_wr.writing);
    CHECK(eni_data_format_detect_file(path) == ENI_FORMAT_ENI);

    CHECK(eni_native_open(&g_rd, path) == ENI_OK);
    eni_native_close(&g_rd);
    remove(path);
    CHECK(g_rd.header.format == ENI_FORMAT_ENI);
    CHECK(!g_rd.writing);
    CHECK(g_rd.flags == 0x0002);
    CHECK(g_rd.header.num_channels == 3);
    CHECK(strcmp(g_rd.header.channels[0].label, "Fp1") == 0);
    CHECK(strcmp(g_rd.header.channels[1].label, "Fp2") == 0);
    CHECK(strcmp(g_rd.header.channels[2].label, "Cz") == 0);
    for (int i = 0; i < 3; i++) CHECK(g_rd.header.channels[i].sample_rate == 500.0);
    PASS();
}

/* A label of 79 characters, the most the 80-byte field holds with its NUL,
 * comes back whole; a longer one is cut to 79. */
static void test_label_full_width(void)
{
    TEST(label_full_width);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_native_label.eni");
    make_header(&g_hdr, 1, 256.0);
    char label[80];
    for (int i = 0; i < 79; i++) label[i] = (char)('A' + i % 26);
    label[79] = '\0';
    memcpy(g_hdr.channels[0].label, label, 80);
    CHECK(eni_native_create(&g_wr, path, &g_hdr, 0) == ENI_OK);
    CHECK(eni_native_finalize(&g_wr) == ENI_OK);
    CHECK(eni_native_open(&g_rd, path) == ENI_OK);
    eni_native_close(&g_rd);
    remove(path);
    CHECK(strlen(g_rd.header.channels[0].label) == 79);
    CHECK(strcmp(g_rd.header.channels[0].label, label) == 0);
    PASS();
}

/* ---------- on-disk layout ---------- */

static void test_file_layout(void)
{
    TEST(file_layout);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_native_layout.eni");
    make_header(&g_hdr, 2, 250.0);
    double s[2] = {1.5, -2.0};
    CHECK(eni_native_create(&g_wr, path, &g_hdr, 0) == ENI_OK);
    CHECK(eni_native_write_samples(&g_wr, s, 2) == ENI_OK);
    CHECK(eni_native_write_event(&g_wr, 0.75, "go") == ENI_OK);
    CHECK(eni_native_finalize(&g_wr) == ENI_OK);

    unsigned char raw[512];
    long n = read_file(path, raw, (long)sizeof(raw));
    remove(path);
    /* header 32 + 2 channel chunks (6 + 80) + data (6 + 8) + event (6 + 8 + 2) */
    CHECK(n == 32 + 2 * 86 + 14 + 16);
    CHECK(memcmp(raw, "ENI1", 4) == 0);
    CHECK(get_u16(raw + 4) == ENI_FMT_VERSION);
    CHECK(get_u16(raw + 6) == 0);
    CHECK(get_u32(raw + 8) == 2);
    CHECK(get_u32(raw + 12) == 250);
    const unsigned char *c0 = raw + 32, *c1 = raw + 32 + 86;
    CHECK(get_u16(c0) == ENI_FMT_CHUNK_CHANNEL && get_u32(c0 + 2) == 80);
    CHECK(strcmp((const char *)c0 + 6, "EEG 1") == 0);
    CHECK(get_u16(c1) == ENI_FMT_CHUNK_CHANNEL && get_u32(c1 + 2) == 80);
    CHECK(strcmp((const char *)c1 + 6, "EEG 2") == 0);
    const unsigned char *d = raw + 32 + 2 * 86;
    CHECK(get_u16(d) == ENI_FMT_CHUNK_DATA && get_u32(d + 2) == 8);
    float f0, f1;
    memcpy(&f0, d + 6, 4);
    memcpy(&f1, d + 10, 4);
    CHECK(f0 == 1.5f && f1 == -2.0f);
    const unsigned char *e = d + 14;
    CHECK(get_u16(e) == ENI_FMT_CHUNK_EVENT && get_u32(e + 2) == 10);
    double ts;
    memcpy(&ts, e + 6, 8);
    CHECK(ts == 0.75);
    CHECK(memcmp(e + 14, "go", 2) == 0);
    PASS();
}

/* ---------- samples ---------- */

/* Samples are stored as float32: values a float holds exactly come back
 * exactly, others come back as their float rounding. */
static void test_samples_are_float32(void)
{
    TEST(samples_are_float32);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_native_float.eni");
    make_header(&g_hdr, 1, 256.0);
    double in[5] = {1.5, -2.25, 1048576.0, 0.1, -1e-3};
    CHECK(eni_native_create(&g_wr, path, &g_hdr, 0) == ENI_OK);
    CHECK(eni_native_write_samples(&g_wr, in, 5) == ENI_OK);
    CHECK(eni_native_finalize(&g_wr) == ENI_OK);
    CHECK(eni_native_open(&g_rd, path) == ENI_OK);
    double got[8];
    int n = -1;
    eni_status_t st = eni_native_read_samples(&g_rd, got, 8, &n);
    eni_native_close(&g_rd);
    remove(path);
    CHECK(st == ENI_OK && n == 5);
    CHECK(got[0] == 1.5 && got[1] == -2.25 && got[2] == 1048576.0);
    CHECK(got[3] == (double)0.1f && got[3] != 0.1);
    CHECK(got[4] == (double)-1e-3f);
    PASS();
}

/* An empty data chunk and an event chunk sit between samples: the reader
 * returns only the samples, in order. */
static void test_empty_data_chunk_and_events_skipped(void)
{
    TEST(empty_data_chunk_and_events_skipped);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_native_skip.eni");
    make_header(&g_hdr, 1, 256.0);
    double a[2] = {1.0, 2.0}, b[2] = {3.0, 4.0};
    CHECK(eni_native_create(&g_wr, path, &g_hdr, 0) == ENI_OK);
    CHECK(eni_native_write_event(&g_wr, 0.0, "start") == ENI_OK);
    CHECK(eni_native_write_samples(&g_wr, a, 2) == ENI_OK);
    CHECK(eni_native_write_samples(&g_wr, a, 0) == ENI_OK);
    CHECK(eni_native_write_event(&g_wr, 1.0, "") == ENI_OK);
    CHECK(eni_native_write_samples(&g_wr, b, 2) == ENI_OK);
    CHECK(eni_native_write_event(&g_wr, 2.0, "end") == ENI_OK);
    CHECK(eni_native_finalize(&g_wr) == ENI_OK);
    CHECK(eni_native_open(&g_rd, path) == ENI_OK);
    double got[8] = {0};
    int n = -1, again = -1;
    eni_status_t st = eni_native_read_samples(&g_rd, got, 8, &n);
    eni_status_t st2 = eni_native_read_samples(&g_rd, got + 4, 4, &again);
    eni_native_close(&g_rd);
    remove(path);
    CHECK(st == ENI_OK && n == 4);
    for (int i = 0; i < 4; i++) CHECK(got[i] == (double)(i + 1));
    CHECK(st2 == ENI_OK && again == 0);           /* end of file */
    PASS();
}

/* A hand-built file: a channel chunk longer than 80 bytes (the tail is
 * skipped), a non-channel chunk where a channel was expected (skipped), a
 * chunk with an unknown tag, and a data chunk whose length is not a multiple
 * of 4 (the partial sample is skipped). */
static void test_reader_skips_what_it_does_not_use(void)
{
    TEST(reader_skips_what_it_does_not_use);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_native_crafted.eni");
    unsigned char buf[512];
    size_t p = put_header(buf, 2, 128);
    p += put_chunk_head(buf + p, ENI_FMT_CHUNK_CHANNEL, 84);
    memset(buf + p, 0, 84);
    memcpy(buf + p, "O1", 2);
    memcpy(buf + p + 80, "XXXX", 4);
    p += 84;
    p += put_chunk_head(buf + p, ENI_FMT_CHUNK_META, 5);
    memcpy(buf + p, "meta!", 5);
    p += 5;
    p += put_chunk_head(buf + p, ENI_FMT_CHUNK_DATA, 6);   /* 1 sample + 2 bytes */
    p += put_f32(buf + p, 1.0f);
    buf[p++] = 0xAA; buf[p++] = 0xBB;
    p += put_chunk_head(buf + p, 0x7777, 8);   /* unknown tag, float-sized */
    p += put_f32(buf + p, 99.0f);
    p += put_f32(buf + p, 98.0f);
    p += put_chunk_head(buf + p, ENI_FMT_CHUNK_DATA, 8);
    p += put_f32(buf + p, 2.0f);
    p += put_f32(buf + p, -3.0f);
    CHECK(write_bytes(path, buf, p));

    CHECK(eni_native_open(&g_rd, path) == ENI_OK);
    double got[8] = {0};
    int n = -1;
    eni_status_t st = eni_native_read_samples(&g_rd, got, 8, &n);
    eni_native_close(&g_rd);
    remove(path);
    CHECK(g_rd.header.num_channels == 2);
    CHECK(strcmp(g_rd.header.channels[0].label, "O1") == 0);
    CHECK(g_rd.header.channels[0].sample_rate == 128.0);
    CHECK(g_rd.header.channels[1].label[0] == '\0');
    CHECK(st == ENI_OK && n == 3);
    CHECK(got[0] == 1.0 && got[1] == 2.0 && got[2] == -3.0);
    PASS();
}

static void test_read_limits(void)
{
    TEST(read_limits);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_native_limits.eni");
    make_header(&g_hdr, 1, 256.0);
    double a[3] = {9.0, 8.0, 7.0};
    CHECK(eni_native_create(&g_wr, path, &g_hdr, 0) == ENI_OK);
    CHECK(eni_native_write_samples(&g_wr, a, 3) == ENI_OK);
    CHECK(eni_native_finalize(&g_wr) == ENI_OK);
    CHECK(eni_native_open(&g_rd, path) == ENI_OK);
    double got[4] = {-1, -1, -1, -1};
    int n0 = -1, n2 = -1, n_rest = -1;
    eni_status_t s0 = eni_native_read_samples(&g_rd, got, 0, &n0);
    double g0 = got[0];
    eni_status_t s2 = eni_native_read_samples(&g_rd, got, 2, &n2);
    double g2 = got[2];
    double rest[4] = {0};
    eni_status_t sr = eni_native_read_samples(&g_rd, rest, 4, &n_rest);
    eni_native_close(&g_rd);
    remove(path);
    CHECK(s0 == ENI_OK && n0 == 0 && g0 == -1.0);
    CHECK(s2 == ENI_OK && n2 == 2 && got[0] == 9.0 && got[1] == 8.0);
    CHECK(g2 == -1.0);
    CHECK(sr == ENI_OK && n_rest == 1 && rest[0] == 7.0);
    PASS();
}

/* ---------- error paths ---------- */

static void test_open_errors(void)
{
    TEST(open_errors);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_native_no_such_file_3b7a.eni");
    remove(path);
    CHECK(eni_native_open(NULL, path) == ENI_ERR_INVALID);
    CHECK(eni_native_open(&g_rd, NULL) == ENI_ERR_INVALID);
    CHECK(eni_native_open(&g_rd, path) == ENI_ERR_IO);

    temp_path(path, sizeof(path), "eni_test_native_badmagic.eni");
    unsigned char buf[32];
    put_header(buf, 0, 256);
    buf[3] = '2';                                   /* "ENI2" */
    CHECK(write_bytes(path, buf, sizeof(buf)));
    eni_status_t bad = eni_native_open(&g_rd, path);
    CHECK(write_bytes(path, "ENI", 3));
    eni_status_t shrt = eni_native_open(&g_rd, path);
    CHECK(write_bytes(path, NULL, 0));
    eni_status_t empty = eni_native_open(&g_rd, path);
    remove(path);
    CHECK(bad == ENI_ERR_CONFIG);
    CHECK(shrt == ENI_ERR_CONFIG);
    CHECK(empty == ENI_ERR_CONFIG);
    PASS();
}

static void test_create_errors(void)
{
    TEST(create_errors);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_native_create_err.eni");
    make_header(&g_hdr, 1, 256.0);
    CHECK(eni_native_create(NULL, path, &g_hdr, 0) == ENI_ERR_INVALID);
    CHECK(eni_native_create(&g_wr, NULL, &g_hdr, 0) == ENI_ERR_INVALID);
    CHECK(eni_native_create(&g_wr, path, NULL, 0) == ENI_ERR_INVALID);
    char bad[600];
    temp_path(bad, sizeof(bad), "eni_no_such_dir_3b7a/x.eni");
    CHECK(eni_native_create(&g_wr, bad, &g_hdr, 0) == ENI_ERR_IO);
    PASS();
}

/* Writer-only calls refuse NULL, a finalized writer and a reader;
 * read_samples refuses NULL and a closed reader. */
static void test_wrong_mode_and_closed_handles(void)
{
    TEST(wrong_mode_and_closed_handles);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_native_modes.eni");
    make_header(&g_hdr, 1, 256.0);
    double v[1] = {4.0};
    double got[2];
    int n = 0;
    CHECK(eni_native_create(&g_wr, path, &g_hdr, 0) == ENI_OK);
    CHECK(eni_native_write_samples(NULL, v, 1) == ENI_ERR_INVALID);
    CHECK(eni_native_write_samples(&g_wr, NULL, 1) == ENI_ERR_INVALID);
    CHECK(eni_native_write_event(NULL, 0.0, "x") == ENI_ERR_INVALID);
    CHECK(eni_native_write_event(&g_wr, 0.0, NULL) == ENI_ERR_INVALID);
    CHECK(eni_native_write_samples(&g_wr, v, 1) == ENI_OK);
    CHECK(eni_native_finalize(NULL) == ENI_ERR_INVALID);
    CHECK(eni_native_finalize(&g_wr) == ENI_OK);
    CHECK(eni_native_finalize(&g_wr) == ENI_ERR_INVALID);
    CHECK(eni_native_write_samples(&g_wr, v, 1) == ENI_ERR_INVALID);
    CHECK(eni_native_write_event(&g_wr, 0.0, "x") == ENI_ERR_INVALID);

    CHECK(eni_native_open(&g_rd, path) == ENI_OK);
    eni_status_t ws_r   = eni_native_write_samples(&g_rd, v, 1);
    eni_status_t ev_r   = eni_native_write_event(&g_rd, 0.0, "x");
    eni_status_t fin_r  = eni_native_finalize(&g_rd);
    eni_status_t null_f = eni_native_read_samples(NULL, got, 2, &n);
    eni_status_t null_b = eni_native_read_samples(&g_rd, NULL, 2, &n);
    eni_status_t null_n = eni_native_read_samples(&g_rd, got, 2, NULL);
    eni_status_t ok     = eni_native_read_samples(&g_rd, got, 2, &n);
    int n_ok = n;
    eni_native_close(&g_rd);
    eni_native_close(&g_rd);                /* second close is a no-op */
    eni_native_close(NULL);
    eni_status_t closed = eni_native_read_samples(&g_rd, got, 2, &n);
    remove(path);
    CHECK(ws_r == ENI_ERR_INVALID);
    CHECK(ev_r == ENI_ERR_INVALID);
    CHECK(fin_r == ENI_ERR_INVALID);
    CHECK(null_f == ENI_ERR_INVALID);
    CHECK(null_b == ENI_ERR_INVALID);
    CHECK(null_n == ENI_ERR_INVALID);
    CHECK(ok == ENI_OK && n_ok == 1 && got[0] == 4.0);
    CHECK(closed == ENI_ERR_INVALID);
    PASS();
}

int main(void)
{
    printf("=== eNI native format tests ===\n");

    test_header_roundtrip();
    test_label_full_width();
    test_file_layout();

    test_samples_are_float32();
    test_empty_data_chunk_and_events_skipped();
    test_reader_skips_what_it_does_not_use();
    test_read_limits();

    test_open_errors();
    test_create_errors();
    test_wrong_mode_and_closed_handles();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
