// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for the data player

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "eni/data_format.h"
#include "eni/edf.h"
#include "eni/player.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

#define NUM_RECORDS 3

/* Relative path: ctest runs this in the build tree. */
static const char *k_path = "eni_test_player.edf";

static bool write_test_edf(void)
{
    eni_data_header_t hdr;
    eni_data_header_init(&hdr);
    hdr.num_channels = 1;
    hdr.record_duration = 0.01;
    snprintf(hdr.channels[0].label, ENI_DATA_MAX_LABEL, "Ch0");
    hdr.channels[0].physical_min = -100.0;
    hdr.channels[0].physical_max = 100.0;
    hdr.channels[0].digital_min = -32768;
    hdr.channels[0].digital_max = 32767;
    hdr.channels[0].samples_per_record = 4;
    hdr.channels[0].sample_rate = 400.0;

    eni_edf_file_t edf;
    if (eni_edf_create(&edf, k_path, &hdr) != ENI_OK) return false;
    double samples[4] = {0.0, 1.0, -1.0, 0.5};
    for (int r = 0; r < NUM_RECORDS; r++)
        if (eni_edf_write_record(&edf, samples, 4) != ENI_OK) return false;
    return eni_edf_finalize(&edf) == ENI_OK;
}

static volatile int g_records_seen;

static void count_records(const double *samples, int count, void *user_data)
{
    (void)samples; (void)count; (void)user_data;
    g_records_seen++;
}

/* Wait (up to ~2 s) for the playback thread to deliver every record. */
static void wait_for_records(int want)
{
    for (int i = 0; i < 200 && g_records_seen < want; i++)
        eni_platform_sleep_ms(10);
}

static void test_play_after_pause_before_play(void)
{
    TEST(player_play_after_pause_before_play);
    if (!write_test_edf()) { FAIL("could not write the test EDF"); return; }

    eni_player_t player;
    if (eni_player_open(&player, k_path) != ENI_OK) { FAIL("open failed"); remove(k_path); return; }
    g_records_seen = 0;
    eni_player_set_callback(&player, count_records, NULL);

    /* Pausing a player that is not playing must not stop play() working. */
    eni_player_pause(&player);
    eni_status_t rc = eni_player_play(&player);
    wait_for_records(NUM_RECORDS);

    if (rc != ENI_OK || g_records_seen != NUM_RECORDS) {
        char msg[120];
        snprintf(msg, sizeof(msg), "play() returned %d and delivered %d of %d records",
                 (int)rc, g_records_seen, NUM_RECORDS);
        /* Playback never started: skip stop()/close(). */
        FAIL(msg);
        remove(k_path);
        return;
    }

    eni_player_stop(&player);
    eni_player_close(&player);
    remove(k_path);
    PASS();
}

static void test_play_to_end(void)
{
    TEST(player_play_to_end);
    if (!write_test_edf()) { FAIL("could not write the test EDF"); return; }

    eni_player_t player;
    if (eni_player_open(&player, k_path) != ENI_OK) { FAIL("open failed"); remove(k_path); return; }
    g_records_seen = 0;
    eni_player_set_callback(&player, count_records, NULL);

    eni_status_t rc = eni_player_play(&player);
    wait_for_records(NUM_RECORDS);
    eni_player_stop(&player);
    eni_player_close(&player);
    remove(k_path);

    if (rc != ENI_OK || g_records_seen != NUM_RECORDS) { FAIL("records missing"); return; }
    PASS();
}

/* ---- Record order, seek, loop, pause/resume, speed ------------------- */

#define RAMP_SPR     4
#define MAX_SEEN     256

static const char *k_ramp_path = "eni_test_player_ramp.edf";

/* Record r holds r*10, r*10+1, r*10+2, r*10+3, so the first sample of a
 * delivered record identifies it. */
static bool write_ramp_edf(int num_records, double record_duration)
{
    eni_data_header_t hdr;
    eni_data_header_init(&hdr);
    hdr.num_channels = 1;
    hdr.record_duration = record_duration;
    snprintf(hdr.channels[0].label, ENI_DATA_MAX_LABEL, "Ramp");
    hdr.channels[0].physical_min = -1000.0;
    hdr.channels[0].physical_max = 1000.0;
    hdr.channels[0].digital_min = -32768;
    hdr.channels[0].digital_max = 32767;
    hdr.channels[0].samples_per_record = RAMP_SPR;
    hdr.channels[0].sample_rate = RAMP_SPR / record_duration;

    eni_edf_file_t edf;
    if (eni_edf_create(&edf, k_ramp_path, &hdr) != ENI_OK) return false;
    for (int r = 0; r < num_records; r++) {
        double s[RAMP_SPR];
        for (int k = 0; k < RAMP_SPR; k++) s[k] = r * 10.0 + k;
        if (eni_edf_write_record(&edf, s, RAMP_SPR) != ENI_OK) { eni_edf_close(&edf); return false; }
    }
    return eni_edf_finalize(&edf) == ENI_OK;
}

static volatile int g_seen_count;
static int    g_seen_record[MAX_SEEN];   /* record index from the first sample */
static int    g_seen_samples[MAX_SEEN];  /* count argument */
static bool   g_seen_values_ok;          /* every sample matched its record */
static int    g_user_tag;

static void record_ids(const double *samples, int count, void *user_data)
{
    int n = g_seen_count;
    if (user_data != &g_user_tag) g_seen_values_ok = false;
    if (n >= MAX_SEEN || count < 1) { g_seen_count = n + 1; return; }
    int rec = (int)(samples[0] / 10.0 + 0.5);
    for (int k = 0; k < count; k++) {
        double want = rec * 10.0 + k;
        if (samples[k] < want - 0.1 || samples[k] > want + 0.1) g_seen_values_ok = false;
    }
    g_seen_record[n] = rec;
    g_seen_samples[n] = count;
    g_seen_count = n + 1;
}

static void reset_seen(void)
{
    g_seen_count = 0;
    g_seen_values_ok = true;
    memset(g_seen_record, 0xFF, sizeof(g_seen_record));
    memset(g_seen_samples, 0, sizeof(g_seen_samples));
}

static void wait_for_seen(int want, int timeout_ms)
{
    for (int t = 0; t < timeout_ms && g_seen_count < want; t += 10)
        eni_platform_sleep_ms(10);
}

static eni_player_state_t player_state(eni_player_t *p)
{
    eni_mutex_lock(&p->lock);
    eni_player_state_t s = p->state;
    eni_mutex_unlock(&p->lock);
    return s;
}

static void test_null_and_unsupported(void)
{
    TEST(player_null_and_unsupported);
    eni_player_t player;

    if (eni_player_open(NULL, k_path) != ENI_ERR_INVALID) { FAIL("open(NULL player) accepted"); return; }
    if (eni_player_open(&player, NULL) != ENI_ERR_INVALID) { FAIL("open(NULL path) accepted"); return; }
    if (eni_player_open(&player, "eni_test_player_missing.edf") == ENI_OK) { FAIL("missing file opened"); return; }

    /* A file that is not EDF */
    const char *txt = "eni_test_player_not_edf.txt";
    FILE *fp = fopen(txt, "wb");
    if (!fp) { FAIL("could not write the text fixture"); return; }
    fputs("this is not a recording\n", fp);
    fclose(fp);
    eni_status_t rc = eni_player_open(&player, txt);
    remove(txt);
    if (rc != ENI_ERR_UNSUPPORTED) { FAIL("non-EDF file not reported as unsupported"); return; }

    if (eni_player_set_callback(NULL, record_ids, NULL) != ENI_ERR_INVALID) { FAIL("set_callback(NULL)"); return; }
    if (eni_player_play(NULL) != ENI_ERR_INVALID) { FAIL("play(NULL)"); return; }
    if (eni_player_pause(NULL) != ENI_ERR_INVALID) { FAIL("pause(NULL)"); return; }
    if (eni_player_stop(NULL) != ENI_ERR_INVALID) { FAIL("stop(NULL)"); return; }
    if (eni_player_seek(NULL, 0) != ENI_ERR_INVALID) { FAIL("seek(NULL)"); return; }
    if (eni_player_get_header(NULL) != NULL) { FAIL("get_header(NULL) not NULL"); return; }
    eni_player_set_speed(NULL, 2.0f);
    eni_player_set_loop(NULL, true);
    eni_player_close(NULL);
    PASS();
}

/* Header, speed and loop setters, seek bounds: no playback thread involved. */
static void test_header_setters_and_seek(void)
{
    TEST(player_header_setters_and_seek);
    if (!write_ramp_edf(5, 0.01)) { FAIL("could not write the test EDF"); return; }
    eni_player_t player;
    if (eni_player_open(&player, k_ramp_path) != ENI_OK) { FAIL("open failed"); remove(k_ramp_path); return; }

    const char *err = NULL;
    const eni_data_header_t *h = eni_player_get_header(&player);
    if (!h || h->num_records != 5 || h->num_channels != 1 ||
        h->channels[0].samples_per_record != RAMP_SPR || strcmp(h->channels[0].label, "Ramp") != 0)
        err = "header does not match the file";
    else if (player.state != ENI_PLAYER_IDLE || player.speed != 1.0f || player.loop || player.current_record != 0)
        err = "open did not start IDLE at record 0, speed 1, no loop";

    if (!err) {
        eni_player_set_speed(&player, 0.0f);
        eni_player_set_speed(&player, -2.0f);
        if (player.speed != 1.0f) err = "non-positive speed accepted";
        eni_player_set_speed(&player, 4.0f);
        if (!err && player.speed != 4.0f) err = "speed 4 not set";
        eni_player_set_loop(&player, true);
        if (!err && !player.loop) err = "loop not set";
        eni_player_set_loop(&player, false);
        if (!err && player.loop) err = "loop not cleared";
    }
    if (!err) {
        if (eni_player_seek(&player, 4) != ENI_OK || player.current_record != 4) err = "seek to last record failed";
        else if (eni_player_seek(&player, 5) != ENI_OK || player.current_record != 4) err = "seek past the end moved";
        else if (eni_player_seek(&player, -1) != ENI_OK || player.current_record != 4) err = "seek to -1 moved";
        else if (eni_player_seek(&player, 0) != ENI_OK || player.current_record != 0) err = "seek to 0 failed";
    }
    if (!err) {
        /* Pausing an idle player leaves it idle */
        eni_player_pause(&player);
        if (player.state != ENI_PLAYER_IDLE) err = "pause changed an idle player's state";
    }

    eni_player_close(&player);
    remove(k_ramp_path);
    if (err) { FAIL(err); return; }
    PASS();
}

/* Every record is delivered once, in order, with its samples, count and
 * user data; a seek before play starts from that record. */
static void test_records_in_order_and_seek(void)
{
    TEST(player_records_in_order_and_seek);
    if (!write_ramp_edf(6, 0.01)) { FAIL("could not write the test EDF"); return; }
    eni_player_t player;
    char msg[128] = "";

    if (eni_player_open(&player, k_ramp_path) != ENI_OK) { FAIL("open failed"); remove(k_ramp_path); return; }
    reset_seen();
    eni_player_set_callback(&player, record_ids, &g_user_tag);
    if (eni_player_play(&player) != ENI_OK) { FAIL("play failed"); eni_player_close(&player); remove(k_ramp_path); return; }
    wait_for_seen(6, 3000);
    eni_platform_sleep_ms(50);  /* nothing more may arrive */
    eni_player_stop(&player);
    if (g_seen_count != 6) snprintf(msg, sizeof(msg), "delivered %d records, want 6", g_seen_count);
    for (int i = 0; !msg[0] && i < 6; i++)
        if (g_seen_record[i] != i || g_seen_samples[i] != RAMP_SPR)
            snprintf(msg, sizeof(msg), "delivery %d was record %d with %d samples", i, g_seen_record[i], g_seen_samples[i]);
    if (!msg[0] && !g_seen_values_ok) snprintf(msg, sizeof(msg), "sample values or user data wrong");
    if (!msg[0] && player.state != ENI_PLAYER_STOPPED) snprintf(msg, sizeof(msg), "state not STOPPED after stop");
    eni_player_close(&player);

    if (!msg[0]) {
        if (eni_player_open(&player, k_ramp_path) != ENI_OK) { FAIL("re-open failed"); remove(k_ramp_path); return; }
        reset_seen();
        eni_player_set_callback(&player, record_ids, &g_user_tag);
        eni_player_seek(&player, 4);
        if (eni_player_play(&player) != ENI_OK) { FAIL("play failed"); eni_player_close(&player); remove(k_ramp_path); return; }
        wait_for_seen(2, 3000);
        eni_platform_sleep_ms(50);
        eni_player_stop(&player);
        if (g_seen_count != 2 || g_seen_record[0] != 4 || g_seen_record[1] != 5)
            snprintf(msg, sizeof(msg), "after seek(4): %d records, first %d, second %d (want 2: 4, 5)",
                     g_seen_count, g_seen_record[0], g_seen_record[1]);
        eni_player_close(&player);
    }
    remove(k_ramp_path);
    if (msg[0]) { FAIL(msg); return; }
    PASS();
}

/* With loop on, playback wraps from the last record to record 0. */
static void test_loop_wraps(void)
{
    TEST(player_loop_wraps);
    if (!write_ramp_edf(3, 0.01)) { FAIL("could not write the test EDF"); return; }
    eni_player_t player;
    if (eni_player_open(&player, k_ramp_path) != ENI_OK) { FAIL("open failed"); remove(k_ramp_path); return; }
    reset_seen();
    eni_player_set_callback(&player, record_ids, &g_user_tag);
    eni_player_set_loop(&player, true);
    if (eni_player_play(&player) != ENI_OK) { FAIL("play failed"); eni_player_close(&player); remove(k_ramp_path); return; }
    wait_for_seen(8, 5000);
    eni_player_stop(&player);
    eni_player_close(&player);
    remove(k_ramp_path);

    if (g_seen_count < 8) { FAIL("loop stopped before wrapping twice"); return; }
    for (int i = 0; i < 8; i++) {
        if (g_seen_record[i] != i % 3) {
            char msg[96];
            snprintf(msg, sizeof(msg), "delivery %d was record %d, want %d", i, g_seen_record[i], i % 3);
            FAIL(msg);
            return;
        }
    }
    PASS();
}

/* Pause holds delivery; play resumes from the next record without
 * restarting or skipping. */
static void test_pause_and_resume(void)
{
    TEST(player_pause_and_resume);
    enum { N = 40 };
    if (!write_ramp_edf(N, 0.01)) { FAIL("could not write the test EDF"); return; }
    eni_player_t player;
    char msg[128] = "";
    if (eni_player_open(&player, k_ramp_path) != ENI_OK) { FAIL("open failed"); remove(k_ramp_path); return; }
    reset_seen();
    eni_player_set_callback(&player, record_ids, &g_user_tag);
    if (eni_player_play(&player) != ENI_OK) { FAIL("play failed"); eni_player_close(&player); remove(k_ramp_path); return; }

    wait_for_seen(3, 3000);
    eni_player_pause(&player);
    eni_platform_sleep_ms(100);          /* let an in-flight record land */
    int held = g_seen_count;
    eni_player_state_t paused_state = player_state(&player);
    eni_platform_sleep_ms(200);
    int still = g_seen_count;

    if (paused_state != ENI_PLAYER_PAUSED) snprintf(msg, sizeof(msg), "state %d after pause, want PAUSED", (int)paused_state);
    else if (held >= N) snprintf(msg, sizeof(msg), "playback finished before pause took effect");
    else if (still != held) snprintf(msg, sizeof(msg), "%d records delivered while paused", still - held);

    /* Resume (even if the checks above failed, so the thread can finish) */
    eni_status_t rc = eni_player_play(&player);
    if (!msg[0] && rc != ENI_OK) snprintf(msg, sizeof(msg), "play() to resume returned %d", (int)rc);
    if (!msg[0] && held < N && player_state(&player) != ENI_PLAYER_PLAYING)
        snprintf(msg, sizeof(msg), "state not PLAYING after resume");
    wait_for_seen(N, 5000);
    eni_platform_sleep_ms(50);
    eni_player_stop(&player);
    eni_player_close(&player);
    remove(k_ramp_path);

    if (!msg[0] && g_seen_count != N) snprintf(msg, sizeof(msg), "delivered %d records in total, want %d", g_seen_count, N);
    for (int i = 0; !msg[0] && i < N; i++)
        if (g_seen_record[i] != i) snprintf(msg, sizeof(msg), "delivery %d was record %d", i, g_seen_record[i]);
    if (msg[0]) { FAIL(msg); return; }
    PASS();
}

/* Speed scales the delay between records: at 0.01x a 10 ms record takes
 * 1 s, so only the first record arrives in the first few hundred ms. */
static void test_speed_slows_playback(void)
{
    TEST(player_speed_slows_playback);
    if (!write_ramp_edf(3, 0.01)) { FAIL("could not write the test EDF"); return; }
    eni_player_t player;
    if (eni_player_open(&player, k_ramp_path) != ENI_OK) { FAIL("open failed"); remove(k_ramp_path); return; }
    reset_seen();
    eni_player_set_callback(&player, record_ids, &g_user_tag);
    eni_player_set_speed(&player, 0.01f);
    if (eni_player_play(&player) != ENI_OK) { FAIL("play failed"); eni_player_close(&player); remove(k_ramp_path); return; }
    wait_for_seen(1, 3000);
    eni_platform_sleep_ms(200);
    int seen = g_seen_count;
    eni_player_stop(&player);   /* returns once the 1 s delay ends */
    eni_player_close(&player);
    remove(k_ramp_path);

    if (seen != 1) {
        char msg[96];
        snprintf(msg, sizeof(msg), "%d records within ~200 ms at 0.01x, want 1", seen);
        FAIL(msg);
        return;
    }
    PASS();
}

int main(void)
{
    printf("=== Player Tests ===\n");
    test_play_to_end();
    test_play_after_pause_before_play();
    test_null_and_unsupported();
    test_header_setters_and_seek();
    test_records_in_order_and_seek();
    test_loop_wraps();
    test_pause_and_resume();
    test_speed_slows_playback();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
