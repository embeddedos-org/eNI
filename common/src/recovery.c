// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include "eni/recovery.h"
#include "eni/log.h"
#include <stdint.h>
#include <stdlib.h>

void eni_recovery_init(eni_recovery_t *rec, int max_retries,
                        uint32_t base_delay_ms, uint32_t max_delay_ms)
{
    if (!rec) return;
    rec->max_retries    = max_retries;
    rec->base_delay_ms  = base_delay_ms;
    rec->max_delay_ms   = max_delay_ms;
    rec->current_retries = 0;
    rec->current_delay_ms = base_delay_ms;
    rec->jitter = true;

    /* rand() gives the same numbers in every process unless the program calls
     * srand(), so on its own it would keep the clients in lockstep. Shift it
     * by a value that depends on when and where this one was started. */
    eni_timestamp_t now = eni_timestamp_now();
    rec->jitter_offset = (now.nsec ^ (uint32_t)now.sec ^ (uint32_t)(uintptr_t)rec) * 2654435761u;
}

bool eni_recovery_should_retry(eni_recovery_t *rec)
{
    if (!rec) return false;
    if (rec->current_retries >= rec->max_retries) return false;

    rec->current_retries++;

    /* Exponential backoff.
     *
     * Doubled in 64-bit. The loop runs while the delay is below the cap, so
     * in uint32_t a delay above UINT32_MAX/2 wrapped to a small number that
     * was then below the cap and kept: a long backoff silently became a
     * shorter one than the base delay.
     */
    uint64_t delay = rec->base_delay_ms;
    for (int i = 1; i < rec->current_retries && delay < rec->max_delay_ms; i++)
        delay *= 2;

    if (delay > rec->max_delay_ms)
        delay = rec->max_delay_ms;

    /* Jitter, up to 25% of the delay, and never past max_delay_ms.
     *
     * Below the cap it is added, as it always was. At the cap there is no
     * room above it, and adding jitter only to clamp it back would hand
     * max_delay_ms to every caller: during a long outage every client would
     * retry in lockstep, which is the thundering herd jitter exists to break
     * up. So at the cap the same bounded jitter is subtracted instead. The
     * delay stays within the bound either way, and callers stay spread out.
     *
     * The addition is 64-bit because delay + delay/4 overflows uint32_t for a
     * cap above ~3.4e9 ms; the wrapped sum is below the cap, so clamping
     * would not catch it and the caller would get a very short delay.
     *
     * The modulus is taken on uint64_t and bounded by RAND_MAX + 1, so a
     * spread larger than INT_MAX is no longer cast to int.
     */
    if (rec->jitter && delay > 0) {
        uint64_t spread = delay / 4 + 1;
        if (spread > (uint64_t)RAND_MAX + 1)
            spread = (uint64_t)RAND_MAX + 1;
        uint64_t jitter = ((uint64_t)rand() + rec->jitter_offset) % spread;

        if (delay >= rec->max_delay_ms) {
            delay -= jitter;            /* jitter <= delay/4, so no underflow */
        } else {
            delay += jitter;
            if (delay > rec->max_delay_ms)
                delay = rec->max_delay_ms;
        }
    }

    rec->current_delay_ms = (uint32_t)delay;

    return true;
}

uint32_t eni_recovery_get_delay_ms(const eni_recovery_t *rec)
{
    return rec ? rec->current_delay_ms : 0;
}

void eni_recovery_reset(eni_recovery_t *rec)
{
    if (!rec) return;
    rec->current_retries = 0;
    rec->current_delay_ms = rec->base_delay_ms;
}

void eni_auto_reconnect_init(eni_auto_reconnect_t *ar,
                              eni_connect_func_t fn, void *ctx,
                              int max_retries, uint32_t base_delay_ms)
{
    if (!ar) return;
    /* 64 x base in 64-bit, capped at UINT32_MAX: in uint32_t a base of
     * 2^26 ms or more wrapped, and a cap of 2^32 became 0, which clamped
     * every backoff delay to 0 ms. */
    uint64_t max_delay = (uint64_t)base_delay_ms * 64;
    if (max_delay > UINT32_MAX)
        max_delay = UINT32_MAX;
    eni_recovery_init(&ar->recovery, max_retries, base_delay_ms, (uint32_t)max_delay);
    ar->connect_fn  = fn;
    ar->connect_ctx = ctx;
    ar->connected   = false;
}

eni_status_t eni_auto_reconnect_attempt(eni_auto_reconnect_t *ar)
{
    if (!ar || !ar->connect_fn) return ENI_ERR_INVALID;

    while (eni_recovery_should_retry(&ar->recovery)) {
        ENI_LOG_INFO("recovery", "reconnect attempt %d/%d (delay=%u ms)",
                     ar->recovery.current_retries, ar->recovery.max_retries,
                     ar->recovery.current_delay_ms);

        eni_platform_sleep_ms(eni_recovery_get_delay_ms(&ar->recovery));

        eni_status_t rc = ar->connect_fn(ar->connect_ctx);
        if (rc == ENI_OK) {
            ar->connected = true;
            eni_recovery_reset(&ar->recovery);
            ENI_LOG_INFO("recovery", "reconnected successfully");
            return ENI_OK;
        }
    }

    ENI_LOG_ERROR("recovery", "all reconnect attempts exhausted");
    return ENI_ERR_CONNECT;
}
