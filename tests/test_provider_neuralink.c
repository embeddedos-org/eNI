// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Tests for the real Neuralink provider in providers/neuralink/neuralink.c.
// (test_neuralink.c exercises local stub implementations, not this file.)
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "neuralink.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

/* A calibration long enough that sample_rate * duration_ms exceeds
 * UINT32_MAX must still read sample_rate * duration_ms / 1000 packets. */
static void test_calibrate_long_duration_sample_count(void) {
    eni_nl_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.channels = 1;
    cfg.sample_rate = 30000;
    assert(eni_neuralink_init(&cfg) == 0);
    assert(eni_neuralink_connect("NL-CAL") == 0);

    eni_nl_status_t before, after;
    assert(eni_neuralink_get_status(&before) == 0);
    /* 150 s at 30 kHz = 4,500,000 samples; 30000 * 150000 = 4.5e9 > 2^32. */
    assert(eni_neuralink_calibrate(150000) == 0);
    assert(eni_neuralink_get_status(&after) == 0);

    unsigned long long read = (unsigned long long)
        (after.packets_received - before.packets_received);
    printf("  calibrate(150000 ms) read %llu packets (expected 4500000)\n", read);
    fflush(stdout);
    assert(read == 4500000ULL);

    eni_neuralink_deinit();
    PASS("calibrate_long_duration_sample_count");
}

int main(void) {
    printf("=== eni Neuralink Provider (real) Tests ===\n");
    test_calibrate_long_duration_sample_count();
    printf("\n%d tests passed\n", passed);
    return 0;
}
