// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/**
 * @file test_recovery.c
 * @brief Unit tests for the exponential backoff in eni_recovery_t
 *
 * Jitter comes from rand(), so every property is checked over many seeds.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <assert.h>
#include "eni/recovery.h"

#define SEEDS 2000

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

/* No delay ever goes above max_delay_ms, with or without jitter. */
static void test_delay_never_exceeds_max(void)
{
    const uint32_t bases[] = {1, 10, 100, 250};
    const uint32_t maxes[] = {1, 40, 1000, 6400};
    for (unsigned seed = 1; seed <= SEEDS; seed++) {
        srand(seed);
        for (size_t b = 0; b < sizeof(bases) / sizeof(bases[0]); b++) {
            for (size_t m = 0; m < sizeof(maxes) / sizeof(maxes[0]); m++) {
                eni_recovery_t rec;
                eni_recovery_init(&rec, 12, bases[b], maxes[m]);
                while (eni_recovery_should_retry(&rec)) {
                    uint32_t d = eni_recovery_get_delay_ms(&rec);
                    if (d > maxes[m]) {
                        fprintf(stderr,
                                "seed %u base %u max %u retry %d: delay %u > max\n",
                                seed, bases[b], maxes[m], rec.current_retries, d);
                        assert(d <= maxes[m]);
                    }
                }
            }
        }
    }
    PASS("delay_never_exceeds_max");
}

/* auto-reconnect sets max = 64 x base; the delay stays inside that bound. */
static int fail_connect(void *ctx) { (void)ctx; return ENI_ERR_CONNECT; }

static void test_auto_reconnect_bound(void)
{
    for (unsigned seed = 1; seed <= SEEDS; seed++) {
        srand(seed);
        eni_auto_reconnect_t ar;
        eni_auto_reconnect_init(&ar, (eni_connect_func_t)fail_connect, NULL, 10, 2);
        while (eni_recovery_should_retry(&ar.recovery))
            assert(eni_recovery_get_delay_ms(&ar.recovery) <= 2u * 64u);
    }
    PASS("auto_reconnect_bound");
}

/* auto-reconnect's 64 x base cap must not wrap in uint32_t. With base
 * 2^26 ms the product is exactly 2^32, which wrapped to a cap of 0 and
 * turned every backoff delay into 0 ms. */
static void test_auto_reconnect_cap_does_not_wrap(void)
{
    const uint32_t bases[] = {67108864u /* 2^26 */, 100000000u};
    for (size_t b = 0; b < sizeof(bases) / sizeof(bases[0]); b++) {
        eni_auto_reconnect_t ar;
        eni_auto_reconnect_init(&ar, (eni_connect_func_t)fail_connect, NULL, 10, bases[b]);
        assert(ar.recovery.max_delay_ms == UINT32_MAX);
        for (unsigned seed = 1; seed <= 200; seed++) {
            srand(seed);
            eni_recovery_reset(&ar.recovery);
            while (eni_recovery_should_retry(&ar.recovery))
                assert(eni_recovery_get_delay_ms(&ar.recovery) >= bases[b] - bases[b] / 4);
        }
    }
    PASS("auto_reconnect_cap_does_not_wrap");
}

/* Without jitter the schedule is exactly base, 2*base, 4*base ... capped at max. */
static void test_schedule_without_jitter(void)
{
    eni_recovery_t rec;
    eni_recovery_init(&rec, 8, 10, 100);
    rec.jitter = false;
    const uint32_t want[] = {10, 20, 40, 80, 100, 100, 100, 100};
    for (int i = 0; i < 8; i++) {
        assert(eni_recovery_should_retry(&rec));
        assert(eni_recovery_get_delay_ms(&rec) == want[i]);
    }
    assert(!eni_recovery_should_retry(&rec));
    PASS("schedule_without_jitter");
}

/* Below the cap, jitter still varies the delay and never lowers it under the
 * un-jittered value. (At the cap it moves the other way; see
 * test_jitter_disperses_at_cap.) */
static void test_jitter_still_applied(void)
{
    int varied = 0;
    for (unsigned seed = 1; seed <= SEEDS; seed++) {
        srand(seed);
        eni_recovery_t rec;
        eni_recovery_init(&rec, 1, 100, 10000);
        assert(eni_recovery_should_retry(&rec));
        uint32_t d = eni_recovery_get_delay_ms(&rec);
        assert(d >= 100 && d <= 125);
        if (d != 100) varied = 1;
    }
    assert(varied);
    PASS("jitter_still_applied");
}

/* At the cap the delay must still vary. Clamping an added jitter back down to
 * max_delay_ms gave every caller exactly max_delay_ms, so during a prolonged
 * outage every client retried in lockstep -- the thundering herd jitter is
 * there to break up. */
static void test_jitter_disperses_at_cap(void)
{
    const uint32_t max_ms = 100;
    uint32_t first = 0;
    int varied = 0;
    for (unsigned seed = 1; seed <= SEEDS; seed++) {
        srand(seed);
        eni_recovery_t rec;
        eni_recovery_init(&rec, 12, 10, max_ms);
        /* Retry 5 onwards is at the cap: 10, 20, 40, 80, then 160 -> 100. */
        for (int i = 0; i < 6; i++)
            assert(eni_recovery_should_retry(&rec));
        uint32_t d = eni_recovery_get_delay_ms(&rec);
        assert(d <= max_ms);
        /* Still a backoff, not a collapse: within 25% of the cap. */
        assert(d >= max_ms - max_ms / 4);
        if (seed == 1) first = d;
        else if (d != first) varied = 1;
    }
    assert(varied);
    PASS("jitter_disperses_at_cap");
}

/* Delays near UINT32_MAX must not wrap. The doubling and the jitter addition
 * were both done in uint32_t, and a wrapped value lands below the cap, so the
 * clamp did not catch it and a long backoff became a very short one. */
static void test_large_delays_do_not_wrap(void)
{
    for (unsigned seed = 1; seed <= 200; seed++) {
        srand(seed);

        /* Cap at the top of the range: jitter must not push the delay over. */
        eni_recovery_t rec;
        eni_recovery_init(&rec, 4, UINT32_MAX, UINT32_MAX);
        while (eni_recovery_should_retry(&rec)) {
            uint32_t d = eni_recovery_get_delay_ms(&rec);
            assert(d <= UINT32_MAX);
            assert(d >= UINT32_MAX - UINT32_MAX / 4);
        }

        /* Doubling past UINT32_MAX/2: the delay may never fall below base. */
        eni_recovery_t big;
        eni_recovery_init(&big, 4, 3000000000u, UINT32_MAX);
        while (eni_recovery_should_retry(&big)) {
            uint32_t d = eni_recovery_get_delay_ms(&big);
            assert(d <= UINT32_MAX);
            assert(d >= 3000000000u - 3000000000u / 4);
        }
    }
    PASS("large_delays_do_not_wrap");
}

/* NULL is rejected by every entry point without touching memory. */
static void test_null_guards(void)
{
    eni_recovery_init(NULL, 3, 10, 100);
    assert(!eni_recovery_should_retry(NULL));
    assert(eni_recovery_get_delay_ms(NULL) == 0);
    eni_recovery_reset(NULL);
    eni_auto_reconnect_init(NULL, (eni_connect_func_t)fail_connect, NULL, 3, 10);
    assert(eni_auto_reconnect_attempt(NULL) == ENI_ERR_INVALID);
    PASS("null_guards");
}

/* init stores the limits, starts at retry 0 with the base delay, jitter on. */
static void test_init_fields(void)
{
    eni_recovery_t rec;
    eni_recovery_init(&rec, 5, 30, 900);
    assert(rec.max_retries == 5);
    assert(rec.base_delay_ms == 30);
    assert(rec.max_delay_ms == 900);
    assert(rec.current_retries == 0);
    assert(rec.current_delay_ms == 30);
    assert(eni_recovery_get_delay_ms(&rec) == 30);
    assert(rec.jitter);
    PASS("init_fields");
}

/* should_retry grants exactly max_retries attempts; 0 or a negative limit
 * grants none. */
static void test_retry_count_boundaries(void)
{
    const int limits[] = {-1, 0, 1, 7};
    for (size_t i = 0; i < sizeof(limits) / sizeof(limits[0]); i++) {
        eni_recovery_t rec;
        eni_recovery_init(&rec, limits[i], 10, 100);
        rec.jitter = false;
        int granted = 0;
        while (eni_recovery_should_retry(&rec)) {
            granted++;
            assert(rec.current_retries == granted);
            assert(granted <= 7);
        }
        assert(granted == (limits[i] > 0 ? limits[i] : 0));
        /* Once exhausted it stays exhausted. */
        assert(!eni_recovery_should_retry(&rec));
        assert(rec.current_retries == granted);
    }
    PASS("retry_count_boundaries");
}

/* A zero base delay stays zero; jitter is not added to a zero delay. */
static void test_zero_base_delay(void)
{
    for (unsigned seed = 1; seed <= 50; seed++) {
        srand(seed);
        eni_recovery_t rec;
        eni_recovery_init(&rec, 6, 0, 1000);
        while (eni_recovery_should_retry(&rec))
            assert(eni_recovery_get_delay_ms(&rec) == 0);
    }
    PASS("zero_base_delay");
}

/* reset returns to retry 0 and the base delay, and the full number of
 * retries is available again with the same schedule. */
static void test_reset_restarts_schedule(void)
{
    eni_recovery_t rec;
    eni_recovery_init(&rec, 3, 10, 1000);
    rec.jitter = false;
    while (eni_recovery_should_retry(&rec)) {}
    assert(eni_recovery_get_delay_ms(&rec) == 40);

    eni_recovery_reset(&rec);
    assert(rec.current_retries == 0);
    assert(eni_recovery_get_delay_ms(&rec) == 10);
    assert(rec.max_retries == 3 && rec.max_delay_ms == 1000);

    const uint32_t want[] = {10, 20, 40};
    for (int i = 0; i < 3; i++) {
        assert(eni_recovery_should_retry(&rec));
        assert(eni_recovery_get_delay_ms(&rec) == want[i]);
    }
    assert(!eni_recovery_should_retry(&rec));
    PASS("reset_restarts_schedule");
}

/* A connect function that fails until its counter reaches ok_on. */
typedef struct {
    int calls;
    int ok_on;      /* 1-based call that succeeds; 0 = never */
} connect_ctx_t;

static eni_status_t counting_connect(void *ctx)
{
    connect_ctx_t *c = (connect_ctx_t *)ctx;
    c->calls++;
    return (c->ok_on > 0 && c->calls == c->ok_on) ? ENI_OK : ENI_ERR_CONNECT;
}

/* auto_reconnect_init wires the callback and context, starts disconnected,
 * and sets the cap to 64 x base. */
static void test_auto_reconnect_init_fields(void)
{
    connect_ctx_t c = {0, 0};
    eni_auto_reconnect_t ar;
    ar.connected = true;
    eni_auto_reconnect_init(&ar, counting_connect, &c, 4, 5);
    assert(ar.connect_fn == counting_connect);
    assert(ar.connect_ctx == &c);
    assert(!ar.connected);
    assert(ar.recovery.max_retries == 4);
    assert(ar.recovery.base_delay_ms == 5);
    assert(ar.recovery.max_delay_ms == 5u * 64u);
    assert(ar.recovery.current_retries == 0);
    assert(ar.recovery.jitter);
    assert(c.calls == 0);
    PASS("auto_reconnect_init_fields");
}

/* attempt without a connect function is rejected before any retry is used. */
static void test_auto_reconnect_null_fn(void)
{
    eni_auto_reconnect_t ar;
    eni_auto_reconnect_init(&ar, NULL, NULL, 3, 0);
    assert(eni_auto_reconnect_attempt(&ar) == ENI_ERR_INVALID);
    assert(ar.recovery.current_retries == 0);
    assert(!ar.connected);
    PASS("auto_reconnect_null_fn");
}

/* Success on the third call: OK, connected, the context reached the
 * callback, and the backoff is reset for the next outage. Base delay 0
 * keeps the test from sleeping. */
static void test_auto_reconnect_succeeds_after_failures(void)
{
    connect_ctx_t c = {0, 3};
    eni_auto_reconnect_t ar;
    eni_auto_reconnect_init(&ar, counting_connect, &c, 5, 0);
    assert(eni_auto_reconnect_attempt(&ar) == ENI_OK);
    assert(c.calls == 3);
    assert(ar.connected);
    assert(ar.recovery.current_retries == 0);
    assert(eni_recovery_get_delay_ms(&ar.recovery) == 0);

    /* The reset gives the next outage the full budget again. */
    c.calls = 0;
    c.ok_on = 5;
    assert(eni_auto_reconnect_attempt(&ar) == ENI_OK);
    assert(c.calls == 5);
    PASS("auto_reconnect_succeeds_after_failures");
}

/* Success on the first call: one call, connected, no retries left in use. */
static void test_auto_reconnect_first_call_succeeds(void)
{
    connect_ctx_t c = {0, 1};
    eni_auto_reconnect_t ar;
    eni_auto_reconnect_init(&ar, counting_connect, &c, 4, 0);
    assert(eni_auto_reconnect_attempt(&ar) == ENI_OK);
    assert(c.calls == 1);
    assert(ar.connected);
    assert(ar.recovery.current_retries == 0);
    PASS("auto_reconnect_first_call_succeeds");
}

/* Success on the very last allowed attempt still counts. */
static void test_auto_reconnect_success_on_last_retry(void)
{
    connect_ctx_t c = {0, 4};
    eni_auto_reconnect_t ar;
    eni_auto_reconnect_init(&ar, counting_connect, &c, 4, 0);
    assert(eni_auto_reconnect_attempt(&ar) == ENI_OK);
    assert(c.calls == 4);
    assert(ar.connected);
    PASS("auto_reconnect_success_on_last_retry");
}

/* Every attempt fails: ENI_ERR_CONNECT after exactly max_retries calls, and
 * no retries are left. With max_retries 0 the callback is never called. */
static void test_auto_reconnect_exhausted(void)
{
    connect_ctx_t c = {0, 0};
    eni_auto_reconnect_t ar;
    eni_auto_reconnect_init(&ar, counting_connect, &c, 3, 0);
    assert(eni_auto_reconnect_attempt(&ar) == ENI_ERR_CONNECT);
    assert(c.calls == 3);
    assert(ar.recovery.current_retries == 3);
    assert(!eni_recovery_should_retry(&ar.recovery));

    connect_ctx_t z = {0, 1};
    eni_auto_reconnect_t none;
    eni_auto_reconnect_init(&none, counting_connect, &z, 0, 0);
    assert(eni_auto_reconnect_attempt(&none) == ENI_ERR_CONNECT);
    assert(z.calls == 0);
    assert(!none.connected);
    PASS("auto_reconnect_exhausted");
}

int main(void)
{
    printf("=== eNI recovery tests ===\n");
    test_delay_never_exceeds_max();
    test_auto_reconnect_bound();
    test_auto_reconnect_cap_does_not_wrap();
    test_schedule_without_jitter();
    test_jitter_still_applied();
    test_jitter_disperses_at_cap();
    test_large_delays_do_not_wrap();
    test_null_guards();
    test_init_fields();
    test_retry_count_boundaries();
    test_zero_base_delay();
    test_reset_restarts_schedule();
    test_auto_reconnect_init_fields();
    test_auto_reconnect_null_fn();
    test_auto_reconnect_succeeds_after_failures();
    test_auto_reconnect_first_call_succeeds();
    test_auto_reconnect_success_on_last_retry();
    test_auto_reconnect_exhausted();
    printf("=== %d tests passed ===\n", passed);
    return 0;
}
