// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// EDF+ reader/writer per European Data Format specification

#include "eni/edf.h"
#include "eni/log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <limits.h>

/* Read a fixed-width ASCII header field of len bytes (at most 80) into buf,
 * which holds cap bytes. All len characters are kept when buf has room for
 * them and the terminator; trailing spaces are trimmed. */
static void read_fixed(FILE *fp, char *buf, size_t cap, int len)
{
    char field[81];
    size_t n = fread(field, 1, (size_t)len, fp);
    size_t end = n < cap - 1 ? n : cap - 1;
    memcpy(buf, field, end);
    buf[end] = '\0';
    /* Trim trailing spaces */
    for (size_t i = end; i > 0 && buf[i - 1] == ' '; i--)
        buf[i - 1] = '\0';
}

static void write_fixed(FILE *fp, const char *str, int len)
{
    int slen = (int)strlen(str);
    if (slen > len) slen = len;
    fwrite(str, 1, (size_t)slen, fp);
    for (int i = slen; i < len; i++) fputc(' ', fp);
}

static void write_fixed_int(FILE *fp, int val, int len)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", val);
    write_fixed(fp, buf, len);
}

static void write_fixed_double(FILE *fp, double val, int len)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%.6g", val);
    write_fixed(fp, buf, len);
}

double eni_edf_digital_to_physical(const eni_channel_info_t *ch, int16_t digital)
{
    if (!ch) return 0.0;
    double gain = (ch->physical_max - ch->physical_min) /
                  (double)(ch->digital_max - ch->digital_min);
    return ch->physical_min + gain * (digital - ch->digital_min);
}

int16_t eni_edf_physical_to_digital(const eni_channel_info_t *ch, double physical)
{
    if (!ch) return 0;
    double gain = (double)(ch->digital_max - ch->digital_min) /
                  (ch->physical_max - ch->physical_min);
    double d = ch->digital_min + gain * (physical - ch->physical_min);
    if (d < -32768.0) d = -32768.0;
    if (d > 32767.0) d = 32767.0;
    return (int16_t)round(d);
}

eni_status_t eni_edf_open(eni_edf_file_t *edf, const char *path)
{
    if (!edf || !path) return ENI_ERR_INVALID;
    memset(edf, 0, sizeof(*edf));

    edf->fp = fopen(path, "rb");
    if (!edf->fp) return ENI_ERR_IO;

    edf->writing = false;
    edf->header.format = ENI_FORMAT_EDF;

    /* Read main header (256 bytes) */
    char buf[81];
    read_fixed(edf->fp, buf, sizeof(buf), 8);  /* version */
    read_fixed(edf->fp, edf->header.patient, sizeof(edf->header.patient), 80);
    read_fixed(edf->fp, edf->header.recording, sizeof(edf->header.recording), 80);
    read_fixed(edf->fp, edf->header.start_date, sizeof(edf->header.start_date), 8);
    read_fixed(edf->fp, edf->header.start_time, sizeof(edf->header.start_time), 8);

    read_fixed(edf->fp, buf, sizeof(buf), 8);  /* header size in bytes */
    int header_bytes = atoi(buf);

    read_fixed(edf->fp, buf, sizeof(buf), 44); /* reserved / EDF+C or EDF+D */

    read_fixed(edf->fp, buf, sizeof(buf), 8);  /* number of data records */
    edf->header.num_records = atoll(buf);

    read_fixed(edf->fp, buf, sizeof(buf), 8);  /* duration of data record */
    edf->header.record_duration = atof(buf);

    read_fixed(edf->fp, buf, sizeof(buf), 4);  /* number of signals */
    edf->header.num_channels = atoi(buf);

    if (edf->header.num_channels <= 0 || edf->header.num_channels > ENI_DATA_MAX_CHANNELS) {
        fclose(edf->fp);
        return ENI_ERR_CONFIG;
    }

    int ns = edf->header.num_channels;

    /* Read signal headers */
    for (int i = 0; i < ns; i++)
        read_fixed(edf->fp, edf->header.channels[i].label, sizeof(edf->header.channels[i].label), 16);
    for (int i = 0; i < ns; i++)
        read_fixed(edf->fp, edf->header.channels[i].transducer, sizeof(edf->header.channels[i].transducer), 80);
    for (int i = 0; i < ns; i++)
        read_fixed(edf->fp, edf->header.channels[i].physical_dim, sizeof(edf->header.channels[i].physical_dim), 8);
    for (int i = 0; i < ns; i++) {
        read_fixed(edf->fp, buf, sizeof(buf), 8);
        edf->header.channels[i].physical_min = atof(buf);
    }
    for (int i = 0; i < ns; i++) {
        read_fixed(edf->fp, buf, sizeof(buf), 8);
        edf->header.channels[i].physical_max = atof(buf);
    }
    for (int i = 0; i < ns; i++) {
        read_fixed(edf->fp, buf, sizeof(buf), 8);
        edf->header.channels[i].digital_min = atoi(buf);
    }
    for (int i = 0; i < ns; i++) {
        read_fixed(edf->fp, buf, sizeof(buf), 8);
        edf->header.channels[i].digital_max = atoi(buf);
    }
    for (int i = 0; i < ns; i++)
        read_fixed(edf->fp, buf, sizeof(buf), 80); /* prefiltering — skip */
    for (int i = 0; i < ns; i++) {
        read_fixed(edf->fp, buf, sizeof(buf), 8);
        edf->header.channels[i].samples_per_record = atoi(buf);
        if (edf->header.record_duration > 0.0)
            edf->header.channels[i].sample_rate =
                edf->header.channels[i].samples_per_record / edf->header.record_duration;
    }
    for (int i = 0; i < ns; i++)
        read_fixed(edf->fp, buf, sizeof(buf), 32); /* reserved per signal — skip */

    /* Calculate record size and data offset */
    edf->record_size = 0;
    edf->record_samples = 0;
    for (int i = 0; i < ns; i++) {
        edf->record_samples += edf->header.channels[i].samples_per_record;
        edf->record_size += edf->header.channels[i].samples_per_record * 2; /* 16-bit */
    }

    edf->data_offset = header_bytes;

    ENI_LOG_INFO("edf", "opened %s: %d channels, %lld records, %.1fs/record",
                 path, ns, (long long)edf->header.num_records, edf->header.record_duration);
    return ENI_OK;
}

eni_status_t eni_edf_read_record(eni_edf_file_t *edf, int64_t record_idx,
                                  double *samples, int max_samples)
{
    if (!edf || !edf->fp || edf->writing || !samples) return ENI_ERR_INVALID;
    if (record_idx < 0 || record_idx >= edf->header.num_records) return ENI_ERR_INVALID;

    int64_t offset = edf->data_offset + record_idx * edf->record_size;
    if (fseek(edf->fp, (long)offset, SEEK_SET) != 0) return ENI_ERR_IO;

    int sample_idx = 0;
    for (int ch = 0; ch < edf->header.num_channels; ch++) {
        int spr = edf->header.channels[ch].samples_per_record;
        for (int s = 0; s < spr && sample_idx < max_samples; s++) {
            uint8_t lo, hi;
            if (fread(&lo, 1, 1, edf->fp) != 1) return ENI_ERR_IO;
            if (fread(&hi, 1, 1, edf->fp) != 1) return ENI_ERR_IO;
            int16_t digital = (int16_t)((hi << 8) | lo);
            samples[sample_idx++] = eni_edf_digital_to_physical(&edf->header.channels[ch], digital);
        }
    }
    return ENI_OK;
}

eni_status_t eni_edf_read_annotations(eni_edf_file_t *edf)
{
    /* Find EDF Annotations channel */
    if (!edf || !edf->fp) return ENI_ERR_INVALID;

    int annot_ch = -1;
    for (int i = 0; i < edf->header.num_channels; i++) {
        if (strstr(edf->header.channels[i].label, "Annotations") != NULL) {
            annot_ch = i;
            break;
        }
    }
    if (annot_ch < 0) return ENI_OK; /* No annotations channel */

    edf->annotation_count = 0;
    edf->dropped_count = 0;
    /* Parse TAL (Time-stamped Annotation Lists) from annotation channel */
    /* Each TAL: +onset\x15duration\x14annotation\x14\x00 */
    /* Every record is scanned even once the table is full, so dropped_count
     * ends up being the true number of annotations lost rather than however
     * many happened to be seen before the parser stopped.
     *
     * Because of that, the scan length is no longer bounded by the table
     * filling up, so it must be bounded by the file instead. An EDF header
     * can claim any record count, and seeking past the end of a regular file
     * succeeds, so a short file claiming 99,999,999 records would otherwise
     * hold this loop in a malloc/fseek/fread cycle for every claimed record.
     * Clamp the scan to the records the file actually contains. */
    int64_t num_records = edf->header.num_records;
    if (edf->record_size > 0 && fseek(edf->fp, 0, SEEK_END) == 0) {
        long file_size = ftell(edf->fp);
        if (file_size >= 0) {
            int64_t avail = ((int64_t)file_size - edf->data_offset) / edf->record_size;
            if (avail < 0) avail = 0;
            if (avail < num_records) num_records = avail;
        }
    }

    for (int64_t r = 0; r < num_records; r++) {
        int64_t offset = edf->data_offset + r * edf->record_size;
        /* Skip to annotation channel */
        for (int c = 0; c < annot_ch; c++)
            offset += edf->header.channels[c].samples_per_record * 2;

        if (fseek(edf->fp, (long)offset, SEEK_SET) != 0) continue;

        int annot_bytes = edf->header.channels[annot_ch].samples_per_record * 2;
        char *buf = (char *)malloc((size_t)annot_bytes + 1);
        if (!buf) return ENI_ERR_NOMEM;

        size_t nread = fread(buf, 1, (size_t)annot_bytes, edf->fp);
        buf[nread] = '\0';

        /* Parse every TAL in the signal. A TAL is
         *   +onset [0x15 duration] 0x14 [annotation 0x14]... 0x00
         * and the first one in each record is the time-keeping TAL, which
         * has no annotation. Bytes after the last TAL are 0x00 padding. */
        int pos = 0;
        while (pos < (int)nread) {
            if (buf[pos] != '+' && buf[pos] != '-') { pos++; continue; }

            double onset = strtod(&buf[pos], NULL);
            double duration = 0.0;

            /* Find the duration separator (0x15) or the end of the onset (0x14) */
            int p = pos;
            while (p < (int)nread && buf[p] != '\x15' && buf[p] != '\x14')
                p++;
            if (p < (int)nread && buf[p] == '\x15') {
                duration = strtod(&buf[p + 1], NULL);
                while (p < (int)nread && buf[p] != '\x14') p++;
            }

            /* Each annotation follows a 0x14 and ends at the next 0x14 */
            while (p < (int)nread && buf[p] == '\x14') {
                int text_start = p + 1;
                int text_end = text_start;
                while (text_end < (int)nread && buf[text_end] != '\x14' && buf[text_end] != '\0')
                    text_end++;

                int text_len = text_end - text_start;
                /* text_len == 0 is the empty text of a time-keeping TAL, not
                 * an annotation, so it is neither stored nor counted. */
                if (text_len > 0) {
                    if (text_len >= (int)sizeof(edf->annotations[0].text) ||
                        edf->annotation_count >= ENI_EDF_MAX_ANNOTATIONS) {
                        /* A real annotation that will not fit: too long for
                         * the fixed text buffer, or the table is full. Count
                         * it so the caller can tell a truncated read from a
                         * file that simply has few annotations. */
                        if (edf->dropped_count < INT_MAX) edf->dropped_count++;
                    } else {
                        eni_edf_annotation_t *a = &edf->annotations[edf->annotation_count];
                        a->onset = onset;
                        a->duration = duration;
                        memcpy(a->text, &buf[text_start], (size_t)text_len);
                        a->text[text_len] = '\0';
                        edf->annotation_count++;
                    }
                }
                p = text_end;
            }

            /* Skip to the 0x00 that ends this TAL; the next TAL follows it */
            while (p < (int)nread && buf[p] != '\0') p++;
            pos = p + 1;
        }
        free(buf);
    }

    if (edf->dropped_count > 0) {
        ENI_LOG_WARN("edf", "dropped %d annotation(s): %d stored, table holds %d",
                     edf->dropped_count, edf->annotation_count, ENI_EDF_MAX_ANNOTATIONS);
        return ENI_ERR_OVERFLOW;
    }
    return ENI_OK;
}

void eni_edf_close(eni_edf_file_t *edf)
{
    if (!edf) return;
    if (edf->fp) { fclose(edf->fp); edf->fp = NULL; }
}

eni_status_t eni_edf_create(eni_edf_file_t *edf, const char *path,
                             const eni_data_header_t *header)
{
    if (!edf || !path || !header) return ENI_ERR_INVALID;
    if (header->num_channels <= 0 || header->num_channels > ENI_DATA_MAX_CHANNELS)
        return ENI_ERR_INVALID;

    memset(edf, 0, sizeof(*edf));
    edf->header = *header;
    edf->header.format = ENI_FORMAT_EDF;
    edf->writing = true;

    /* Readable too: finalize() moves the records to make room for annotations */
    edf->fp = fopen(path, "w+b");
    if (!edf->fp) return ENI_ERR_IO;

    int ns = header->num_channels;

    /* Write main header */
    write_fixed(edf->fp, "0", 8);        /* version */
    write_fixed(edf->fp, header->patient, 80);
    write_fixed(edf->fp, header->recording, 80);
    write_fixed(edf->fp, header->start_date[0] ? header->start_date : "01.01.26", 8);
    write_fixed(edf->fp, header->start_time[0] ? header->start_time : "00.00.00", 8);

    int header_size = 256 + ns * 256;
    write_fixed_int(edf->fp, header_size, 8);
    write_fixed(edf->fp, "EDF+C", 44);   /* reserved — continuous */
    write_fixed(edf->fp, "-1", 8);        /* num records — updated on finalize */
    write_fixed_double(edf->fp, header->record_duration > 0.0 ? header->record_duration : 1.0, 8);
    write_fixed_int(edf->fp, ns, 4);

    /* Signal headers */
    for (int i = 0; i < ns; i++)
        write_fixed(edf->fp, header->channels[i].label, 16);
    for (int i = 0; i < ns; i++)
        write_fixed(edf->fp, header->channels[i].transducer, 80);
    for (int i = 0; i < ns; i++)
        write_fixed(edf->fp, header->channels[i].physical_dim, 8);
    for (int i = 0; i < ns; i++)
        write_fixed_double(edf->fp, header->channels[i].physical_min, 8);
    for (int i = 0; i < ns; i++)
        write_fixed_double(edf->fp, header->channels[i].physical_max, 8);
    for (int i = 0; i < ns; i++)
        write_fixed_int(edf->fp, header->channels[i].digital_min, 8);
    for (int i = 0; i < ns; i++)
        write_fixed_int(edf->fp, header->channels[i].digital_max, 8);
    for (int i = 0; i < ns; i++)
        write_fixed(edf->fp, "", 80); /* prefiltering */
    for (int i = 0; i < ns; i++)
        write_fixed_int(edf->fp, header->channels[i].samples_per_record, 8);
    for (int i = 0; i < ns; i++)
        write_fixed(edf->fp, "", 32); /* reserved per signal */

    edf->data_offset = header_size;
    edf->record_size = 0;
    edf->record_samples = 0;
    for (int i = 0; i < ns; i++) {
        edf->record_samples += header->channels[i].samples_per_record;
        edf->record_size += header->channels[i].samples_per_record * 2;
    }

    return ENI_OK;
}

eni_status_t eni_edf_write_record(eni_edf_file_t *edf, const double *samples,
                                   int num_samples)
{
    if (!edf || !edf->fp || !edf->writing || !samples) return ENI_ERR_INVALID;

    /* A record holds samples_per_record samples of every channel, no more and
     * no less. Writing fewer would make the record shorter than the header
     * says, and every later record would be read from the wrong offset.
     * Writing more has nowhere to put the tail: the loop below stops at one
     * record, so the extra samples would be dropped on the floor while
     * num_records still advanced and the call still reported success. Both
     * are caller bugs; refuse them before touching the file. */
    if (num_samples != edf->record_samples) {
        ENI_LOG_ERROR("edf", "write_record: got %d samples, a record is %d",
                      num_samples, edf->record_samples);
        return ENI_ERR_INVALID;
    }

    int sample_idx = 0;
    for (int ch = 0; ch < edf->header.num_channels; ch++) {
        int spr = edf->header.channels[ch].samples_per_record;
        for (int s = 0; s < spr && sample_idx < num_samples; s++) {
            int16_t digital = eni_edf_physical_to_digital(&edf->header.channels[ch], samples[sample_idx++]);
            uint8_t lo = (uint8_t)(digital & 0xFF);
            uint8_t hi = (uint8_t)((digital >> 8) & 0xFF);
            fwrite(&lo, 1, 1, edf->fp);
            fwrite(&hi, 1, 1, edf->fp);
        }
    }
    edf->header.num_records++;
    return ENI_OK;
}

eni_status_t eni_edf_write_annotation(eni_edf_file_t *edf, double onset,
                                       double duration, const char *text)
{
    if (!edf || edf->annotation_count >= ENI_EDF_MAX_ANNOTATIONS) return ENI_ERR_OVERFLOW;

    eni_edf_annotation_t *a = &edf->annotations[edf->annotation_count++];
    a->onset = onset;
    a->duration = duration;
    if (text) strncpy(a->text, text, sizeof(a->text) - 1);
    return ENI_OK;
}

/* Write val as a TAL number: digits and a dot only, no exponent and no
 * trailing zeros. buf needs room for the longest double, ENI_TAL_NUMBER. */
#define ENI_TAL_NUMBER 330
static void format_tal_number(char *buf, double val, bool sign)
{
    snprintf(buf, ENI_TAL_NUMBER, sign ? "%+.6f" : "%.6f", val);
    size_t n = strlen(buf);
    while (n > 0 && buf[n - 1] == '0') n--;
    if (n > 0 && buf[n - 1] == '.') n--;
    buf[n] = '\0';
}

/* Format one annotation as a TAL, its closing 0x00 included. Returns its size.
 * A NULL text gives the time-keeping TAL that starts every record. */
#define ENI_TAL_MAX (2 * ENI_TAL_NUMBER + 256 + 4)
static int format_tal(char *tal, double onset, double duration, const char *text)
{
    char on[ENI_TAL_NUMBER], dur[ENI_TAL_NUMBER];
    format_tal_number(on, onset, true);
    int n;
    if (duration > 0.0) {
        format_tal_number(dur, duration, false);
        n = snprintf(tal, ENI_TAL_MAX, "%s\x15%s\x14", on, dur);
    } else {
        n = snprintf(tal, ENI_TAL_MAX, "%s\x14", on);
    }
    for (; text && *text; text++) {
        /* Control characters delimit the fields of a TAL */
        bool control = (unsigned char)*text < 0x20 &&
                       *text != '\t' && *text != '\n' && *text != '\r';
        tal[n++] = control ? ' ' : *text;
    }
    tal[n++] = '\x14';
    tal[n++] = '\0';
    return n;
}

/* Fill buf with the TALs of record r, or only measure them when buf is NULL.
 * Annotations are spread over the records in the order they were added. */
static int format_record_tals(const eni_edf_file_t *edf, int64_t r, int64_t num_records,
                              int *next, char *buf)
{
    double record_duration = edf->header.record_duration > 0.0 ? edf->header.record_duration : 1.0;
    char tal[ENI_TAL_MAX];
    int size = format_tal(tal, (double)r * record_duration, 0.0, NULL);
    if (buf) memcpy(buf, tal, (size_t)size);
    while (*next < edf->annotation_count &&
           *next * num_records / edf->annotation_count == r) {
        const eni_edf_annotation_t *a = &edf->annotations[(*next)++];
        int n = format_tal(tal, a->onset, a->duration, a->text);
        if (buf) memcpy(buf + size, tal, (size_t)n);
        size += n;
    }
    return size;
}

/* Turn the plain records written so far into an EDF+ file: add an "EDF
 * Annotations" signal to the header and to every record. The size of that
 * signal is only known now, so the records move towards the end of the file,
 * last one first. */
static eni_status_t append_annotations_signal(eni_edf_file_t *edf)
{
    static const int width[] = { 16, 80, 8, 8, 8, 8, 8, 80, 8, 32 };
    int ns = edf->header.num_channels;
    if (ns >= ENI_DATA_MAX_CHANNELS) return ENI_ERR_OVERFLOW;
    if (edf->record_size <= 0 || fseek(edf->fp, 0, SEEK_END) != 0) return ENI_ERR_IO;
    int64_t num_records = ((int64_t)ftell(edf->fp) - edf->data_offset) / edf->record_size;
    /* Annotations live inside data records */
    if (num_records <= 0) return ENI_ERR_RUNTIME;

    int tal_bytes = 0, next = 0;
    for (int64_t r = 0; r < num_records; r++) {
        int size = format_record_tals(edf, r, num_records, &next, NULL);
        if (size > tal_bytes) tal_bytes = size;
    }
    tal_bytes += tal_bytes % 2; /* whole 16-bit samples */

    size_t old_header = (size_t)edf->data_offset;
    size_t old_record = (size_t)edf->record_size;
    size_t new_record = old_record + (size_t)tal_bytes;
    char *header = (char *)malloc(old_header);
    char *record = (char *)malloc(new_record);
    eni_status_t rc = (header && record) ? ENI_OK : ENI_ERR_NOMEM;

    for (int64_t r = num_records - 1; rc == ENI_OK && r >= 0; r--) {
        memset(record, 0, new_record);
        /* The first annotation of record r is the first i with
         * i * num_records / annotation_count >= r */
        next = (int)((r * edf->annotation_count + num_records - 1) / num_records);
        format_record_tals(edf, r, num_records, &next, record + old_record);
        if (fseek(edf->fp, (long)((int64_t)old_header + r * (int64_t)old_record), SEEK_SET) != 0 ||
            fread(record, 1, old_record, edf->fp) != old_record ||
            fseek(edf->fp, (long)((int64_t)old_header + 256 + r * (int64_t)new_record), SEEK_SET) != 0 ||
            fwrite(record, 1, new_record, edf->fp) != new_record)
            rc = ENI_ERR_IO;
    }

    if (rc == ENI_OK && (fseek(edf->fp, 0, SEEK_SET) != 0 ||
                         fread(header, 1, old_header, edf->fp) != old_header ||
                         fseek(edf->fp, 184, SEEK_SET) != 0))
        rc = ENI_ERR_IO;
    if (rc == ENI_OK) {
        write_fixed_int(edf->fp, (int)old_header + 256, 8);
        write_fixed(edf->fp, "EDF+C", 44);
        fwrite(header + 236, 1, 16, edf->fp); /* record count and duration */
        write_fixed_int(edf->fp, ns + 1, 4);

        /* The signal header holds each field for all signals in turn, so the
         * new signal adds one value after each field. */
        char samples[16];
        snprintf(samples, sizeof(samples), "%d", tal_bytes / 2);
        const char *value[] = { "EDF Annotations", "", "", "-1", "1",
                                "-32768", "32767", "", samples, "" };
        const char *old = header + 256;
        for (int f = 0; f < 10; f++) {
            fwrite(old, 1, (size_t)(ns * width[f]), edf->fp);
            old += ns * width[f];
            write_fixed(edf->fp, value[f], width[f]);
        }
        if (ferror(edf->fp)) rc = ENI_ERR_IO;
    }
    free(header);
    free(record);
    return rc;
}

eni_status_t eni_edf_finalize(eni_edf_file_t *edf)
{
    if (!edf || !edf->fp || !edf->writing) return ENI_ERR_INVALID;

    eni_status_t rc = ENI_OK;
    if (edf->annotation_count > 0) {
        rc = append_annotations_signal(edf);
        if (rc != ENI_OK)
            ENI_LOG_ERROR("edf", "finalize: could not write %d annotation(s)", edf->annotation_count);
    }

    /* Update number of records in header */
    fseek(edf->fp, 236, SEEK_SET);
    write_fixed_int(edf->fp, (int)edf->header.num_records, 8);

    fclose(edf->fp);
    edf->fp = NULL;
    edf->writing = false;
    return rc;
}
