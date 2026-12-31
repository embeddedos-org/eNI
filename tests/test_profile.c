// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the user profile (common/src/profile.c) through eni/profile.h:
 * init, per-channel calibration, session accounting, and save/load round
 * trips, with the error paths for bad arguments and bad files.
 *
 * Files are written to the test's working directory (the build tree under
 * ctest) and removed afterwards.
 *
 * Left out on purpose, because open pull requests change that behaviour:
 *   - a file whose num_channels is negative or above ENI_PROFILE_MAX_CHANNELS
 *     (#186 refuses it),
 *   - strings with quotes, backslashes or control characters (#141 escapes
 *     them),
 *   - gains and offsets that need more than 6 decimals (#622 saves them
 *     with 9 significant digits),
 *   - write errors after a successful open (#654).
 * The round-trip values below are exact in binary and in 6 (gains/offsets)
 * or 2 (impedance) decimals, so they hold before and after #622.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "eni/profile.h"

static int passed = 0;
static int failed = 0;

#define CHECK(cond)                                                  \
    do {                                                             \
        if (!(cond)) {                                               \
            printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failed++;                                                \
            return;                                                  \
        }                                                            \
    } while (0)

#define RUN(fn)                                                      \
    do {                                                             \
        int before = failed;                                         \
        fn();                                                        \
        if (failed == before) {                                      \
            printf("[PASS] %s\n", #fn);                              \
            passed++;                                                \
        }                                                            \
    } while (0)

#define PATH_A "eni_test_profile_a.json"
#define PATH_B "eni_test_profile_b.json"

/* Profiles are ~1 KB each: keep them off the stack anyway. */
static eni_profile_t p, q;

static int write_file(const char *path, const char *text)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return -1;
    size_t n = strlen(text);
    int ok = fwrite(text, 1, n, fp) == n;
    return (fclose(fp) == 0 && ok) ? 0 : -1;
}

/* Reads a whole small file into buf; returns its length or -1. */
static long read_file(const char *path, char *buf, size_t cap)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    size_t n = fread(buf, 1, cap - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    return (long)n;
}

/* ---- init --------------------------------------------------------------- */

static void test_init(void)
{
    CHECK(eni_profile_init(NULL, "u") == ENI_ERR_INVALID);
    CHECK(eni_profile_init(&p, NULL) == ENI_ERR_INVALID);

    memset(&p, 0x5A, sizeof(p));
    CHECK(eni_profile_init(&p, "alice") == ENI_OK);
    CHECK(strcmp(p.user_id, "alice") == 0);
    CHECK(p.valid);
    CHECK(p.confidence_threshold == 0.8f);
    CHECK(p.name[0] == '\0' && p.device_id[0] == '\0' && p.decoder_model[0] == '\0');
    CHECK(p.num_channels == 0);
    CHECK(p.num_classes == 0);
    CHECK(p.total_sessions == 0 && p.total_time_ms == 0);
    CHECK(p.channel_gains[0] == 0.0f && p.channel_offsets[63] == 0.0f &&
          p.impedance_baseline[31] == 0.0f);

    CHECK(eni_profile_init(&p, "") == ENI_OK);
    CHECK(p.user_id[0] == '\0');
    CHECK(p.valid);
}

/* A user id longer than the field is cut to 63 characters, NUL-terminated. */
static void test_init_truncates_user_id(void)
{
    char id[100];
    memset(id, 'x', sizeof(id) - 1);
    id[sizeof(id) - 1] = '\0';
    CHECK(eni_profile_init(&p, id) == ENI_OK);
    CHECK(strlen(p.user_id) == sizeof(p.user_id) - 1);
    CHECK(p.user_id[sizeof(p.user_id) - 1] == '\0');

    memset(id, 'y', 63);
    id[63] = '\0';
    CHECK(eni_profile_init(&p, id) == ENI_OK);
    CHECK(strcmp(p.user_id, id) == 0);
}

/* ---- channel calibration ------------------------------------------------ */

static void test_set_channel_cal(void)
{
    CHECK(eni_profile_set_channel_cal(NULL, 0, 1.0f, 0.0f, 5.0f) == ENI_ERR_INVALID);

    CHECK(eni_profile_init(&p, "u") == ENI_OK);
    CHECK(eni_profile_set_channel_cal(&p, -1, 1.0f, 0.0f, 5.0f) == ENI_ERR_INVALID);
    CHECK(eni_profile_set_channel_cal(&p, ENI_PROFILE_MAX_CHANNELS, 1.0f, 0.0f, 5.0f)
          == ENI_ERR_INVALID);
    CHECK(p.num_channels == 0);

    CHECK(eni_profile_set_channel_cal(&p, 2, 1.5f, -0.25f, 7.5f) == ENI_OK);
    CHECK(p.channel_gains[2] == 1.5f);
    CHECK(p.channel_offsets[2] == -0.25f);
    CHECK(p.impedance_baseline[2] == 7.5f);
    CHECK(p.num_channels == 3);

    /* A lower channel does not shrink the count. */
    CHECK(eni_profile_set_channel_cal(&p, 0, 2.0f, 0.5f, 3.0f) == ENI_OK);
    CHECK(p.num_channels == 3);
    CHECK(p.channel_gains[0] == 2.0f);
    CHECK(p.channel_gains[2] == 1.5f);

    /* Re-setting the last channel keeps the count. */
    CHECK(eni_profile_set_channel_cal(&p, 2, 4.0f, 0.0f, 1.0f) == ENI_OK);
    CHECK(p.num_channels == 3);
    CHECK(p.channel_gains[2] == 4.0f);

    /* The last valid channel. */
    CHECK(eni_profile_set_channel_cal(&p, ENI_PROFILE_MAX_CHANNELS - 1, 1.0f, 0.0f, 2.0f)
          == ENI_OK);
    CHECK(p.num_channels == ENI_PROFILE_MAX_CHANNELS);

    /* An invalid profile is refused and left alone. */
    p.valid = false;
    CHECK(eni_profile_set_channel_cal(&p, 1, 9.0f, 9.0f, 9.0f) == ENI_ERR_INVALID);
    CHECK(p.channel_gains[1] == 0.0f);
}

/* ---- session accounting ------------------------------------------------- */

static void test_update_session(void)
{
    eni_profile_update_session(NULL, 10); /* must not crash */

    CHECK(eni_profile_init(&p, "u") == ENI_OK);
    eni_profile_update_session(&p, 1500);
    eni_profile_update_session(&p, 0);
    eni_profile_update_session(&p, 2500);
    CHECK(p.total_sessions == 3);
    CHECK(p.total_time_ms == 4000);

    /* Durations beyond 32 bits accumulate in 64 bits. */
    eni_profile_update_session(&p, 5000000000ULL);
    CHECK(p.total_time_ms == 5000004000ULL);
    CHECK(p.total_sessions == 4);

    p.valid = false;
    eni_profile_update_session(&p, 100);
    CHECK(p.total_sessions == 4);
    CHECK(p.total_time_ms == 5000004000ULL);
}

/* ---- save --------------------------------------------------------------- */

static void test_save_errors(void)
{
    CHECK(eni_profile_init(&p, "u") == ENI_OK);
    CHECK(eni_profile_save(NULL, PATH_A) == ENI_ERR_INVALID);
    CHECK(eni_profile_save(&p, NULL) == ENI_ERR_INVALID);

    /* A directory that does not exist cannot be opened. */
    CHECK(eni_profile_save(&p, "eni_no_such_dir_7f3a/profile.json") == ENI_ERR_IO);

    /* An invalid profile is not written at all. */
    remove(PATH_A);
    p.valid = false;
    CHECK(eni_profile_save(&p, PATH_A) == ENI_ERR_INVALID);
    FILE *fp = fopen(PATH_A, "rb");
    CHECK(fp == NULL);
}

/* ---- load errors -------------------------------------------------------- */

static void test_load_errors(void)
{
    CHECK(eni_profile_load(NULL, PATH_A) == ENI_ERR_INVALID);
    CHECK(eni_profile_load(&p, NULL) == ENI_ERR_INVALID);

    remove(PATH_A);
    CHECK(eni_profile_load(&p, PATH_A) == ENI_ERR_IO);
    CHECK(eni_profile_load(&p, "eni_no_such_dir_7f3a/profile.json") == ENI_ERR_IO);
}

/* An empty file and a file over 1 MiB are refused before parsing; the
 * profile is left untouched. */
static void test_load_size_limits(void)
{
    CHECK(eni_profile_init(&p, "keep") == ENI_OK);
    CHECK(write_file(PATH_A, "") == 0);
    CHECK(eni_profile_load(&p, PATH_A) == ENI_ERR_IO);
    CHECK(strcmp(p.user_id, "keep") == 0);

    /* 1 MiB + 1 bytes of otherwise valid JSON (padded with spaces). */
    FILE *fp = fopen(PATH_A, "wb");
    CHECK(fp != NULL);
    const long size = 1024L * 1024L + 1L;
    const char *body = "{\"user_id\": \"big\"}";
    long pad = size - (long)strlen(body);
    for (long i = 0; i < pad; i++) fputc(' ', fp);
    fputs(body, fp);
    CHECK(fclose(fp) == 0);
    CHECK(eni_profile_load(&p, PATH_A) == ENI_ERR_IO);
    CHECK(strcmp(p.user_id, "keep") == 0);

    /* Exactly 1 MiB is accepted. */
    fp = fopen(PATH_A, "wb");
    CHECK(fp != NULL);
    for (long i = 0; i < pad - 1; i++) fputc(' ', fp);
    fputs(body, fp);
    CHECK(fclose(fp) == 0);
    CHECK(eni_profile_load(&p, PATH_A) == ENI_OK);
    CHECK(strcmp(p.user_id, "big") == 0);
    remove(PATH_A);
}

/* Malformed JSON is refused and the profile is left untouched. */
static void test_load_malformed(void)
{
    static const char *bad[] = {
        "{",
        "{\"user_id\": }",
        "{\"user_id\": \"x\",}x",
        "not json",
        "[1, 2",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        CHECK(eni_profile_init(&p, "keep") == ENI_OK);
        p.num_channels = 5;
        CHECK(write_file(PATH_A, bad[i]) == 0);
        eni_status_t rc = eni_profile_load(&p, PATH_A);
        if (rc == ENI_OK) printf("  accepted: %s\n", bad[i]);
        CHECK(rc != ENI_OK);
        CHECK(strcmp(p.user_id, "keep") == 0);
        CHECK(p.num_channels == 5);
    }
    remove(PATH_A);
}

/* A file with none of the keys loads as an empty, valid profile with the
 * default confidence threshold, replacing whatever was there. */
static void test_load_defaults(void)
{
    memset(&p, 0x5A, sizeof(p));
    CHECK(write_file(PATH_A, "{}") == 0);
    CHECK(eni_profile_load(&p, PATH_A) == ENI_OK);
    CHECK(p.valid);
    CHECK(p.user_id[0] == '\0' && p.name[0] == '\0');
    CHECK(p.device_id[0] == '\0' && p.decoder_model[0] == '\0');
    CHECK(p.num_channels == 0 && p.num_classes == 0);
    CHECK(p.confidence_threshold == 0.8f);
    CHECK(p.total_sessions == 0 && p.total_time_ms == 0);
    for (int i = 0; i < ENI_PROFILE_MAX_CHANNELS; i++)
        CHECK(p.channel_gains[i] == 0.0f && p.channel_offsets[i] == 0.0f &&
              p.impedance_baseline[i] == 0.0f);
    remove(PATH_A);
}

/* Wrong types are ignored: non-array calibration keys, and non-number
 * entries inside an array (which stay 0). Strings longer than a field are
 * cut to fit. The string entry is 8 characters so that reading its bytes
 * as a number (a missing type check) would give a non-zero value. */
static void test_load_tolerates_odd_content(void)
{
    char json[1024];
    char longname[201];
    memset(longname, 'n', 200);
    longname[200] = '\0';
    snprintf(json, sizeof(json),
             "{\"user_id\": \"bob\", \"name\": \"%s\", \"num_channels\": 3,"
             " \"channel_gains\": [1.5, \"ABCDEFGH\", 2.5],"
             " \"channel_offsets\": 7,"
             " \"impedance_baseline\": [4.25],"
             " \"extra_key\": {\"nested\": [1, 2, 3]}}",
             longname);
    CHECK(write_file(PATH_A, json) == 0);
    CHECK(eni_profile_load(&p, PATH_A) == ENI_OK);
    CHECK(strcmp(p.user_id, "bob") == 0);
    CHECK(strlen(p.name) == sizeof(p.name) - 1);
    CHECK(p.name[0] == 'n' && p.name[sizeof(p.name) - 2] == 'n');
    CHECK(p.num_channels == 3);
    CHECK(p.channel_gains[0] == 1.5f);
    CHECK(p.channel_gains[1] == 0.0f);
    CHECK(p.channel_gains[2] == 2.5f);
    CHECK(p.channel_offsets[0] == 0.0f);
    CHECK(p.impedance_baseline[0] == 4.25f);
    CHECK(p.impedance_baseline[1] == 0.0f);
    remove(PATH_A);
}

/* An array longer than num_channels is still copied (up to the array
 * size); entries past the array are left 0. */
static void test_load_array_longer_than_count(void)
{
    CHECK(write_file(PATH_A,
                     "{\"num_channels\": 1, \"channel_gains\": [1.0, 2.0, 3.0]}") == 0);
    CHECK(eni_profile_load(&p, PATH_A) == ENI_OK);
    CHECK(p.num_channels == 1);
    CHECK(p.channel_gains[0] == 1.0f);
    CHECK(p.channel_gains[1] == 2.0f);
    CHECK(p.channel_gains[2] == 3.0f);
    CHECK(p.channel_gains[3] == 0.0f);
    remove(PATH_A);
}

/* ---- round trips -------------------------------------------------------- */

static void fill_profile(eni_profile_t *pr, int channels)
{
    eni_profile_init(pr, "user-42");
    strcpy(pr->name, "Test Subject");
    strcpy(pr->device_id, "openbci-cyton-8");
    strcpy(pr->decoder_model, "models/mi_4class.bin");
    pr->num_classes = 4;
    pr->confidence_threshold = 0.75f;
    for (int ch = 0; ch < channels; ch++) {
        eni_profile_set_channel_cal(pr, ch,
                                    1.0f + 0.125f * (float)ch,     /* exact */
                                    -2.5f + 0.0625f * (float)ch,   /* exact */
                                    5.25f + 0.5f * (float)ch);     /* exact */
    }
    eni_profile_update_session(pr, 60000);
    eni_profile_update_session(pr, 4294967296ULL); /* 2^32 ms */
}

static void check_same(const eni_profile_t *a, const eni_profile_t *b, int *ok)
{
    *ok = 0;
    if (strcmp(a->user_id, b->user_id) != 0) return;
    if (strcmp(a->name, b->name) != 0) return;
    if (strcmp(a->device_id, b->device_id) != 0) return;
    if (strcmp(a->decoder_model, b->decoder_model) != 0) return;
    if (a->num_channels != b->num_channels) return;
    if (a->num_classes != b->num_classes) return;
    if (a->confidence_threshold != b->confidence_threshold) return;
    if (a->total_sessions != b->total_sessions) return;
    if (a->total_time_ms != b->total_time_ms) return;
    if (a->valid != b->valid) return;
    for (int i = 0; i < ENI_PROFILE_MAX_CHANNELS; i++) {
        if (a->channel_gains[i] != b->channel_gains[i] ||
            a->channel_offsets[i] != b->channel_offsets[i] ||
            a->impedance_baseline[i] != b->impedance_baseline[i]) {
            printf("  channel %d differs: gain %f/%f offset %f/%f imp %f/%f\n", i,
                   (double)a->channel_gains[i], (double)b->channel_gains[i],
                   (double)a->channel_offsets[i], (double)b->channel_offsets[i],
                   (double)a->impedance_baseline[i], (double)b->impedance_baseline[i]);
            return;
        }
    }
    *ok = 1;
}

static void test_round_trip(void)
{
    int ok;
    fill_profile(&p, 8);
    CHECK(eni_profile_save(&p, PATH_A) == ENI_OK);
    memset(&q, 0x5A, sizeof(q));
    CHECK(eni_profile_load(&q, PATH_A) == ENI_OK);
    check_same(&p, &q, &ok);
    CHECK(ok);
    CHECK(q.total_time_ms == 4295027296ULL);
    CHECK(q.total_sessions == 2);
    remove(PATH_A);
}

static void test_round_trip_max_channels(void)
{
    int ok;
    fill_profile(&p, ENI_PROFILE_MAX_CHANNELS);
    CHECK(p.num_channels == ENI_PROFILE_MAX_CHANNELS);
    CHECK(eni_profile_save(&p, PATH_A) == ENI_OK);
    CHECK(eni_profile_load(&q, PATH_A) == ENI_OK);
    check_same(&p, &q, &ok);
    CHECK(ok);
    CHECK(q.channel_gains[63] == 1.0f + 0.125f * 63.0f);
    remove(PATH_A);
}

/* A profile with no channels round-trips with empty arrays. */
static void test_round_trip_no_channels(void)
{
    int ok;
    CHECK(eni_profile_init(&p, "empty") == ENI_OK);
    CHECK(eni_profile_save(&p, PATH_A) == ENI_OK);
    memset(&q, 0x5A, sizeof(q));
    CHECK(eni_profile_load(&q, PATH_A) == ENI_OK);
    check_same(&p, &q, &ok);
    CHECK(ok);
    remove(PATH_A);
}

/* Only the first num_channels entries are saved: calibration beyond the
 * count does not come back. */
static void test_save_writes_num_channels_entries(void)
{
    fill_profile(&p, 4);
    p.channel_gains[5] = 9.0f; /* beyond num_channels */
    CHECK(eni_profile_save(&p, PATH_A) == ENI_OK);
    CHECK(eni_profile_load(&q, PATH_A) == ENI_OK);
    CHECK(q.num_channels == 4);
    CHECK(q.channel_gains[3] == p.channel_gains[3]);
    CHECK(q.channel_gains[4] == 0.0f);
    CHECK(q.channel_gains[5] == 0.0f);
    remove(PATH_A);
}

/* Save -> load -> save gives the same bytes, and the file is the JSON the
 * loader reads (not, say, a binary dump). */
static void test_save_is_stable(void)
{
    static char a[8192], b[8192];
    fill_profile(&p, 6);
    CHECK(eni_profile_save(&p, PATH_A) == ENI_OK);
    CHECK(eni_profile_load(&q, PATH_A) == ENI_OK);
    CHECK(eni_profile_save(&q, PATH_B) == ENI_OK);
    long na = read_file(PATH_A, a, sizeof(a));
    long nb = read_file(PATH_B, b, sizeof(b));
    CHECK(na > 0 && na == nb);
    CHECK(memcmp(a, b, (size_t)na) == 0);
    CHECK(a[0] == '{');
    CHECK(strstr(a, "\"user_id\": \"user-42\"") != NULL);
    CHECK(strstr(a, "\"num_channels\": 6") != NULL);
    remove(PATH_A);
    remove(PATH_B);
}

/* Saving over an existing file replaces it. */
static void test_save_overwrites(void)
{
    fill_profile(&p, 8);
    CHECK(eni_profile_save(&p, PATH_A) == ENI_OK);
    CHECK(eni_profile_init(&p, "second") == ENI_OK);
    CHECK(eni_profile_set_channel_cal(&p, 0, 3.0f, 0.0f, 1.0f) == ENI_OK);
    CHECK(eni_profile_save(&p, PATH_A) == ENI_OK);
    CHECK(eni_profile_load(&q, PATH_A) == ENI_OK);
    CHECK(strcmp(q.user_id, "second") == 0);
    CHECK(q.name[0] == '\0');
    CHECK(q.num_channels == 1);
    CHECK(q.channel_gains[0] == 3.0f);
    CHECK(q.channel_gains[1] == 0.0f);
    remove(PATH_A);
}

int main(void)
{
    printf("=== eNI profile tests ===\n");

    RUN(test_init);
    RUN(test_init_truncates_user_id);
    RUN(test_set_channel_cal);
    RUN(test_update_session);
    RUN(test_save_errors);
    RUN(test_load_errors);
    RUN(test_load_size_limits);
    RUN(test_load_malformed);
    RUN(test_load_defaults);
    RUN(test_load_tolerates_odd_content);
    RUN(test_load_array_longer_than_count);
    RUN(test_round_trip);
    RUN(test_round_trip_max_channels);
    RUN(test_round_trip_no_channels);
    RUN(test_save_writes_num_channels_entries);
    RUN(test_save_is_stable);
    RUN(test_save_overwrites);

    printf("\n=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
