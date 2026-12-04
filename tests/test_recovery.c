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

/* Jitter still varies the delay below the cap, and never lowers it under the
 * un-jittered value. */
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

int main(void)
{
    printf("=== eNI recovery tests ===\n");
    test_delay_never_exceeds_max();
    test_auto_reconnect_bound();
    test_schedule_without_jitter();
    test_jitter_still_applied();
    printf("=== %d tests passed ===\n", passed);
    return 0;
}
