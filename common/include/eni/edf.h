// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// EDF+ (European Data Format) reader/writer per specification

#ifndef ENI_EDF_H
#define ENI_EDF_H

#include "eni/data_format.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ENI_EDF_HEADER_SIZE      256
#define ENI_EDF_SIGNAL_HDR_SIZE  256
#define ENI_EDF_MAX_ANNOTATIONS  1024

typedef struct {
    double onset;
    double duration;
    char   text[256];
} eni_edf_annotation_t;

/* Host-side type — do not put one on the stack.
 *
 * The inline annotations table is ENI_EDF_MAX_ANNOTATIONS *
 * sizeof(eni_edf_annotation_t) = 272 KB on its own, and the whole struct
 * measures 332032 bytes (324 KB) on x86-64. That overruns a typical embedded
 * thread stack outright, and even on a host it is a surprising object to
 * copy. Allocate it statically or on the heap, never as a local, and always
 * pass it by pointer — never by value. */
typedef struct {
    eni_data_header_t     header;
    eni_edf_annotation_t  annotations[ENI_EDF_MAX_ANNOTATIONS];
    int                   annotation_count;
    /* Annotations present in the file that eni_edf_read_annotations() could
     * not store: text that does not fit eni_edf_annotation_t::text, or any
     * annotation past ENI_EDF_MAX_ANNOTATIONS. Zero means the read was
     * complete. See eni_edf_read_annotations(). */
    int                   dropped_count;
    FILE                 *fp;
    bool                  writing;
    int64_t               data_offset;
    int                   record_size;    /* bytes per data record */
    int                   record_samples; /* samples per data record, summed
                                           * over every channel */
} eni_edf_file_t;

/* Reading */
eni_status_t eni_edf_open(eni_edf_file_t *edf, const char *path);
eni_status_t eni_edf_read_record(eni_edf_file_t *edf, int64_t record_idx,
                                  double *samples, int max_samples);
/* Parse every annotation in the file into edf->annotations.
 *
 * Sets edf->annotation_count to the number stored and edf->dropped_count to
 * the number found but not stored: an annotation whose text needs
 * sizeof(eni_edf_annotation_t::text) bytes or more, and every annotation
 * past ENI_EDF_MAX_ANNOTATIONS. The whole file is scanned either way, so
 * dropped_count is the true number lost, not the number seen before the
 * parser gave up.
 *
 * Returns ENI_OK when every annotation was stored, and ENI_ERR_OVERFLOW when
 * dropped_count > 0 — the stored annotations are still valid and complete up
 * to annotation_count, but the list is not the whole file. ENI_OK with a
 * short list therefore means a short file, not a truncated read.
 *
 * Returns ENI_ERR_INVALID when edf is NULL or has no open file handle.
 *
 * The scan is bounded by the records the file actually contains, not by the
 * record count its header claims, so a malformed header cannot make this
 * run for longer than the file warrants.
 *
 *   eni_edf_file_t *edf = malloc(sizeof *edf);   // 324 KB: never on the stack
 *   if (eni_edf_open(edf, path) == ENI_OK) {
 *       eni_status_t rc = eni_edf_read_annotations(edf);
 *       if (rc == ENI_ERR_OVERFLOW)
 *           printf("%d stored, %d lost\n",
 *                  edf->annotation_count, edf->dropped_count);
 *       for (int i = 0; i < edf->annotation_count; i++)
 *           printf("%.3fs %s\n",
 *                  edf->annotations[i].onset, edf->annotations[i].text);
 *       eni_edf_close(edf);
 *   }
 *   free(edf);
 */
eni_status_t eni_edf_read_annotations(eni_edf_file_t *edf);
void         eni_edf_close(eni_edf_file_t *edf);

/* Writing */
eni_status_t eni_edf_create(eni_edf_file_t *edf, const char *path,
                             const eni_data_header_t *header);
/* Append exactly one data record.
 *
 * Precondition: num_samples must equal edf->record_samples, the sum of
 * samples_per_record over every channel. EDF stores whole records only, so
 * neither a short nor an oversized call can be written correctly: a short one
 * would leave a record the header says is longer, and an oversized one has no
 * place to put the tail. Both are refused with ENI_ERR_INVALID before any
 * fwrite, leaving the file byte-identical and num_records unchanged. */
eni_status_t eni_edf_write_record(eni_edf_file_t *edf, const double *samples,
                                   int num_samples);
/* Add an annotation (seconds from the start of the file; duration 0 if it has
 * none). It is kept in memory until eni_edf_finalize() writes it. */
eni_status_t eni_edf_write_annotation(eni_edf_file_t *edf, double onset,
                                       double duration, const char *text);
/* Complete the header and close the file.
 *
 * When annotations were added, this also rewrites the file as EDF+ with an
 * extra "EDF Annotations" signal after the caller's channels, so a reader sees
 * one channel more. The caller's patient and recording fields are kept as they
 * are; some EDF+ readers insist on the subfields EDF+ defines for them.
 * Returns ENI_ERR_RUNTIME when there are annotations but no data record to put
 * them in, and ENI_ERR_OVERFLOW when all ENI_DATA_MAX_CHANNELS are in use. The
 * data records are then still complete. */
eni_status_t eni_edf_finalize(eni_edf_file_t *edf);

/* Utility */
double eni_edf_digital_to_physical(const eni_channel_info_t *ch, int16_t digital);
int16_t eni_edf_physical_to_digital(const eni_channel_info_t *ch, double physical);

#ifdef __cplusplus
}
#endif

#endif /* ENI_EDF_H */
