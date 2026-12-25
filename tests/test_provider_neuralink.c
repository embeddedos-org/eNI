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

static int g_intent_calls = 0;
static void count_intent(const char *intent, float confidence, void *ctx) {
    (void)intent; (void)confidence; (void)ctx;
    g_intent_calls++;
}

/* decode_intent must reject a packet whose channel_count it cannot use:
 * 0 channels has no energy to classify (0/0 = NaN), and more than
 * ENI_NEURALINK_PACKET_SIZE would read past channel_data[]. */
static void test_decode_intent_rejects_bad_channel_count(void) {
    eni_nl_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.on_intent = count_intent;
    assert(eni_neuralink_init(&cfg) == 0);

    eni_nl_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    char intent[32] = "unset";
    float conf = -1.0f;
    g_intent_calls = 0;

    pkt.channel_count = 0;
    int rc = eni_neuralink_decode_intent(&pkt, intent, sizeof(intent), &conf);
    printf("  channel_count=0 -> rc=%d intent=%s conf=%.2f callbacks=%d\n",
           rc, intent, conf, g_intent_calls);
    fflush(stdout);
    assert(rc == -1);
    assert(g_intent_calls == 0);

    pkt.channel_count = ENI_NEURALINK_PACKET_SIZE + 1;
    rc = eni_neuralink_decode_intent(&pkt, intent, sizeof(intent), &conf);
    assert(rc == -1);
    assert(g_intent_calls == 0);

    /* A full, valid packet still decodes. */
    pkt.channel_count = ENI_NEURALINK_PACKET_SIZE;
    assert(eni_neuralink_decode_intent(&pkt, intent, sizeof(intent), &conf) == 0);
    assert(strcmp(intent, "idle") == 0);

    eni_neuralink_deinit();
    PASS("decode_intent_rejects_bad_channel_count");
}

int main(void) {
    printf("=== eni Neuralink Provider (real) Tests ===\n");
    test_decode_intent_rejects_bad_channel_count();
    printf("\n%d tests passed\n", passed);
    return 0;
}
