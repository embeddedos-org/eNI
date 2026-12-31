// SPDX-License-Identifier: MIT
// Checks the struct sizes in bindings/rust/src/lib.rs against the C headers.
// The C functions fill these structs in memory that Rust allocates, so a Rust
// struct that is smaller than the C one is written past its end.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eni/config.h"
#include "eni/dsp.h"
#include "eni/event.h"
#include "eni/session.h"

static char source[64 * 1024];

/* Not assert(): the linux-release preset builds with NDEBUG. */
#define CHECK(what) do { \
    if (!(what)) { fprintf(stderr, "line %d: %s\n", __LINE__, #what); exit(1); } \
} while (0)

/* EniEvent and EniTimestamp as lib.rs declares them, and the same in C. The
 * test fails when lib.rs says something else, so the copies stay true. */
static const char *const rust_event[] = {
    "pub struct EniTimestamp {\n"
    "    pub sec: u64,\n"
    "    pub nsec: u32,\n"
    "}\n",
    "pub struct EniEvent {\n"
    "    pub id: u32,\n"
    "    pub version: u32,\n"
    "    pub event_type: EniEventType,\n"
    "    pub timestamp: EniTimestamp,\n"
    "    pub source: [c_char; 64],\n"
    "    pub payload: [u8; 4096],\n"
    "    /// Number of payload bytes in use for a `Raw` event.\n"
    "    pub raw_len: usize,\n"
    "}\n",
};

typedef struct {
    uint32_t         id;
    uint32_t         version;
    eni_event_type_t event_type;
    struct { uint64_t sec; uint32_t nsec; } timestamp;
    char             source[64];
    uint8_t          payload[4096];
    size_t           raw_len;
} rust_event_t;

/* Bytes in the array that field declares in struct name, e.g. [u8; 4096] */
static size_t array_bytes(const char *name, const char *field)
{
    char want[64];
    unsigned bits = 0, count = 0;
    snprintf(want, sizeof(want), "pub struct %s {", name);
    const char *body = strstr(source, want);
    CHECK(body);
    const char *at = strstr(body, field);
    CHECK(at && at < strchr(body, '}'));
    CHECK(sscanf(at + strlen(field), ": [u%u; %u]", &bits, &count) == 2);
    return (size_t)bits / 8 * count;
}

static int at_least(const char *name, size_t rust, size_t c)
{
    printf("%-13s Rust %5zu bytes, C %5zu bytes  %s\n", name, rust, c, rust >= c ? "ok" : "TOO SMALL");
    return rust >= c ? 0 : 1;
}

static int same_offset(const char *field, size_t rust, size_t c)
{
    printf("EniEvent.%-9s Rust %4zu, C %4zu  %s\n", field, rust, c, rust == c ? "ok" : "DIFFERENT");
    return rust == c ? 0 : 1;
}

int main(void)
{
    FILE *fp = fopen(ENI_RUST_LIB, "rb");
    CHECK(fp);
    size_t n = fread(source, 1, sizeof(source) - 1, fp);
    fclose(fp);
    CHECK(n > 0 && n < sizeof(source) - 1);
    /* A Windows checkout may have CRLF line ends */
    size_t kept = 0;
    for (size_t i = 0; i < n; i++)
        if (source[i] != '\r') source[kept++] = source[i];
    source[kept] = '\0';

    int failed = 0;
    failed += at_least("EniSession", array_bytes("EniSession", "_opaque"), sizeof(eni_session_t));
    failed += at_least("EniConfig", array_bytes("EniConfig", "_opaque"), sizeof(eni_config_t));
    failed += at_least("EniDspFftCtx", array_bytes("EniDspFftCtx", "_opaque"), sizeof(eni_dsp_fft_ctx_t));

    /* EniEvent is not opaque, so its fields must also be where C has them. The
     * raw payload is the largest one: the bytes, then their count. */
    for (size_t i = 0; i < sizeof(rust_event) / sizeof(rust_event[0]); i++)
        CHECK(strstr(source, rust_event[i]));
    failed += at_least("EniEvent", sizeof(rust_event_t), sizeof(eni_event_t));
    failed += same_offset("timestamp", offsetof(rust_event_t, timestamp), offsetof(eni_event_t, timestamp));
    failed += same_offset("source", offsetof(rust_event_t, source), offsetof(eni_event_t, source));
    failed += same_offset("payload", offsetof(rust_event_t, payload), offsetof(eni_event_t, payload));
    failed += same_offset("raw_len", offsetof(rust_event_t, raw_len),
                          offsetof(eni_event_t, payload) + offsetof(eni_raw_payload_t, len));

    return failed ? 1 : 0;
}
