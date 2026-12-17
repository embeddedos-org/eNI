// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Tests against the real providers/neuralink/neuralink.c. test_neuralink.c
// defines its own copy of the whole eni_neuralink_* API inline; those
// definitions take precedence at link time, so it never exercises this
// provider. These tests do.
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include "neuralink.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

#define CHANNELS   4u
#define RATE_HZ    1000u
#define CAL_MS     100u                         /* 100 packets at 1 kHz */
#define CAL_PKTS   (RATE_HZ * CAL_MS / 1000u)
#define TOTAL_PKTS (2u * CAL_PKTS + 1u)

/* Per-packet values the provider emits through on_packet. */
static float  g_seen[TOTAL_PKTS][CHANNELS];
static size_t g_seen_n;

static void record_packet(const eni_nl_packet_t *pkt, void *ctx) {
    (void)ctx;
    if (g_seen_n >= TOTAL_PKTS) return;
    for (uint32_t ch = 0; ch < CHANNELS; ch++)
        g_seen[g_seen_n][ch] = pkt->channel_data[ch];
    g_seen_n++;
}

static void start(uint32_t sample_rate, void (*on_packet)(const eni_nl_packet_t *, void *)) {
    eni_nl_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.channels = CHANNELS;
    cfg.sample_rate = sample_rate;
    cfg.on_packet = on_packet;
    assert(eni_neuralink_init(&cfg) == 0);
    assert(eni_neuralink_connect("neuralink-sim-test") == 0);
}

/* Calibrating while already calibrated must average the raw signal. It used
 * to subtract the partially summed baseline from every sample it collected,
 * leaving a baseline near raw[last] / N instead of the mean. */
static void test_nl_recalibrate_uses_raw_samples(void) {
    /* Reference: the uncalibrated signal for packet indices 0..TOTAL_PKTS-1. */
    static float ref[TOTAL_PKTS][CHANNELS];
    start(RATE_HZ, NULL);
    for (uint32_t i = 0; i < TOTAL_PKTS; i++) {
        eni_nl_packet_t pkt;
        assert(eni_neuralink_read_packet(&pkt) == 0);
        for (uint32_t ch = 0; ch < CHANNELS; ch++) ref[i][ch] = pkt.channel_data[ch];
    }
    eni_neuralink_deinit();

    /* Same indices: calibrate, calibrate again, then read one packet. */
    g_seen_n = 0;
    start(RATE_HZ, record_packet);
    assert(eni_neuralink_calibrate(CAL_MS) == 0);
    assert(eni_neuralink_calibrate(CAL_MS) == 0);
    eni_nl_packet_t after;
    assert(eni_neuralink_read_packet(&after) == 0);
    eni_neuralink_deinit();
    assert(g_seen_n == TOTAL_PKTS);

    /* Every packet consumed by either calibration is the raw signal. */
    for (uint32_t i = 0; i < 2u * CAL_PKTS; i++)
        for (uint32_t ch = 0; ch < CHANNELS; ch++)
            assert(fabsf(g_seen[i][ch] - ref[i][ch]) < 1e-4f);

    /* The packet after calibration has the second window's mean removed. */
    for (uint32_t ch = 0; ch < CHANNELS; ch++) {
        double mean = 0.0;
        for (uint32_t i = CAL_PKTS; i < 2u * CAL_PKTS; i++) mean += (double)ref[i][ch];
        mean /= CAL_PKTS;
        float expected = ref[TOTAL_PKTS - 1][ch] - (float)mean;
        assert(fabsf(after.channel_data[ch] - expected) < 1e-3f);
    }
    PASS("nl_recalibrate_uses_raw_samples");
}

/* 30 kHz has a non-integer period (33.33 us). Truncating it to 33 us made
 * packet 30000 claim 990000 us instead of exactly one second. */
static void test_nl_timestamp_no_period_truncation(void) {
    start(ENI_NEURALINK_SAMPLE_RATE, NULL);
    eni_nl_packet_t pkt;
    for (uint32_t i = 0; i <= ENI_NEURALINK_SAMPLE_RATE; i++)
        assert(eni_neuralink_read_packet(&pkt) == 0);
    assert(pkt.sample_index == ENI_NEURALINK_SAMPLE_RATE);
    assert(pkt.timestamp_us == 1000000ULL);
    eni_neuralink_deinit();
    PASS("nl_timestamp_no_period_truncation");
}

/* poll() must deliver the packet's samples. It used to return an empty
 * RAW event, so every downstream consumer saw silence. */
static void test_nl_poll_carries_samples(void) {
    static float ref[CHANNELS];
    start(RATE_HZ, NULL);
    eni_nl_packet_t pkt;
    assert(eni_neuralink_read_packet(&pkt) == 0);
    memcpy(ref, pkt.channel_data, sizeof(ref));
    eni_neuralink_deinit();

    start(RATE_HZ, NULL);
    const eni_provider_ops_t *ops = eni_neuralink_get_provider();
    assert(ops != NULL && ops->poll != NULL);
    eni_event_t ev;
    assert(ops->poll(NULL, &ev) == ENI_OK);
    assert(ev.type == ENI_EVENT_RAW);
    assert(ev.payload.raw.len == CHANNELS * sizeof(float));
    float got[CHANNELS];
    memcpy(got, ev.payload.raw.data, sizeof(got));
    for (uint32_t ch = 0; ch < CHANNELS; ch++)
        assert(fabsf(got[ch] - ref[ch]) < 1e-6f);
    eni_neuralink_deinit();
    PASS("nl_poll_carries_samples");
}

int main(void) {
    printf("=== ENI Neuralink Provider Tests (real provider) ===\n");
    test_nl_recalibrate_uses_raw_samples();
    test_nl_timestamp_no_period_truncation();
    test_nl_poll_carries_samples();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
