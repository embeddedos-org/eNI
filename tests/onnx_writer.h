// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Minimal protobuf writer for building ONNX models in tests.
 *
 * A field is a tag, (field << 3) | wire_type, followed by a varint (wire type
 * 0) or by a varint length and that many bytes (wire type 2).
 */
#ifndef ENI_TEST_ONNX_WRITER_H
#define ENI_TEST_ONNX_WRITER_H

#include <stdint.h>
#include <string.h>

typedef struct {
    uint8_t  data[8192];
    uint32_t len;
} pb_msg_t;

static inline void pb_varint(pb_msg_t *m, uint64_t v)
{
    while (v >= 0x80) {
        m->data[m->len++] = (uint8_t)(v | 0x80);
        v >>= 7;
    }
    m->data[m->len++] = (uint8_t)v;
}

static inline void pb_int(pb_msg_t *m, uint32_t field, uint64_t v)
{
    pb_varint(m, (uint64_t)field << 3);
    pb_varint(m, v);
}

static inline void pb_bytes(pb_msg_t *m, uint32_t field, const void *data, uint32_t len)
{
    pb_varint(m, ((uint64_t)field << 3) | 2);
    pb_varint(m, len);
    memcpy(m->data + m->len, data, len);
    m->len += len;
}

static inline void pb_str(pb_msg_t *m, uint32_t field, const char *s)
{
    pb_bytes(m, field, s, (uint32_t)strlen(s));
}

static inline void pb_sub(pb_msg_t *m, uint32_t field, const pb_msg_t *sub)
{
    pb_bytes(m, field, sub->data, sub->len);
}

#endif /* ENI_TEST_ONNX_WRITER_H */
