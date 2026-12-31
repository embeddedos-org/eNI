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

/* Two clients that see the same rand() sequence, as two processes do when
 * neither calls srand(), must not wait for the same times. */
static void test_jitter_differs_with_equal_rand(void)
{
    eni_recovery_t rec[2];
    uint32_t delay[2][8];
    for (int c = 0; c < 2; c++) {
        srand(1);
        eni_recovery_init(&rec[c], 8, 10000, 10000000);
        for (int i = 0; i < 8; i++) {
            assert(eni_recovery_should_retry(&rec[c]));
            delay[c][i] = eni_recovery_get_delay_ms(&rec[c]);
        }
    }
    int same = 0;
    for (int i = 0; i < 8; i++) same += delay[0][i] == delay[1][i];
    assert(same < 8);
    PASS("jitter_differs_with_equal_rand");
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

int main(void)
{
    printf("=== eNI recovery tests ===\n");
    test_delay_never_exceeds_max();
    test_auto_reconnect_bound();
    test_auto_reconnect_cap_does_not_wrap();
    test_schedule_without_jitter();
    test_jitter_still_applied();
    test_jitter_disperses_at_cap();
    test_jitter_differs_with_equal_rand();
    test_large_delays_do_not_wrap();
    printf("=== %d tests passed ===\n", passed);
    return 0;
}
