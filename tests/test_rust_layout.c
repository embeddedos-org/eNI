// SPDX-License-Identifier: MIT
// Checks the struct sizes in bindings/rust/src/lib.rs against the C headers.
// The C functions fill these structs in memory that Rust allocates, so a Rust
// struct that is smaller than the C one is written past its end.

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "eni/config.h"
#include "eni/dsp.h"
#include "eni/event.h"
#include "eni/session.h"

static char source[64 * 1024];

/* Bytes in the array that field declares in struct name, e.g. [u8; 4096] */
static size_t array_bytes(const char *name, const char *field)
{
    char want[64];
    unsigned bits = 0, count = 0;
    snprintf(want, sizeof(want), "pub struct %s {", name);
    const char *body = strstr(source, want);
    assert(body);
    const char *at = strstr(body, field);
    assert(at && at < strchr(body, '}'));
    assert(sscanf(at + strlen(field), ": [u%u; %u]", &bits, &count) == 2);
    return (size_t)bits / 8 * count;
}

static int at_least(const char *name, size_t rust, size_t c)
{
    printf("%-13s Rust %5zu bytes, C %5zu bytes  %s\n", name, rust, c, rust >= c ? "ok" : "TOO SMALL");
    return rust >= c ? 0 : 1;
}

int main(void)
{
    FILE *fp = fopen(ENI_RUST_LIB, "rb");
    assert(fp);
    size_t n = fread(source, 1, sizeof(source) - 1, fp);
    fclose(fp);
    assert(n > 0 && n < sizeof(source) - 1);

    int failed = 0;
    failed += at_least("EniSession", array_bytes("EniSession", "_opaque"), sizeof(eni_session_t));
    failed += at_least("EniConfig", array_bytes("EniConfig", "_opaque"), sizeof(eni_config_t));
    failed += at_least("EniDspFftCtx", array_bytes("EniDspFftCtx", "_opaque"), sizeof(eni_dsp_fft_ctx_t));

    /* EniEvent is not opaque. Its largest payload is the raw one: the bytes,
     * then their count. */
    const eni_event_t *ev = NULL;
    const char *event = strstr(source, "pub struct EniEvent {");
    assert(event);
    const char *len = strstr(event, "pub raw_len: usize,");
    size_t rust = array_bytes("EniEvent", "pub payload");
    assert(offsetof(eni_raw_payload_t, len) == sizeof(ev->payload.raw.data));
    if (len && len < strchr(event, '}')) rust += sizeof(size_t);
    failed += at_least("EniEvent", offsetof(eni_event_t, payload) + rust, sizeof(eni_event_t));

    return failed ? 1 : 0;
}
