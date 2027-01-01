// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// BDF+ (BioSemi Data Format) reader/writer — 24-bit variant of EDF+

#ifndef ENI_BDF_H
#define ENI_BDF_H

#include "eni/data_format.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    eni_data_header_t header;
    FILE             *fp;
    bool              writing;
    int64_t           data_offset;
    int               record_size;    /* bytes per data record */
    int               record_samples; /* samples per data record, summed over
                                       * every channel */
} eni_bdf_file_t;

eni_status_t eni_bdf_open(eni_bdf_file_t *bdf, const char *path);
eni_status_t eni_bdf_read_record(eni_bdf_file_t *bdf, int64_t record_idx,
                                  double *samples, int max_samples);
void         eni_bdf_close(eni_bdf_file_t *bdf);

/* Returns ENI_ERR_INVALID, and creates no file, unless every channel has
 * physical_min != physical_max, digital_min < digital_max within 24 bits, and
 * samples_per_record > 0. eni_data_header_init() sets none of them. */
eni_status_t eni_bdf_create(eni_bdf_file_t *bdf, const char *path,
                             const eni_data_header_t *header);
/* Append exactly one data record.
 *
 * Precondition: num_samples must equal bdf->record_samples, the sum of
 * samples_per_record over every channel. BDF stores whole records only, so
 * neither a short nor an oversized call can be written correctly: a short one
 * would leave a record the header says is longer, and an oversized one has no
 * place to put the tail. Both are refused with ENI_ERR_INVALID before any
 * fwrite, leaving the file byte-identical and num_records unchanged. */
eni_status_t eni_bdf_write_record(eni_bdf_file_t *bdf, const double *samples,
                                   int num_samples);
eni_status_t eni_bdf_finalize(eni_bdf_file_t *bdf);

double  eni_bdf_digital_to_physical(const eni_channel_info_t *ch, int32_t digital);
int32_t eni_bdf_physical_to_digital(const eni_channel_info_t *ch, double physical);

#ifdef __cplusplus
}
#endif

#endif /* ENI_BDF_H */
