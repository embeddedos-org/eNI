// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// XDF (Extensible Data Format) reader/writer

#include "eni/xdf.h"
#include "eni/log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t xdf_read_varlen(FILE *fp)
{
    uint8_t b;
    if (fread(&b, 1, 1, fp) != 1) return 0;

    if (b == 1) {
        uint8_t len;
        if (fread(&len, 1, 1, fp) != 1) return 0;
        return len;
    } else if (b == 4) {
        uint32_t len;
        if (fread(&len, 1, 4, fp) != 4) return 0;
        return len;
    } else if (b == 8) {
        /* 64-bit length — we truncate to 32-bit */
        uint32_t lo, hi;
        if (fread(&lo, 1, 4, fp) != 4) return 0;
        if (fread(&hi, 1, 4, fp) != 4) return 0;
        return lo;
    }
    return b; /* length byte itself is the length */
}

static void xdf_write_varlen(FILE *fp, uint32_t len)
{
    if (len < 256) {
        uint8_t tag = 1, l = (uint8_t)len;
        fwrite(&tag, 1, 1, fp);
        fwrite(&l, 1, 1, fp);
    } else {
        uint8_t tag = 4;
        fwrite(&tag, 1, 1, fp);
        fwrite(&len, 1, 4, fp);
    }
}

/* The content of a Samples chunk, after the stream id, is
 *   NumSampleBytes (1, 4 or 8), NumSamples (that many bytes), then per sample
 *   TimeStampBytes (0 or 8), the time stamp if any, one value per channel.
 * Earlier versions of eNI wrote only the values. */
typedef struct {
    int     header;    /* bytes before the first sample; 0 in the old layout */
    int64_t samples;   /* NumSamples; not set in the old layout */
} xdf_samples_layout_t;

/* Tell the two layouts apart. head holds the first bytes (at most 10) of the
 * content and content_len is its declared size. The number of samples must fit
 * that size, which plain values do not do by chance. */
static xdf_samples_layout_t xdf_samples_layout(const uint8_t *head, size_t head_len,
                                               int64_t content_len, int channels)
{
    const xdf_samples_layout_t old = { 0, 0 };
    if (channels < 1 || head_len < 2) return old;
    size_t n = head[0];
    if ((n != 1 && n != 4 && n != 8) || head_len < 1 + n) return old;
    uint64_t samples = 0;
    memcpy(&samples, head + 1, n); /* little-endian, as every number here */

    int64_t body = content_len - 1 - (int64_t)n;
    int64_t sample = 1 + 8 * (int64_t)channels; /* without a time stamp */
    if (body < 0 || samples > (uint64_t)(body / sample)) return old;
    if (body - (int64_t)samples * sample > (int64_t)samples * 8) return old;
    if (samples > 0 && head_len > 1 + n && head[1 + n] != 0 && head[1 + n] != 8) return old;

    xdf_samples_layout_t spec = { 1 + (int)n, (int64_t)samples };
    return spec;
}

/* Read the content of a Samples chunk from the current position. Stores at
 * most max values in out and returns how many the file holds, up to max. */
static int64_t xdf_read_values(FILE *fp, int64_t content_len, int channels,
                               double *out, int64_t max)
{
    uint8_t head[10];
    long start = ftell(fp);
    size_t want = content_len < (int64_t)sizeof(head) ? (size_t)content_len : sizeof(head);
    size_t head_len = fread(head, 1, want, fp);
    xdf_samples_layout_t layout = xdf_samples_layout(head, head_len, content_len, channels);
    if (start < 0 || fseek(fp, start + layout.header, SEEK_SET) != 0) return 0;

    int64_t count = 0;
    double val;
    if (layout.header == 0) {
        for (int64_t i = 0; i < content_len / 8 && count < max; i++) {
            if (fread(&val, 8, 1, fp) != 1) break;
            if (out) out[count] = val;
            count++;
        }
        return count;
    }
    for (int64_t i = 0; i < layout.samples && count < max; i++) {
        uint8_t stamp_bytes;
        if (fread(&stamp_bytes, 1, 1, fp) != 1) break;
        if (stamp_bytes == 8 && fread(&val, 8, 1, fp) != 1) break;
        for (int ch = 0; ch < channels && count < max; ch++) {
            if (fread(&val, 8, 1, fp) != 1) return count;
            if (out) out[count] = val;
            count++;
        }
    }
    return count;
}

eni_status_t eni_xdf_open(eni_xdf_file_t *xdf, const char *path)
{
    if (!xdf || !path) return ENI_ERR_INVALID;
    memset(xdf, 0, sizeof(*xdf));

    xdf->fp = fopen(path, "rb");
    if (!xdf->fp) return ENI_ERR_IO;

    /* Verify magic: "XDF:" */
    char magic[4];
    if (fread(magic, 1, 4, xdf->fp) != 4 || memcmp(magic, "XDF:", 4) != 0) {
        fclose(xdf->fp);
        return ENI_ERR_CONFIG;
    }

    /* Size of the file, used to bound the sample counts below against what
     * the file can actually hold. */
    long xdf_file_size = -1;
    if (fseek(xdf->fp, 0, SEEK_END) == 0) {
        xdf_file_size = ftell(xdf->fp);
    }
    if (fseek(xdf->fp, 4, SEEK_SET) != 0) {
        fclose(xdf->fp);
        return ENI_ERR_IO;
    }

    /* Read chunks */
    while (!feof(xdf->fp)) {
        uint32_t chunk_len = xdf_read_varlen(xdf->fp);
        if (chunk_len == 0) break;

        uint16_t chunk_tag;
        if (fread(&chunk_tag, 1, 2, xdf->fp) != 2) break;

        long content_len = (long)chunk_len - 2;
        if (content_len <= 0) continue;

        switch (chunk_tag) {
        case ENI_XDF_CHUNK_FILEHEADER: {
            size_t to_read = (size_t)content_len;
            if (to_read >= sizeof(xdf->file_header)) to_read = sizeof(xdf->file_header) - 1;
            fread(xdf->file_header, 1, to_read, xdf->fp);
            if ((long)to_read < content_len) fseek(xdf->fp, content_len - (long)to_read, SEEK_CUR);
            break;
        }
        case ENI_XDF_CHUNK_STREAMHEADER: {
            if (xdf->stream_count >= ENI_XDF_MAX_STREAMS) {
                fseek(xdf->fp, content_len, SEEK_CUR);
                break;
            }
            uint32_t stream_id;
            if (fread(&stream_id, 1, 4, xdf->fp) != 4) goto done;
            content_len -= 4;

            eni_xdf_stream_t *s = &xdf->streams[xdf->stream_count];
            memset(s, 0, sizeof(*s));
            s->stream_id = (int)stream_id;

            /* Read XML content (simplified parse) */
            char *xml = (char *)malloc((size_t)content_len + 1);
            if (!xml) { fseek(xdf->fp, content_len, SEEK_CUR); break; }
            fread(xml, 1, (size_t)content_len, xdf->fp);
            xml[content_len] = '\0';

            /* Extract simple fields from XML */
            char *p;
            if ((p = strstr(xml, "<name>")) != NULL) {
                p += 6;
                char *end = strstr(p, "</name>");
                if (end) { int n = (int)(end - p); if (n > 79) n = 79; memcpy(s->name, p, (size_t)n); }
            }
            if ((p = strstr(xml, "<type>")) != NULL) {
                p += 6;
                char *end = strstr(p, "</type>");
                if (end) { int n = (int)(end - p); if (n > 31) n = 31; memcpy(s->type, p, (size_t)n); }
            }
            if ((p = strstr(xml, "<channel_count>")) != NULL) {
                s->channel_count = atoi(p + 15);
            }
            if ((p = strstr(xml, "<nominal_srate>")) != NULL) {
                s->nominal_srate = atof(p + 15);
            }
            if ((p = strstr(xml, "<channel_format>")) != NULL) {
                p += 16;
                char *end = strstr(p, "</channel_format>");
                if (end) { int n = (int)(end - p); if (n > 15) n = 15; memcpy(s->channel_format, p, (size_t)n); }
            }
            free(xml);
            xdf->stream_count++;
            break;
        }
        case ENI_XDF_CHUNK_CLOCKOFFSET: {
            uint32_t stream_id;
            if (fread(&stream_id, 1, 4, xdf->fp) != 4) goto done;
            double offset;
            if (fread(&offset, 1, 8, xdf->fp) != 8) goto done;
            fseek(xdf->fp, content_len - 12, SEEK_CUR);

            for (int i = 0; i < xdf->stream_count; i++) {
                if (xdf->streams[i].stream_id == (int)stream_id &&
                    xdf->streams[i].clock_offset_count < 64) {
                    xdf->streams[i].clock_offsets[xdf->streams[i].clock_offset_count++] = offset;
                }
            }
            break;
        }
        case ENI_XDF_CHUNK_SAMPLES: {
            /* Count the stream's values (double64, as eni_xdf_read_samples()
             * reads them) so sample_count can be set below. */
            if (content_len < 4) {
                fseek(xdf->fp, content_len, SEEK_CUR);
                break;
            }
            uint32_t stream_id;
            if (fread(&stream_id, 1, 4, xdf->fp) != 4) goto done;
            content_len -= 4;

            /* Count only payload the file actually contains. A chunk header
             * can declare any length, and seeking past the end of a regular
             * file succeeds, so a truncated or hostile chunk would otherwise
             * inflate sample_count without bound. Callers size buffers from
             * it — bindings/python/eni/data_formats.py allocates
             * sample_count * channel_count doubles up front — so an
             * unbounded count is an unbounded allocation. */
            long pos = ftell(xdf->fp);
            bool whole = xdf_file_size >= 0 && pos >= 0 && content_len <= xdf_file_size - pos;
            uint8_t head[10];
            size_t want = content_len < (long)sizeof(head) ? (size_t)content_len : sizeof(head);
            size_t head_len = whole ? fread(head, 1, want, xdf->fp) : 0;

            /* Every entry with this stream id, not just the first:
             * eni_xdf_read_samples() returns the chunk's values for each of
             * them, so stopping early would leave duplicates reporting zero. */
            for (int i = 0; i < xdf->stream_count; i++) {
                eni_xdf_stream_t *s = &xdf->streams[i];
                if (s->stream_id != (int)stream_id) continue;
                if (whole) {
                    xdf_samples_layout_t layout =
                        xdf_samples_layout(head, head_len, content_len, s->channel_count);
                    s->sample_count += layout.header ? layout.samples * s->channel_count
                                                     : content_len / 8;
                } else if (pos >= 0 && fseek(xdf->fp, pos, SEEK_SET) == 0) {
                    /* Cut off: count what can still be read */
                    s->sample_count += xdf_read_values(xdf->fp, content_len, s->channel_count,
                                                       NULL, INT64_MAX);
                }
            }
            if (pos >= 0) fseek(xdf->fp, pos, SEEK_SET);
            fseek(xdf->fp, content_len, SEEK_CUR);
            break;
        }
        default:
            fseek(xdf->fp, content_len, SEEK_CUR);
            break;
        }
    }

done:
    /* sample_count is per channel (values are interleaved across channels);
     * round up so sample_count * channel_count still covers every value. */
    for (int i = 0; i < xdf->stream_count; i++) {
        eni_xdf_stream_t *s = &xdf->streams[i];
        if (s->channel_count > 1)
            s->sample_count = (s->sample_count + s->channel_count - 1) / s->channel_count;
    }
    ENI_LOG_INFO("xdf", "opened %s: %d streams", path, xdf->stream_count);
    return ENI_OK;
}

eni_status_t eni_xdf_read_samples(eni_xdf_file_t *xdf, int stream_id,
                                   double *samples, int max_samples,
                                   int *samples_read)
{
    if (!xdf || !xdf->fp || !samples || !samples_read) return ENI_ERR_INVALID;

    int channels = 0;
    for (int i = 0; i < xdf->stream_count && channels == 0; i++)
        if (xdf->streams[i].stream_id == stream_id) channels = xdf->streams[i].channel_count;

    *samples_read = 0;
    rewind(xdf->fp);
    fseek(xdf->fp, 4, SEEK_SET); /* skip magic */

    while (!feof(xdf->fp) && *samples_read < max_samples) {
        uint32_t chunk_len = xdf_read_varlen(xdf->fp);
        if (chunk_len == 0) break;

        uint16_t chunk_tag;
        if (fread(&chunk_tag, 1, 2, xdf->fp) != 2) break;
        long content_len = (long)chunk_len - 2;

        if (chunk_tag == ENI_XDF_CHUNK_SAMPLES) {
            uint32_t sid;
            if (fread(&sid, 1, 4, xdf->fp) != 4) break;
            content_len -= 4;

            long pos = ftell(xdf->fp);
            if ((int)sid == stream_id && content_len > 0) /* assume double64 */
                *samples_read += (int)xdf_read_values(xdf->fp, content_len, channels,
                                                      samples + *samples_read,
                                                      max_samples - *samples_read);
            if (content_len > 0 && pos >= 0) fseek(xdf->fp, pos + content_len, SEEK_SET);
        } else {
            fseek(xdf->fp, content_len, SEEK_CUR);
        }
    }
    return ENI_OK;
}

void eni_xdf_close(eni_xdf_file_t *xdf)
{
    if (xdf && xdf->fp) { fclose(xdf->fp); xdf->fp = NULL; }
}

eni_status_t eni_xdf_create(eni_xdf_file_t *xdf, const char *path)
{
    if (!xdf || !path) return ENI_ERR_INVALID;
    memset(xdf, 0, sizeof(*xdf));

    xdf->fp = fopen(path, "wb");
    if (!xdf->fp) return ENI_ERR_IO;
    xdf->writing = true;

    fwrite("XDF:", 1, 4, xdf->fp);

    /* File header chunk */
    const char *fh = "<?xml version=\"1.0\"?><info><version>1.0</version></info>";
    uint32_t fh_len = (uint32_t)strlen(fh) + 2;
    xdf_write_varlen(xdf->fp, fh_len);
    uint16_t tag = ENI_XDF_CHUNK_FILEHEADER;
    fwrite(&tag, 1, 2, xdf->fp);
    fwrite(fh, 1, strlen(fh), xdf->fp);

    return ENI_OK;
}

eni_status_t eni_xdf_add_stream(eni_xdf_file_t *xdf, const eni_xdf_stream_t *stream)
{
    if (!xdf || !xdf->writing || !stream) return ENI_ERR_INVALID;
    if (xdf->stream_count >= ENI_XDF_MAX_STREAMS) return ENI_ERR_OVERFLOW;

    xdf->streams[xdf->stream_count++] = *stream;

    /* Write stream header chunk */
    char xml[512];
    int xml_len = snprintf(xml, sizeof(xml),
        "<?xml version=\"1.0\"?><info>"
        "<name>%s</name><type>%s</type>"
        "<channel_count>%d</channel_count>"
        "<nominal_srate>%.1f</nominal_srate>"
        "<channel_format>%s</channel_format>"
        "</info>",
        stream->name, stream->type,
        stream->channel_count, stream->nominal_srate,
        stream->channel_format[0] ? stream->channel_format : "double64");

    uint32_t chunk_len = (uint32_t)xml_len + 6;
    xdf_write_varlen(xdf->fp, chunk_len);
    uint16_t tag = ENI_XDF_CHUNK_STREAMHEADER;
    fwrite(&tag, 1, 2, xdf->fp);
    uint32_t sid = (uint32_t)stream->stream_id;
    fwrite(&sid, 1, 4, xdf->fp);
    fwrite(xml, 1, (size_t)xml_len, xdf->fp);

    return ENI_OK;
}

eni_status_t eni_xdf_write_samples(eni_xdf_file_t *xdf, int stream_id,
                                    const double *samples, int num_samples)
{
    if (!xdf || !xdf->writing || !xdf->fp || !samples) return ENI_ERR_INVALID;

    int channels = -1;
    for (int i = 0; i < xdf->stream_count && channels < 0; i++)
        if (xdf->streams[i].stream_id == stream_id) channels = xdf->streams[i].channel_count;
    if (channels < 0) return ENI_ERR_NOT_FOUND;
    if (channels == 0 || num_samples < 0 || num_samples % channels != 0) return ENI_ERR_INVALID;

    /* Per sample: TimeStampBytes (0, the reader derives the time from
     * nominal_srate), then one value per channel */
    uint32_t count = (uint32_t)(num_samples / channels);
    uint64_t chunk_len = 2 + 4 + 5 + (uint64_t)count + (uint64_t)num_samples * 8;
    if (chunk_len > UINT32_MAX) return ENI_ERR_OVERFLOW;
    xdf_write_varlen(xdf->fp, (uint32_t)chunk_len);
    uint16_t tag = ENI_XDF_CHUNK_SAMPLES;
    fwrite(&tag, 1, 2, xdf->fp);
    uint32_t sid = (uint32_t)stream_id;
    fwrite(&sid, 1, 4, xdf->fp);
    uint8_t count_bytes = 4;
    fwrite(&count_bytes, 1, 1, xdf->fp);
    fwrite(&count, 1, 4, xdf->fp);
    for (uint32_t i = 0; i < count; i++) {
        uint8_t stamp_bytes = 0;
        fwrite(&stamp_bytes, 1, 1, xdf->fp);
        fwrite(samples + (size_t)i * (size_t)channels, 8, (size_t)channels, xdf->fp);
    }

    return ENI_OK;
}

eni_status_t eni_xdf_write_clock_offset(eni_xdf_file_t *xdf, int stream_id, double offset)
{
    if (!xdf || !xdf->writing || !xdf->fp) return ENI_ERR_INVALID;

    uint32_t chunk_len = 14; /* 2 tag + 4 sid + 8 offset */
    xdf_write_varlen(xdf->fp, chunk_len);
    uint16_t tag = ENI_XDF_CHUNK_CLOCKOFFSET;
    fwrite(&tag, 1, 2, xdf->fp);
    uint32_t sid = (uint32_t)stream_id;
    fwrite(&sid, 1, 4, xdf->fp);
    fwrite(&offset, 1, 8, xdf->fp);

    return ENI_OK;
}

eni_status_t eni_xdf_finalize(eni_xdf_file_t *xdf)
{
    if (!xdf || !xdf->fp || !xdf->writing) return ENI_ERR_INVALID;

    /* Write stream footer chunks */
    for (int i = 0; i < xdf->stream_count; i++) {
        const char *xml = "<?xml version=\"1.0\"?><info></info>";
        uint32_t chunk_len = (uint32_t)strlen(xml) + 6;
        xdf_write_varlen(xdf->fp, chunk_len);
        uint16_t tag = ENI_XDF_CHUNK_STREAMFOOTER;
        fwrite(&tag, 1, 2, xdf->fp);
        uint32_t sid = (uint32_t)xdf->streams[i].stream_id;
        fwrite(&sid, 1, 4, xdf->fp);
        fwrite(xml, 1, strlen(xml), xdf->fp);
    }

    fclose(xdf->fp);
    xdf->fp = NULL;
    xdf->writing = false;
    return ENI_OK;
}
