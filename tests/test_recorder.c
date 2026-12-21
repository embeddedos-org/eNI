// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_recorder.c
 * @brief Unit tests for the recording engine: argument checks, the
 *        idle/recording/paused/stopped state machine, ring-buffer overflow,
 *        and EDF output read back through the EDF reader.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "eni/recorder.h"
#include "eni/edf.h"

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

/* Fail, release the recorder and return. */
#define CHECK(cond, msg) \
    do { if (!(cond)) { FAIL(msg); eni_recorder_destroy(&g_rec); return; } } while (0)

/* The recorder holds a 512 KiB ring and the EDF reader ~324 KiB: keep both
 * off the stack. */
static eni_recorder_t g_rec;
static eni_edf_file_t g_edf;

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

/* nch channels, spr samples per channel per record, physical range +/-100. */
static void make_header(eni_data_header_t *hdr, int nch, int spr)
{
    eni_data_header_init(hdr);
    hdr->num_channels = nch;
    hdr->record_duration = 1.0;
    for (int i = 0; i < nch; i++) {
        snprintf(hdr->channels[i].label, ENI_DATA_MAX_LABEL, "Ch%d", i);
        hdr->channels[i].physical_min = -100.0;
        hdr->channels[i].physical_max = 100.0;
        hdr->channels[i].digital_min = -32768;
        hdr->channels[i].digital_max = 32767;
        hdr->channels[i].samples_per_record = spr;
        hdr->channels[i].sample_rate = (double)spr;
    }
}

static void test_init_args(void)
{
    TEST(init_invalid_args);
    eni_data_header_t hdr;
    make_header(&hdr, 1, 4);
    if (eni_recorder_init(NULL, ENI_FORMAT_EDF, &hdr) != ENI_ERR_INVALID) { FAIL("NULL rec"); return; }
    if (eni_recorder_init(&g_rec, ENI_FORMAT_EDF, NULL) != ENI_ERR_INVALID) { FAIL("NULL header"); return; }

    CHECK(eni_recorder_init(&g_rec, ENI_FORMAT_EDF, &hdr) == ENI_OK, "init");
    CHECK(g_rec.state == ENI_RECORDER_IDLE, "state after init");
    CHECK(g_rec.header.num_channels == 1 && g_rec.header.channels[0].samples_per_record == 4,
          "header not copied");
    CHECK(eni_recorder_start(&g_rec, NULL) == ENI_ERR_INVALID, "start NULL path");
    CHECK(eni_recorder_start(NULL, "x") == ENI_ERR_INVALID, "start NULL rec");
    eni_recorder_destroy(&g_rec);
    eni_recorder_destroy(NULL); /* must not crash */
    PASS();
}

static void test_state_machine_while_idle(void)
{
    TEST(idle_rejects_push_pause_resume);
    eni_data_header_t hdr;
    make_header(&hdr, 1, 4);
    const double s[2] = { 1.0, 2.0 };
    CHECK(eni_recorder_init(&g_rec, ENI_FORMAT_EDF, &hdr) == ENI_OK, "init");
    CHECK(eni_recorder_push_samples(&g_rec, s, 2) == ENI_ERR_RUNTIME, "push while idle");
    CHECK(eni_recorder_pause(&g_rec) == ENI_ERR_INVALID, "pause while idle");
    CHECK(eni_recorder_resume(&g_rec) == ENI_ERR_INVALID, "resume while idle");
    CHECK(eni_recorder_stop(&g_rec) == ENI_OK, "stop while idle");
    CHECK(g_rec.state == ENI_RECORDER_IDLE, "stop while idle changed state");
    CHECK(eni_recorder_push_samples(NULL, s, 2) == ENI_ERR_INVALID, "push NULL rec");
    CHECK(eni_recorder_push_samples(&g_rec, NULL, 2) == ENI_ERR_INVALID, "push NULL samples");
    CHECK(eni_recorder_pause(NULL) == ENI_ERR_INVALID, "pause NULL");
    CHECK(eni_recorder_resume(NULL) == ENI_ERR_INVALID, "resume NULL");
    CHECK(eni_recorder_stop(NULL) == ENI_ERR_INVALID, "stop NULL");
    eni_recorder_destroy(&g_rec);
    PASS();
}

static void test_start_failures_stay_idle(void)
{
    TEST(start_failures_stay_idle);
    eni_data_header_t hdr;
    make_header(&hdr, 1, 4);
    const char *path = temp_path("eni_test_recorder_unsupported.bdf");
    remove(path);

    /* Only EDF output is implemented. */
    CHECK(eni_recorder_init(&g_rec, ENI_FORMAT_BDF, &hdr) == ENI_OK, "init BDF");
    CHECK(eni_recorder_start(&g_rec, path) == ENI_ERR_UNSUPPORTED, "BDF start not unsupported");
    CHECK(g_rec.state == ENI_RECORDER_IDLE, "state changed after unsupported start");
    FILE *fp = fopen(path, "rb");
    if (fp) { fclose(fp); remove(path); }
    CHECK(fp == NULL, "unsupported start created a file");
    eni_recorder_destroy(&g_rec);

    /* A directory that does not exist cannot be opened. */
    CHECK(eni_recorder_init(&g_rec, ENI_FORMAT_EDF, &hdr) == ENI_OK, "init EDF");
    CHECK(eni_recorder_start(&g_rec, temp_path("eni_no_such_dir_7f3a/x.edf")) != ENI_OK,
          "start into missing directory succeeded");
    CHECK(g_rec.state == ENI_RECORDER_IDLE, "state changed after failed open");
    CHECK(g_rec.file_handle == NULL, "file handle kept after failed open");
    eni_recorder_destroy(&g_rec);

    /* A header EDF cannot describe (no channels) is refused at start. */
    make_header(&hdr, 0, 4);
    CHECK(eni_recorder_init(&g_rec, ENI_FORMAT_EDF, &hdr) == ENI_OK, "init 0 channels");
    CHECK(eni_recorder_start(&g_rec, temp_path("eni_test_recorder_0ch.edf")) == ENI_ERR_INVALID,
          "0-channel start not refused");
    CHECK(g_rec.state == ENI_RECORDER_IDLE, "state changed after refused header");
    eni_recorder_destroy(&g_rec);
    PASS();
}

static void test_pause_resume_stop(void)
{
    TEST(pause_resume_stop_transitions);
    eni_data_header_t hdr;
    make_header(&hdr, 1, 2);
    const char *path = temp_path("eni_test_recorder_states.edf");
    const double s[2] = { 10.0, 20.0 };

    CHECK(eni_recorder_init(&g_rec, ENI_FORMAT_EDF, &hdr) == ENI_OK, "init");
    CHECK(eni_recorder_start(&g_rec, path) == ENI_OK, "start");
    CHECK(g_rec.state == ENI_RECORDER_RECORDING, "not recording");
    CHECK(eni_recorder_start(&g_rec, path) == ENI_ERR_RUNTIME, "second start accepted");
    CHECK(eni_recorder_resume(&g_rec) == ENI_ERR_INVALID, "resume while recording");

    CHECK(eni_recorder_pause(&g_rec) == ENI_OK, "pause");
    CHECK(g_rec.state == ENI_RECORDER_PAUSED, "not paused");
    CHECK(eni_recorder_pause(&g_rec) == ENI_ERR_INVALID, "pause while paused");
    CHECK(eni_recorder_push_samples(&g_rec, s, 2) == ENI_ERR_RUNTIME, "push while paused");
    CHECK(eni_recorder_resume(&g_rec) == ENI_OK, "resume");
    CHECK(g_rec.state == ENI_RECORDER_RECORDING, "not recording after resume");
    CHECK(eni_recorder_push_samples(&g_rec, s, 2) == ENI_OK, "push after resume");

    /* Stop from paused also finalizes. */
    CHECK(eni_recorder_pause(&g_rec) == ENI_OK, "pause again");
    CHECK(eni_recorder_stop(&g_rec) == ENI_OK, "stop from paused");
    CHECK(g_rec.state == ENI_RECORDER_STOPPED, "not stopped");
    CHECK(g_rec.file_handle == NULL, "file handle not released");
    CHECK(g_rec.records_written == 1 && g_rec.samples_written == 2,
          "only the samples pushed while recording should be written");
    CHECK(eni_recorder_stop(&g_rec) == ENI_OK, "second stop");
    CHECK(eni_recorder_start(&g_rec, path) == ENI_ERR_RUNTIME, "start after stop accepted");
    CHECK(eni_recorder_push_samples(&g_rec, s, 2) == ENI_ERR_RUNTIME, "push after stop");
    eni_recorder_destroy(&g_rec);
    remove(path);
    PASS();
}

/* Two channels, three samples each: a record is 6 samples, channel-major. */
static void test_edf_round_trip(void)
{
    TEST(edf_round_trip_multi_push);
    eni_data_header_t hdr;
    make_header(&hdr, 2, 3);
    const char *path = temp_path("eni_test_recorder_roundtrip.edf");

    double samples[20];
    for (int i = 0; i < 20; i++) samples[i] = (double)i * 2.5 - 20.0; /* -20 .. 27.5 */

    CHECK(eni_recorder_init(&g_rec, ENI_FORMAT_EDF, &hdr) == ENI_OK, "init");
    CHECK(eni_recorder_start(&g_rec, path) == ENI_OK, "start");
    /* Uneven pushes that straddle record boundaries. */
    CHECK(eni_recorder_push_samples(&g_rec, samples, 4) == ENI_OK, "push 4");
    CHECK(eni_recorder_push_samples(&g_rec, samples + 4, 0) == ENI_OK, "push 0");
    CHECK(eni_recorder_push_samples(&g_rec, samples + 4, 9) == ENI_OK, "push 9");
    CHECK(eni_recorder_push_samples(&g_rec, samples + 13, 7) == ENI_OK, "push 7");
    CHECK(eni_recorder_stop(&g_rec) == ENI_OK, "stop");
    /* 20 samples = 3 whole records (18) + 2 dropped. */
    CHECK(g_rec.records_written == 3, "records_written != 3");
    CHECK(g_rec.samples_written == 18, "samples_written != 18");
    eni_recorder_destroy(&g_rec);

    if (eni_edf_open(&g_edf, path) != ENI_OK) { FAIL("reopen EDF"); remove(path); return; }
    int ok = g_edf.header.num_channels == 2 && g_edf.header.num_records == 3;
    for (int r = 0; ok && r < 3; r++) {
        double back[6];
        if (eni_edf_read_record(&g_edf, r, back, 6) != ENI_OK) { ok = 0; break; }
        for (int i = 0; i < 6; i++)
            if (fabs(back[i] - samples[r * 6 + i]) > 0.01) ok = 0;
    }
    eni_edf_close(&g_edf);
    remove(path);
    if (!ok) { FAIL("EDF content does not match pushed samples in order"); return; }
    PASS();
}

static void test_ring_overflow(void)
{
    TEST(ring_overflow);
    /* A record larger than the ring can never complete, so the flush thread
     * never drains it: the ring fills deterministically. */
    eni_data_header_t hdr;
    make_header(&hdr, 1, ENI_RECORDER_RING_SIZE + 1);
    const char *path = temp_path("eni_test_recorder_overflow.edf");

    static double block[ENI_RECORDER_RING_SIZE];
    for (int i = 0; i < ENI_RECORDER_RING_SIZE; i++) block[i] = 1.0;

    CHECK(eni_recorder_init(&g_rec, ENI_FORMAT_EDF, &hdr) == ENI_OK, "init");
    CHECK(eni_recorder_start(&g_rec, path) == ENI_OK, "start");
    CHECK(eni_recorder_push_samples(&g_rec, block, ENI_RECORDER_RING_SIZE) == ENI_OK,
          "filling the ring exactly should succeed");
    CHECK(eni_recorder_push_samples(&g_rec, block, 1) == ENI_ERR_OVERFLOW,
          "push into a full ring not reported as overflow");
    CHECK(eni_recorder_stop(&g_rec) == ENI_OK, "stop");
    CHECK(g_rec.records_written == 0 && g_rec.samples_written == 0,
          "an incomplete record was written");
    eni_recorder_destroy(&g_rec);
    remove(path);
    PASS();
}

static void test_destroy_while_recording(void)
{
    TEST(destroy_while_recording_finalizes);
    eni_data_header_t hdr;
    make_header(&hdr, 1, 4);
    const char *path = temp_path("eni_test_recorder_destroy.edf");
    const double s[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

    CHECK(eni_recorder_init(&g_rec, ENI_FORMAT_EDF, &hdr) == ENI_OK, "init");
    CHECK(eni_recorder_start(&g_rec, path) == ENI_OK, "start");
    CHECK(eni_recorder_push_samples(&g_rec, s, 8) == ENI_OK, "push");
    eni_recorder_destroy(&g_rec); /* must stop the thread and finalize */

    if (eni_edf_open(&g_edf, path) != ENI_OK) { FAIL("reopen EDF"); remove(path); return; }
    int64_t nrec = g_edf.header.num_records;
    double back[4] = { 0 };
    eni_status_t rc = eni_edf_read_record(&g_edf, 1, back, 4);
    eni_edf_close(&g_edf);
    remove(path);
    if (nrec != 2) { FAIL("destroy did not finalize 2 records"); return; }
    if (rc != ENI_OK || fabs(back[0] - 5.0) > 0.01 || fabs(back[3] - 8.0) > 0.01) {
        FAIL("second record content wrong");
        return;
    }
    PASS();
}

int main(void)
{
    printf("=== ENI Recorder Tests ===\n\n");

    test_init_args();
    test_state_machine_while_idle();
    test_start_failures_stay_idle();
    test_pause_resume_stop();
    test_edf_round_trip();
    test_ring_overflow();
    test_destroy_while_recording();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);

    return tests_failed > 0 ? 1 : 0;
}
