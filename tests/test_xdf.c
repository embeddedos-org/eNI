// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Tests for common/src/xdf.c (XDF reader/writer), through eni/xdf.h.
// Covers: stream header round trip, samples of several streams in one file,
//         chunks longer than 255 bytes, read_samples limits, clock offsets and
//         their 64-entry cap, the 32-stream limit, and the error paths of
//         every entry point.
//
// tests/test_data_formats.c already covers sample_count after open and its
// bound against the file size; they are not repeated here.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eni/xdf.h"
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

/* File structs hold ENI_XDF_MAX_STREAMS streams: keep them off the stack. */
static eni_xdf_file_t g_wr;
static eni_xdf_file_t g_rd;

/* Build a path in the system temp directory, not a hard-coded /tmp. */
static void temp_path(char *out, size_t cap, const char *name)
{
    const char *dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = getenv("TEMP");
    if (!dir || !*dir) dir = getenv("TMP");
    if (!dir || !*dir) dir = ".";
    snprintf(out, cap, "%s/%s", dir, name);
}

static int write_bytes(const char *path, const void *data, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return 0;
    size_t n = len ? fwrite(data, 1, len, fp) : 0;
    fclose(fp);
    return n == len;
}

/* nominal_srate values are whole numbers so the header text holds them
 * exactly; channel_format is left empty (the writer's default). */
static eni_xdf_stream_t make_stream(int id, const char *name, const char *type,
                                    int channels, double srate)
{
    eni_xdf_stream_t s;
    memset(&s, 0, sizeof(s));
    s.stream_id = id;
    snprintf(s.name, sizeof(s.name), "%s", name);
    snprintf(s.type, sizeof(s.type), "%s", type);
    s.channel_count = channels;
    s.nominal_srate = srate;
    return s;
}

static const eni_xdf_stream_t *find_stream(const eni_xdf_file_t *x, int id)
{
    for (int i = 0; i < x->stream_count; i++)
        if (x->streams[i].stream_id == id) return &x->streams[i];
    return NULL;
}

/* ---------- headers ---------- */

static void test_stream_headers_roundtrip(void)
{
    TEST(stream_headers_roundtrip);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_xdf_headers.xdf");
    eni_xdf_stream_t eeg = make_stream(7, "BioSemi", "EEG", 4, 256.0);
    eni_xdf_stream_t mrk = make_stream(9, "Markers-1", "Markers", 1, 0.0);
    CHECK(eni_xdf_create(&g_wr, path) == ENI_OK);
    CHECK(eni_xdf_add_stream(&g_wr, &eeg) == ENI_OK);
    CHECK(eni_xdf_add_stream(&g_wr, &mrk) == ENI_OK);
    CHECK(g_wr.stream_count == 2);
    CHECK(eni_xdf_finalize(&g_wr) == ENI_OK);
    CHECK(g_wr.fp == NULL && !g_wr.writing);
    CHECK(eni_data_format_detect_file(path) == ENI_FORMAT_XDF);

    CHECK(eni_xdf_open(&g_rd, path) == ENI_OK);
    eni_xdf_close(&g_rd);
    remove(path);
    CHECK(g_rd.stream_count == 2);
    CHECK(strstr(g_rd.file_header, "<version>1.0</version>") != NULL);
    const eni_xdf_stream_t *a = &g_rd.streams[0], *b = &g_rd.streams[1];
    CHECK(a->stream_id == 7);
    CHECK(strcmp(a->name, "BioSemi") == 0);
    CHECK(strcmp(a->type, "EEG") == 0);
    CHECK(a->channel_count == 4);
    CHECK(a->nominal_srate == 256.0);
    CHECK(strcmp(a->channel_format, "double64") == 0);
    CHECK(a->sample_count == 0);
    CHECK(a->clock_offset_count == 0);
    CHECK(b->stream_id == 9);
    CHECK(strcmp(b->name, "Markers-1") == 0);
    CHECK(strcmp(b->type, "Markers") == 0);
    CHECK(b->channel_count == 1);
    CHECK(b->nominal_srate == 0.0);
    PASS();
}

/* ---------- samples ---------- */

/* Chunks of two streams interleaved: each stream reads back its own values,
 * in the order written, and none of the other stream's. */
static void test_samples_of_interleaved_streams(void)
{
    TEST(samples_of_interleaved_streams);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_xdf_interleaved.xdf");
    eni_xdf_stream_t eeg = make_stream(3, "EEG", "EEG", 2, 500.0);
    eni_xdf_stream_t aux = make_stream(4, "AUX", "Misc", 1, 100.0);
    double e0[4] = {1.5, -2.5, 3.5, -4.5};
    double a0[3] = {100.0, 200.0, 300.0};
    double e1[2] = {5.25, -6.25};
    CHECK(eni_xdf_create(&g_wr, path) == ENI_OK);
    CHECK(eni_xdf_add_stream(&g_wr, &eeg) == ENI_OK);
    CHECK(eni_xdf_add_stream(&g_wr, &aux) == ENI_OK);
    CHECK(eni_xdf_write_samples(&g_wr, 3, e0, 4) == ENI_OK);
    CHECK(eni_xdf_write_samples(&g_wr, 4, a0, 3) == ENI_OK);
    CHECK(eni_xdf_write_samples(&g_wr, 3, e1, 2) == ENI_OK);
    CHECK(eni_xdf_finalize(&g_wr) == ENI_OK);

    CHECK(eni_xdf_open(&g_rd, path) == ENI_OK);
    double eg[16], ag[16];
    int ne = -1, na = -1;
    eni_status_t se = eni_xdf_read_samples(&g_rd, 3, eg, 16, &ne);
    eni_status_t sa = eni_xdf_read_samples(&g_rd, 4, ag, 16, &na);
    eni_xdf_close(&g_rd);
    remove(path);
    CHECK(se == ENI_OK && sa == ENI_OK);
    CHECK(ne == 6);
    const double ewant[6] = {1.5, -2.5, 3.5, -4.5, 5.25, -6.25};
    for (int i = 0; i < 6; i++) CHECK(eg[i] == ewant[i]);
    CHECK(na == 3);
    for (int i = 0; i < 3; i++) CHECK(ag[i] == a0[i]);
    PASS();
}

/* A chunk whose length does not fit in one byte (more than 255) uses the
 * 4-byte length form; writer and reader must agree on it. */
static void test_long_chunk_roundtrip(void)
{
    TEST(long_chunk_roundtrip);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_xdf_long.xdf");
    enum { N = 100 };                       /* 100 * 8 + 6 = 806 bytes */
    double vals[N];
    for (int i = 0; i < N; i++) vals[i] = (double)i * 0.125 - 3.0;
    eni_xdf_stream_t s = make_stream(1, "Long", "EEG", 1, 1000.0);
    CHECK(eni_xdf_create(&g_wr, path) == ENI_OK);
    CHECK(eni_xdf_add_stream(&g_wr, &s) == ENI_OK);
    CHECK(eni_xdf_write_samples(&g_wr, 1, vals, N) == ENI_OK);
    double tail[1] = {42.0};
    CHECK(eni_xdf_write_samples(&g_wr, 1, tail, 1) == ENI_OK);
    CHECK(eni_xdf_finalize(&g_wr) == ENI_OK);

    CHECK(eni_xdf_open(&g_rd, path) == ENI_OK);
    static double got[N + 8];
    int n = -1;
    eni_status_t st = eni_xdf_read_samples(&g_rd, 1, got, N + 8, &n);
    int64_t count = g_rd.streams[0].sample_count;
    eni_xdf_close(&g_rd);
    remove(path);
    CHECK(st == ENI_OK);
    CHECK(n == N + 1);
    for (int i = 0; i < N; i++) CHECK(got[i] == vals[i]);
    CHECK(got[N] == 42.0);
    CHECK(count == N + 1);
    PASS();
}

/* read_samples stores at most max_samples values and leaves the rest of the
 * buffer alone; it can be called again on the same handle (it rewinds);
 * a stream with no samples, or an id with no stream, reads 0. */
static void test_read_samples_limits(void)
{
    TEST(read_samples_limits);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_xdf_limits.xdf");
    eni_xdf_stream_t s = make_stream(5, "S", "EEG", 1, 250.0);
    eni_xdf_stream_t e = make_stream(6, "Empty", "EEG", 1, 250.0);
    double v0[3] = {1.0, 2.0, 3.0}, v1[3] = {4.0, 5.0, 6.0};
    CHECK(eni_xdf_create(&g_wr, path) == ENI_OK);
    CHECK(eni_xdf_add_stream(&g_wr, &s) == ENI_OK);
    CHECK(eni_xdf_add_stream(&g_wr, &e) == ENI_OK);
    CHECK(eni_xdf_write_samples(&g_wr, 5, v0, 3) == ENI_OK);
    CHECK(eni_xdf_write_samples(&g_wr, 5, v1, 3) == ENI_OK);
    CHECK(eni_xdf_finalize(&g_wr) == ENI_OK);

    CHECK(eni_xdf_open(&g_rd, path) == ENI_OK);
    double buf[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
    int n4 = -1, n0 = -1, nall = -1, nempty = -1, nnone = -1;
    eni_status_t s4 = eni_xdf_read_samples(&g_rd, 5, buf, 4, &n4);
    double after4[8];
    memcpy(after4, buf, sizeof(buf));
    double zero[2] = {-1, -1};
    eni_status_t s0 = eni_xdf_read_samples(&g_rd, 5, zero, 0, &n0);
    double all[8];
    eni_status_t sall = eni_xdf_read_samples(&g_rd, 5, all, 8, &nall);
    eni_status_t sempty = eni_xdf_read_samples(&g_rd, 6, buf, 8, &nempty);
    eni_status_t snone = eni_xdf_read_samples(&g_rd, 77, buf, 8, &nnone);
    eni_xdf_close(&g_rd);
    remove(path);
    CHECK(s4 == ENI_OK && n4 == 4);
    CHECK(after4[0] == 1.0 && after4[1] == 2.0 && after4[2] == 3.0 && after4[3] == 4.0);
    CHECK(after4[4] == -1.0 && after4[5] == -1.0);
    CHECK(s0 == ENI_OK && n0 == 0 && zero[0] == -1.0);
    CHECK(sall == ENI_OK && nall == 6);
    for (int i = 0; i < 6; i++) CHECK(all[i] == (double)(i + 1));
    CHECK(sempty == ENI_OK && nempty == 0);
    CHECK(snone == ENI_OK && nnone == 0);
    PASS();
}

/* ---------- clock offsets ---------- */

static void test_clock_offsets(void)
{
    TEST(clock_offsets);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_xdf_clock.xdf");
    eni_xdf_stream_t a = make_stream(1, "A", "EEG", 1, 100.0);
    eni_xdf_stream_t b = make_stream(2, "B", "EEG", 1, 100.0);
    CHECK(eni_xdf_create(&g_wr, path) == ENI_OK);
    CHECK(eni_xdf_add_stream(&g_wr, &a) == ENI_OK);
    CHECK(eni_xdf_add_stream(&g_wr, &b) == ENI_OK);
    CHECK(eni_xdf_write_clock_offset(&g_wr, 1, 0.125) == ENI_OK);
    CHECK(eni_xdf_write_clock_offset(&g_wr, 99, 7.0) == ENI_OK); /* no such stream */
    CHECK(eni_xdf_write_clock_offset(&g_wr, 1, -0.5) == ENI_OK);
    /* Stream 2 gets more offsets than the 64 a stream can hold */
    for (int i = 0; i < 70; i++)
        CHECK(eni_xdf_write_clock_offset(&g_wr, 2, (double)i) == ENI_OK);
    double v[2] = {1.0, 2.0};
    CHECK(eni_xdf_write_samples(&g_wr, 1, v, 2) == ENI_OK);
    CHECK(eni_xdf_finalize(&g_wr) == ENI_OK);

    CHECK(eni_xdf_open(&g_rd, path) == ENI_OK);
    double got[4];
    int n = -1;
    eni_status_t st = eni_xdf_read_samples(&g_rd, 1, got, 4, &n);
    eni_xdf_close(&g_rd);
    remove(path);
    const eni_xdf_stream_t *sa = find_stream(&g_rd, 1);
    const eni_xdf_stream_t *sb = find_stream(&g_rd, 2);
    CHECK(g_rd.stream_count == 2);
    CHECK(sa && sb);
    CHECK(sa->clock_offset_count == 2);
    CHECK(sa->clock_offsets[0] == 0.125);
    CHECK(sa->clock_offsets[1] == -0.5);
    CHECK(sb->clock_offset_count == 64);
    CHECK(sb->clock_offsets[0] == 0.0);
    CHECK(sb->clock_offsets[63] == 63.0);
    /* Offset chunks do not disturb the samples after them */
    CHECK(st == ENI_OK && n == 2 && got[0] == 1.0 && got[1] == 2.0);
    PASS();
}

/* ---------- stream limit ---------- */

static void test_stream_limit(void)
{
    TEST(stream_limit);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_xdf_maxstreams.xdf");
    CHECK(eni_xdf_create(&g_wr, path) == ENI_OK);
    for (int i = 0; i < ENI_XDF_MAX_STREAMS; i++) {
        char name[16];
        snprintf(name, sizeof(name), "S%d", i);
        eni_xdf_stream_t s = make_stream(100 + i, name, "EEG", 1, 10.0);
        CHECK(eni_xdf_add_stream(&g_wr, &s) == ENI_OK);
    }
    eni_xdf_stream_t extra = make_stream(999, "Extra", "EEG", 1, 10.0);
    eni_status_t over = eni_xdf_add_stream(&g_wr, &extra);
    int count_after = g_wr.stream_count;
    CHECK(eni_xdf_finalize(&g_wr) == ENI_OK);

    CHECK(eni_xdf_open(&g_rd, path) == ENI_OK);
    eni_xdf_close(&g_rd);
    remove(path);
    CHECK(over == ENI_ERR_OVERFLOW);
    CHECK(count_after == ENI_XDF_MAX_STREAMS);
    CHECK(g_rd.stream_count == ENI_XDF_MAX_STREAMS);
    CHECK(g_rd.streams[0].stream_id == 100);
    CHECK(strcmp(g_rd.streams[0].name, "S0") == 0);
    CHECK(g_rd.streams[ENI_XDF_MAX_STREAMS - 1].stream_id == 100 + ENI_XDF_MAX_STREAMS - 1);
    CHECK(find_stream(&g_rd, 999) == NULL);
    PASS();
}

/* ---------- error paths ---------- */

static void test_open_errors(void)
{
    TEST(open_errors);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_xdf_no_such_file_91d2.xdf");
    remove(path);
    CHECK(eni_xdf_open(NULL, path) == ENI_ERR_INVALID);
    CHECK(eni_xdf_open(&g_rd, NULL) == ENI_ERR_INVALID);
    CHECK(eni_xdf_open(&g_rd, path) == ENI_ERR_IO);

    temp_path(path, sizeof(path), "eni_test_xdf_badmagic.xdf");
    CHECK(write_bytes(path, "XDG:\x01\x02\x01\x00", 8));
    eni_status_t bad = eni_xdf_open(&g_rd, path);
    CHECK(write_bytes(path, "XD", 2));
    eni_status_t shrt = eni_xdf_open(&g_rd, path);
    CHECK(write_bytes(path, NULL, 0));
    eni_status_t empty = eni_xdf_open(&g_rd, path);
    /* Magic alone: no chunks, no streams */
    CHECK(write_bytes(path, "XDF:", 4));
    eni_status_t bare = eni_xdf_open(&g_rd, path);
    int bare_streams = g_rd.stream_count;
    eni_xdf_close(&g_rd);
    remove(path);
    CHECK(bad == ENI_ERR_CONFIG);
    CHECK(shrt == ENI_ERR_CONFIG);
    CHECK(empty == ENI_ERR_CONFIG);
    CHECK(bare == ENI_OK);
    CHECK(bare_streams == 0);
    PASS();
}

static void test_create_errors(void)
{
    TEST(create_errors);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_xdf_create_err.xdf");
    CHECK(eni_xdf_create(NULL, path) == ENI_ERR_INVALID);
    CHECK(eni_xdf_create(&g_wr, NULL) == ENI_ERR_INVALID);
    char bad[600];
    temp_path(bad, sizeof(bad), "eni_no_such_dir_91d2/x.xdf");
    CHECK(eni_xdf_create(&g_wr, bad) == ENI_ERR_IO);
    PASS();
}

/* Writer-only calls refuse NULL, a finalized writer and a reader;
 * read_samples refuses NULL and a closed reader. */
static void test_wrong_mode_and_closed_handles(void)
{
    TEST(wrong_mode_and_closed_handles);
    char path[512];
    temp_path(path, sizeof(path), "eni_test_xdf_modes.xdf");
    eni_xdf_stream_t s = make_stream(1, "S", "EEG", 1, 10.0);
    double v[1] = {1.0};
    double got[2];
    int n = 0;
    CHECK(eni_xdf_create(&g_wr, path) == ENI_OK);
    CHECK(eni_xdf_add_stream(NULL, &s) == ENI_ERR_INVALID);
    CHECK(eni_xdf_add_stream(&g_wr, NULL) == ENI_ERR_INVALID);
    CHECK(eni_xdf_add_stream(&g_wr, &s) == ENI_OK);
    CHECK(eni_xdf_write_samples(NULL, 1, v, 1) == ENI_ERR_INVALID);
    CHECK(eni_xdf_write_samples(&g_wr, 1, NULL, 1) == ENI_ERR_INVALID);
    CHECK(eni_xdf_write_clock_offset(NULL, 1, 0.0) == ENI_ERR_INVALID);
    CHECK(eni_xdf_write_samples(&g_wr, 1, v, 1) == ENI_OK);
    CHECK(eni_xdf_finalize(NULL) == ENI_ERR_INVALID);
    CHECK(eni_xdf_finalize(&g_wr) == ENI_OK);
    CHECK(eni_xdf_finalize(&g_wr) == ENI_ERR_INVALID);
    CHECK(eni_xdf_add_stream(&g_wr, &s) == ENI_ERR_INVALID);
    CHECK(eni_xdf_write_samples(&g_wr, 1, v, 1) == ENI_ERR_INVALID);
    CHECK(eni_xdf_write_clock_offset(&g_wr, 1, 0.0) == ENI_ERR_INVALID);

    CHECK(eni_xdf_open(&g_rd, path) == ENI_OK);
    eni_status_t add_r  = eni_xdf_add_stream(&g_rd, &s);
    eni_status_t ws_r   = eni_xdf_write_samples(&g_rd, 1, v, 1);
    eni_status_t clk_r  = eni_xdf_write_clock_offset(&g_rd, 1, 0.0);
    eni_status_t fin_r  = eni_xdf_finalize(&g_rd);
    eni_status_t null_x = eni_xdf_read_samples(NULL, 1, got, 2, &n);
    eni_status_t null_b = eni_xdf_read_samples(&g_rd, 1, NULL, 2, &n);
    eni_status_t null_n = eni_xdf_read_samples(&g_rd, 1, got, 2, NULL);
    eni_status_t ok     = eni_xdf_read_samples(&g_rd, 1, got, 2, &n);
    int n_ok = n;
    eni_xdf_close(&g_rd);
    eni_xdf_close(&g_rd);                   /* second close is a no-op */
    eni_xdf_close(NULL);
    eni_status_t closed = eni_xdf_read_samples(&g_rd, 1, got, 2, &n);
    remove(path);
    CHECK(add_r == ENI_ERR_INVALID);
    CHECK(ws_r == ENI_ERR_INVALID);
    CHECK(clk_r == ENI_ERR_INVALID);
    CHECK(fin_r == ENI_ERR_INVALID);
    CHECK(null_x == ENI_ERR_INVALID);
    CHECK(null_b == ENI_ERR_INVALID);
    CHECK(null_n == ENI_ERR_INVALID);
    CHECK(ok == ENI_OK && n_ok == 1 && got[0] == 1.0);
    CHECK(closed == ENI_ERR_INVALID);
    PASS();
}

int main(void)
{
    printf("=== XDF reader/writer tests ===\n");

    test_stream_headers_roundtrip();
    test_samples_of_interleaved_streams();
    test_long_chunk_roundtrip();
    test_read_samples_limits();
    test_clock_offsets();
    test_stream_limit();

    test_open_errors();
    test_create_errors();
    test_wrong_mode_and_closed_handles();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
