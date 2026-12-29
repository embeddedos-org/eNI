// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for the EDF+ reader/writer (common/src/edf.c): sample conversion,
// multi-channel multi-record round trip, header fields, argument checks
// and error paths, partial reads, in-memory annotations and annotation
// parsing across records.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "eni/edf.h"

#ifdef _WIN32
#include <process.h>
#define test_pid() _getpid()
#else
#include <unistd.h>
#define test_pid() getpid()
#endif

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* Scratch file in the system temp directory (TMPDIR, TEMP or TMP, else the
 * working directory), with the process id so parallel runs do not collide. */
static const char *tmp_path(char *buf, size_t cap, const char *name)
{
    const char *dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = getenv("TEMP");
    if (!dir || !*dir) dir = getenv("TMP");
    if (!dir || !*dir) dir = ".";
    snprintf(buf, cap, "%s/eni_test_edf_%d_%s", dir, (int)test_pid(), name);
    return buf;
}

/* eni_edf_file_t is ~324 KB: keep it off the stack (see edf.h). */
static eni_edf_file_t g_w, g_r;

static int approx(double a, double b, double tol) { return fabs(a - b) <= tol; }

/* Two signals with different rates and a full set of header text fields.
 * Physical ranges are chosen so every number fits its 8-character field. */
static void two_channel_header(eni_data_header_t *hdr)
{
    eni_data_header_init(hdr);
    snprintf(hdr->patient, sizeof(hdr->patient), "X F 01-JAN-1990 Subject");
    snprintf(hdr->recording, sizeof(hdr->recording), "Startdate 02-FEB-2026 lab");
    snprintf(hdr->start_date, sizeof(hdr->start_date), "02.02.26");
    snprintf(hdr->start_time, sizeof(hdr->start_time), "10.20.30");
    hdr->num_channels = 2;
    hdr->record_duration = 0.5;

    snprintf(hdr->channels[0].label, ENI_DATA_MAX_LABEL, "EEG Fz");
    snprintf(hdr->channels[0].transducer, sizeof(hdr->channels[0].transducer), "AgCl electrode");
    snprintf(hdr->channels[0].physical_dim, sizeof(hdr->channels[0].physical_dim), "uV");
    hdr->channels[0].physical_min = -3200.0;
    hdr->channels[0].physical_max = 3200.0;
    hdr->channels[0].digital_min = -32768;
    hdr->channels[0].digital_max = 32767;
    hdr->channels[0].samples_per_record = 4;

    snprintf(hdr->channels[1].label, ENI_DATA_MAX_LABEL, "Temp");
    snprintf(hdr->channels[1].physical_dim, sizeof(hdr->channels[1].physical_dim), "degC");
    hdr->channels[1].physical_min = 20.0;
    hdr->channels[1].physical_max = 45.0;
    hdr->channels[1].digital_min = -2048;
    hdr->channels[1].digital_max = 2047;
    hdr->channels[1].samples_per_record = 2;
}

/* Record r: EEG r*100 + {0, 10, -10, 25}, Temp 30 + r, 36.5 */
static void record_values(int r, double out[6])
{
    out[0] = r * 100.0;
    out[1] = r * 100.0 + 10.0;
    out[2] = r * 100.0 - 10.0;
    out[3] = r * 100.0 + 25.0;
    out[4] = 30.0 + r;
    out[5] = 36.5;
}

static int write_two_channel_file(const char *path, int records)
{
    eni_data_header_t hdr;
    two_channel_header(&hdr);
    if (eni_edf_create(&g_w, path, &hdr) != ENI_OK) return 0;
    for (int r = 0; r < records; r++) {
        double s[6];
        record_values(r, s);
        if (eni_edf_write_record(&g_w, s, 6) != ENI_OK) { eni_edf_close(&g_w); return 0; }
    }
    return eni_edf_finalize(&g_w) == ENI_OK;
}

/* Overwrite an ASCII header field in place. */
static int patch_field(const char *path, long offset, const char *text, int len)
{
    char field[16];
    memset(field, ' ', sizeof(field));
    memcpy(field, text, strlen(text));
    FILE *fp = fopen(path, "r+b");
    if (!fp) return 0;
    int ok = fseek(fp, offset, SEEK_SET) == 0 && fwrite(field, 1, (size_t)len, fp) == (size_t)len;
    fclose(fp);
    return ok;
}

/* ---- conversion -------------------------------------------------------- */

static void test_conversion(void)
{
    TEST(edf_conversion);
    eni_channel_info_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.physical_min = -100.0;
    ch.physical_max = 100.0;
    ch.digital_min = -1000;
    ch.digital_max = 1000;

    /* Endpoints map to endpoints, midpoint to midpoint, linear in between */
    if (eni_edf_digital_to_physical(&ch, -1000) != -100.0 ||
        eni_edf_digital_to_physical(&ch, 1000) != 100.0 ||
        eni_edf_digital_to_physical(&ch, 0) != 0.0 ||
        !approx(eni_edf_digital_to_physical(&ch, 250), 25.0, 1e-9)) { FAIL("digital_to_physical not linear over the range"); return; }
    if (eni_edf_physical_to_digital(&ch, -100.0) != -1000 ||
        eni_edf_physical_to_digital(&ch, 100.0) != 1000 ||
        eni_edf_physical_to_digital(&ch, 25.0) != 250) { FAIL("physical_to_digital not linear over the range"); return; }
    /* Rounds to nearest: 0.1 units per step, 0.26 -> 2.6 -> 3, -0.26 -> -3 */
    if (eni_edf_physical_to_digital(&ch, 0.26) != 3 ||
        eni_edf_physical_to_digital(&ch, -0.26) != -3) { FAIL("physical_to_digital does not round to nearest"); return; }

    /* An offset range: physical 20..45 over digital -2048..2047 */
    eni_channel_info_t t;
    memset(&t, 0, sizeof(t));
    t.physical_min = 20.0; t.physical_max = 45.0;
    t.digital_min = -2048; t.digital_max = 2047;
    if (eni_edf_physical_to_digital(&t, 20.0) != -2048 || eni_edf_physical_to_digital(&t, 45.0) != 2047) {
        FAIL("offset range endpoints wrong"); return;
    }

    /* Full 16-bit range: values far outside saturate at the int16 limits */
    eni_channel_info_t w;
    memset(&w, 0, sizeof(w));
    w.physical_min = -1.0; w.physical_max = 1.0;
    w.digital_min = -32768; w.digital_max = 32767;
    if (eni_edf_physical_to_digital(&w, 1e9) != 32767 ||
        eni_edf_physical_to_digital(&w, -1e9) != -32768) { FAIL("int16 saturation wrong"); return; }

    if (eni_edf_digital_to_physical(NULL, 5) != 0.0 || eni_edf_physical_to_digital(NULL, 5.0) != 0) {
        FAIL("NULL channel not handled"); return;
    }
    PASS();
}

/* ---- round trip --------------------------------------------------------- */

static void test_roundtrip_two_channels_three_records(void)
{
    TEST(edf_roundtrip_two_channels_three_records);
    char path[512];
    tmp_path(path, sizeof(path), "roundtrip.edf");
    if (!write_two_channel_file(path, 3)) { FAIL("could not write the file"); remove(path); return; }
    if (eni_edf_open(&g_r, path) != ENI_OK) { FAIL("open failed"); remove(path); return; }

    const eni_data_header_t *h = &g_r.header;
    const char *err = NULL;
    if (h->format != ENI_FORMAT_EDF || h->num_records != 3 || h->num_channels != 2 ||
        h->record_duration != 0.5)
        err = "format, record count, channel count or duration wrong";
    else if (strcmp(h->patient, "X F 01-JAN-1990 Subject") != 0 ||
             strcmp(h->recording, "Startdate 02-FEB-2026 lab") != 0 ||
             strcmp(h->start_date, "02.02.26") != 0 || strcmp(h->start_time, "10.20.30") != 0)
        err = "patient, recording, date or time wrong";
    else if (strcmp(h->channels[0].label, "EEG Fz") != 0 || strcmp(h->channels[1].label, "Temp") != 0 ||
             strcmp(h->channels[0].transducer, "AgCl electrode") != 0 ||
             strcmp(h->channels[0].physical_dim, "uV") != 0 || strcmp(h->channels[1].physical_dim, "degC") != 0)
        err = "label, transducer or physical dimension wrong";
    else if (h->channels[0].physical_min != -3200.0 || h->channels[0].physical_max != 3200.0 ||
             h->channels[1].physical_min != 20.0 || h->channels[1].physical_max != 45.0 ||
             h->channels[0].digital_min != -32768 || h->channels[0].digital_max != 32767 ||
             h->channels[1].digital_min != -2048 || h->channels[1].digital_max != 2047)
        err = "physical or digital range wrong";
    else if (h->channels[0].samples_per_record != 4 || h->channels[1].samples_per_record != 2 ||
             h->channels[0].sample_rate != 8.0 || h->channels[1].sample_rate != 4.0)
        err = "samples per record or derived sample rate wrong";
    else if (g_r.data_offset != 256 + 2 * 256 || g_r.record_size != 12 || g_r.record_samples != 6)
        err = "data offset, record size or record samples wrong";

    /* Records in any order, each with its own values (within one step) */
    static const int order[3] = { 2, 0, 1 };
    for (int i = 0; !err && i < 3; i++) {
        int r = order[i];
        double got[6], want[6];
        record_values(r, want);
        if (eni_edf_read_record(&g_r, r, got, 6) != ENI_OK) { err = "read_record failed"; break; }
        for (int k = 0; k < 6; k++) {
            double step = k < 4 ? 6400.0 / 65535.0 : 25.0 / 4095.0;
            if (!approx(got[k], want[k], step)) {
                static char msg[128];
                snprintf(msg, sizeof(msg), "record %d sample %d: %f, want %f", r, k, got[k], want[k]);
                err = msg;
                break;
            }
        }
    }
    eni_edf_close(&g_r);
    if (g_r.fp != NULL && !err) err = "close left the handle set";
    eni_edf_close(&g_r);  /* second close is a no-op */
    eni_edf_close(NULL);
    remove(path);
    if (err) { FAIL(err); return; }
    PASS();
}

/* Empty date/time and a non-positive record duration get the writer's
 * defaults rather than an empty or zero field. */
static void test_create_defaults(void)
{
    TEST(edf_create_defaults);
    char path[512];
    tmp_path(path, sizeof(path), "defaults.edf");
    eni_data_header_t hdr;
    two_channel_header(&hdr);
    hdr.start_date[0] = '\0';
    hdr.start_time[0] = '\0';
    hdr.record_duration = 0.0;
    if (eni_edf_create(&g_w, path, &hdr) != ENI_OK) { FAIL("create failed"); return; }
    double s[6];
    record_values(0, s);
    if (eni_edf_write_record(&g_w, s, 6) != ENI_OK || eni_edf_finalize(&g_w) != ENI_OK) {
        FAIL("write failed"); remove(path); return;
    }
    if (eni_edf_open(&g_r, path) != ENI_OK) { FAIL("open failed"); remove(path); return; }
    const char *err = NULL;
    if (strcmp(g_r.header.start_date, "01.01.26") != 0 || strcmp(g_r.header.start_time, "00.00.00") != 0)
        err = "default start date/time not written";
    else if (g_r.header.record_duration != 1.0 || g_r.header.channels[0].sample_rate != 4.0)
        err = "zero record duration not written as 1 s";
    eni_edf_close(&g_r);
    remove(path);
    if (err) { FAIL(err); return; }
    PASS();
}

/* ---- argument and state checks ------------------------------------------ */

static void test_create_and_write_errors(void)
{
    TEST(edf_create_and_write_errors);
    char path[512], bad[600];
    tmp_path(path, sizeof(path), "errors.edf");
    snprintf(bad, sizeof(bad), "%s.missing_dir/x.edf", path);
    eni_data_header_t hdr;
    two_channel_header(&hdr);
    double s[7] = {0};

    if (eni_edf_create(NULL, path, &hdr) != ENI_ERR_INVALID ||
        eni_edf_create(&g_w, NULL, &hdr) != ENI_ERR_INVALID ||
        eni_edf_create(&g_w, path, NULL) != ENI_ERR_INVALID) { FAIL("NULL argument accepted by create"); return; }
    hdr.num_channels = 0;
    if (eni_edf_create(&g_w, path, &hdr) != ENI_ERR_INVALID) { FAIL("0 channels accepted"); return; }
    hdr.num_channels = ENI_DATA_MAX_CHANNELS + 1;
    if (eni_edf_create(&g_w, path, &hdr) != ENI_ERR_INVALID) { FAIL("too many channels accepted"); return; }
    hdr.num_channels = 2;
    if (eni_edf_create(&g_w, bad, &hdr) != ENI_ERR_IO) { FAIL("unwritable path not ENI_ERR_IO"); return; }

    if (eni_edf_create(&g_w, path, &hdr) != ENI_OK) { FAIL("create failed"); return; }
    const char *err = NULL;
    if (eni_edf_write_record(NULL, s, 6) != ENI_ERR_INVALID ||
        eni_edf_write_record(&g_w, NULL, 6) != ENI_ERR_INVALID)
        err = "NULL argument accepted by write_record";
    else if (eni_edf_write_record(&g_w, s, 5) != ENI_ERR_INVALID ||
             eni_edf_write_record(&g_w, s, 7) != ENI_ERR_INVALID)
        err = "wrong sample count accepted";
    else if (g_w.header.num_records != 0)
        err = "refused write counted as a record";
    else if (eni_edf_read_record(&g_w, 0, s, 6) != ENI_ERR_INVALID)
        err = "read_record accepted on a file being written";
    else if (eni_edf_write_record(&g_w, s, 6) != ENI_OK)
        err = "valid write refused";
    else if (eni_edf_finalize(&g_w) != ENI_OK)
        err = "finalize failed";
    else if (eni_edf_finalize(&g_w) != ENI_ERR_INVALID)
        err = "second finalize accepted";
    else if (eni_edf_write_record(&g_w, s, 6) != ENI_ERR_INVALID)
        err = "write after finalize accepted";
    else if (eni_edf_finalize(NULL) != ENI_ERR_INVALID)
        err = "finalize(NULL) accepted";
    if (err) { FAIL(err); remove(path); return; }

    /* A file opened for reading cannot be written or finalized */
    if (eni_edf_open(&g_r, path) != ENI_OK) { FAIL("open failed"); remove(path); return; }
    if (eni_edf_write_record(&g_r, s, 6) != ENI_ERR_INVALID) err = "write_record accepted on a reader";
    else if (eni_edf_finalize(&g_r) != ENI_ERR_INVALID) err = "finalize accepted on a reader";
    else if (g_r.header.num_records != 1) err = "reader record count changed";
    eni_edf_close(&g_r);
    remove(path);
    if (err) { FAIL(err); return; }
    PASS();
}

static void test_open_and_read_errors(void)
{
    TEST(edf_open_and_read_errors);
    char path[512], missing[512];
    tmp_path(path, sizeof(path), "readerr.edf");
    tmp_path(missing, sizeof(missing), "does_not_exist.edf");
    double s[8];

    if (eni_edf_open(NULL, path) != ENI_ERR_INVALID || eni_edf_open(&g_r, NULL) != ENI_ERR_INVALID) {
        FAIL("NULL argument accepted by open"); return;
    }
    if (eni_edf_open(&g_r, missing) != ENI_ERR_IO) { FAIL("missing file not ENI_ERR_IO"); return; }
    if (!write_two_channel_file(path, 2)) { FAIL("could not write the file"); remove(path); return; }
    if (eni_edf_open(&g_r, path) != ENI_OK) { FAIL("open failed"); remove(path); return; }

    const char *err = NULL;
    if (eni_edf_read_record(NULL, 0, s, 6) != ENI_ERR_INVALID ||
        eni_edf_read_record(&g_r, 0, NULL, 6) != ENI_ERR_INVALID)
        err = "NULL argument accepted by read_record";
    else if (eni_edf_read_record(&g_r, -1, s, 6) != ENI_ERR_INVALID ||
             eni_edf_read_record(&g_r, 2, s, 6) != ENI_ERR_INVALID)
        err = "record index outside 0..num_records-1 accepted";
    else if (eni_edf_read_record(&g_r, 1, s, 6) != ENI_OK)
        err = "last record refused";
    eni_edf_close(&g_r);
    if (!err && eni_edf_read_record(&g_r, 0, s, 6) != ENI_ERR_INVALID)
        err = "read_record accepted after close";
    if (err) { FAIL(err); remove(path); return; }

    /* The header claims more records than the file holds: reading one of the
     * missing records is an I/O error, not stale data. Field at offset 236. */
    if (!patch_field(path, 236, "5", 8)) { FAIL("could not patch the record count"); remove(path); return; }
    if (eni_edf_open(&g_r, path) != ENI_OK) { FAIL("open of patched file failed"); remove(path); return; }
    if (g_r.header.num_records != 5) err = "patched record count not read";
    else if (eni_edf_read_record(&g_r, 1, s, 6) != ENI_OK) err = "existing record unreadable";
    else if (eni_edf_read_record(&g_r, 3, s, 6) != ENI_ERR_IO) err = "record past the end of the data not ENI_ERR_IO";
    eni_edf_close(&g_r);
    if (err) { FAIL(err); remove(path); return; }

    /* A signal count of 0 or above the maximum is a configuration error.
     * Field at offset 252 (4 bytes). */
    char too_many[8];
    snprintf(too_many, sizeof(too_many), "%d", ENI_DATA_MAX_CHANNELS + 1);
    if (!patch_field(path, 252, "0", 4) || eni_edf_open(&g_r, path) != ENI_ERR_CONFIG)
        err = "0 signals not ENI_ERR_CONFIG";
    else if (!patch_field(path, 252, too_many, 4) || eni_edf_open(&g_r, path) != ENI_ERR_CONFIG)
        err = "too many signals not ENI_ERR_CONFIG";
    remove(path);
    if (err) { FAIL(err); return; }
    PASS();
}

/* max_samples smaller than a record: only that many are converted, in
 * channel order, and nothing past them is written. */
static void test_partial_read(void)
{
    TEST(edf_partial_read);
    char path[512];
    tmp_path(path, sizeof(path), "partial.edf");
    if (!write_two_channel_file(path, 2)) { FAIL("could not write the file"); remove(path); return; }
    if (eni_edf_open(&g_r, path) != ENI_OK) { FAIL("open failed"); remove(path); return; }

    double got[6] = { -7, -7, -7, -7, -7, -7 };
    double want[6];
    record_values(1, want);
    eni_status_t rc = eni_edf_read_record(&g_r, 1, got, 5);
    eni_status_t rc0 = eni_edf_read_record(&g_r, 0, got + 5, 0);
    eni_edf_close(&g_r);
    remove(path);

    if (rc != ENI_OK || rc0 != ENI_OK) { FAIL("partial read refused"); return; }
    for (int k = 0; k < 5; k++)
        if (!approx(got[k], want[k], 0.1)) { FAIL("partial read returned wrong values"); return; }
    if (got[5] != -7) { FAIL("partial read wrote past max_samples"); return; }
    PASS();
}

/* ---- annotations ---------------------------------------------------------- */

static void test_write_annotation_in_memory(void)
{
    TEST(edf_write_annotation_in_memory);
    char path[512];
    tmp_path(path, sizeof(path), "annot_mem.edf");
    eni_data_header_t hdr;
    two_channel_header(&hdr);
    if (eni_edf_create(&g_w, path, &hdr) != ENI_OK) { FAIL("create failed"); return; }

    char long_text[400];
    memset(long_text, 'a', sizeof(long_text) - 1);
    long_text[sizeof(long_text) - 1] = '\0';

    const char *err = NULL;
    if (eni_edf_write_annotation(&g_w, 1.25, 0.5, "Stim") != ENI_OK ||
        eni_edf_write_annotation(&g_w, 2.0, 0.0, long_text) != ENI_OK ||
        eni_edf_write_annotation(&g_w, 3.0, 0.0, NULL) != ENI_OK)
        err = "write_annotation refused";
    else if (g_w.annotation_count != 3 || g_w.annotations[0].onset != 1.25 ||
             g_w.annotations[0].duration != 0.5 || strcmp(g_w.annotations[0].text, "Stim") != 0)
        err = "annotation not stored";
    else if (strlen(g_w.annotations[1].text) != sizeof(g_w.annotations[1].text) - 1)
        err = "long text not truncated to the buffer";
    else if (g_w.annotations[2].text[0] != '\0')
        err = "NULL text not stored as empty";
    if (!err) {
        while (g_w.annotation_count < ENI_EDF_MAX_ANNOTATIONS)
            if (eni_edf_write_annotation(&g_w, 0.0, 0.0, "x") != ENI_OK) { err = "write below capacity refused"; break; }
    }
    if (!err && eni_edf_write_annotation(&g_w, 0.0, 0.0, "x") != ENI_ERR_OVERFLOW)
        err = "write past ENI_EDF_MAX_ANNOTATIONS not ENI_ERR_OVERFLOW";
    if (!err && g_w.annotation_count != ENI_EDF_MAX_ANNOTATIONS)
        err = "count exceeded capacity";
    eni_edf_close(&g_w);
    remove(path);
    if (err) { FAIL(err); return; }
    PASS();
}

/* Annotations in several records, on a signal that is not the first, with
 * negative and fractional onsets. */
static void test_read_annotations_across_records(void)
{
    TEST(edf_read_annotations_across_records);
    char path[512];
    tmp_path(path, sizeof(path), "annot_multi.edf");

    eni_data_header_t hdr;
    eni_data_header_init(&hdr);
    hdr.num_channels = 2;
    hdr.record_duration = 1.0;
    for (int i = 0; i < 2; i++) {
        hdr.channels[i].physical_min = -3200.0;
        hdr.channels[i].physical_max = 3200.0;
        hdr.channels[i].digital_min = -32768;
        hdr.channels[i].digital_max = 32767;
    }
    snprintf(hdr.channels[0].label, ENI_DATA_MAX_LABEL, "EEG Cz");
    hdr.channels[0].samples_per_record = 3;
    snprintf(hdr.channels[1].label, ENI_DATA_MAX_LABEL, "EDF Annotations");
    hdr.channels[1].samples_per_record = 16;  /* 32 bytes of TALs */

    if (eni_edf_create(&g_w, path, &hdr) != ENI_OK) { FAIL("create failed"); return; }
    int64_t data_offset = g_w.data_offset;
    int record_size = g_w.record_size;
    double zeros[19] = {0};
    for (int r = 0; r < 3; r++)
        if (eni_edf_write_record(&g_w, zeros, 19) != ENI_OK) { FAIL("write failed"); eni_edf_close(&g_w); remove(path); return; }
    if (eni_edf_finalize(&g_w) != ENI_OK) { FAIL("finalize failed"); remove(path); return; }

    static const char rec0[] = "+0\x14\x14\0" "-0.5\x14" "Pre\x14\0";
    /* Fills the 32-byte signal exactly, so reading it from the wrong offset
     * (not skipping the EEG signal's 6 bytes) cuts the text short. */
    static const char rec2[] = "+2\x14\x14\0" "+2.25\x15" "1.5\x14" "Task 0123456789\x14\0";
    struct { int rec; const char *tal; size_t len; } put[2] = {
        { 0, rec0, sizeof(rec0) - 1 }, { 2, rec2, sizeof(rec2) - 1 },
    };
    FILE *fp = fopen(path, "r+b");
    if (!fp) { FAIL("could not reopen the file"); remove(path); return; }
    for (int i = 0; i < 2; i++) {
        char annot[32] = {0};
        memcpy(annot, put[i].tal, put[i].len);
        long off = (long)(data_offset + (int64_t)put[i].rec * record_size + 3 * 2);
        if (fseek(fp, off, SEEK_SET) != 0 || fwrite(annot, 1, sizeof(annot), fp) != sizeof(annot)) {
            fclose(fp); FAIL("could not write TALs"); remove(path); return;
        }
    }
    fclose(fp);

    if (eni_edf_open(&g_r, path) != ENI_OK) { FAIL("open failed"); remove(path); return; }
    eni_status_t rc = eni_edf_read_annotations(&g_r);
    const char *err = NULL;
    if (rc != ENI_OK) err = "read_annotations failed";
    else if (g_r.annotation_count != 2 || g_r.dropped_count != 0) err = "want 2 annotations, none dropped";
    else if (g_r.annotations[0].onset != -0.5 || g_r.annotations[0].duration != 0.0 ||
             strcmp(g_r.annotations[0].text, "Pre") != 0)
        err = "record 0 annotation wrong";
    else if (g_r.annotations[1].onset != 2.25 || g_r.annotations[1].duration != 1.5 ||
             strcmp(g_r.annotations[1].text, "Task 0123456789") != 0)
        err = "record 2 annotation wrong";
    /* Reading again starts over rather than appending */
    if (!err && (eni_edf_read_annotations(&g_r) != ENI_OK || g_r.annotation_count != 2))
        err = "second read did not start over";
    eni_edf_close(&g_r);
    if (!err && eni_edf_read_annotations(&g_r) != ENI_ERR_INVALID) err = "read_annotations accepted a closed file";
    if (!err && eni_edf_read_annotations(NULL) != ENI_ERR_INVALID) err = "read_annotations(NULL) accepted";
    remove(path);
    if (err) { FAIL(err); return; }
    PASS();
}

/* A file without an "EDF Annotations" signal has nothing to read. */
static void test_read_annotations_without_annotation_signal(void)
{
    TEST(edf_read_annotations_without_signal);
    char path[512];
    tmp_path(path, sizeof(path), "annot_none.edf");
    if (!write_two_channel_file(path, 2)) { FAIL("could not write the file"); remove(path); return; }
    if (eni_edf_open(&g_r, path) != ENI_OK) { FAIL("open failed"); remove(path); return; }
    eni_status_t rc = eni_edf_read_annotations(&g_r);
    int count = g_r.annotation_count;
    eni_edf_close(&g_r);
    remove(path);
    if (rc != ENI_OK || count != 0) { FAIL("file without annotations reported some"); return; }
    PASS();
}

int main(void)
{
    printf("=== EDF Reader/Writer Tests ===\n");
    test_conversion();
    test_roundtrip_two_channels_three_records();
    test_create_defaults();
    test_create_and_write_errors();
    test_open_and_read_errors();
    test_partial_read();
    test_write_annotation_in_memory();
    test_read_annotations_across_records();
    test_read_annotations_without_annotation_signal();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
