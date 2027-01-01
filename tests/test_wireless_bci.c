// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// providers/wireless: which packets poll() accepts.
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "wireless_bci.h"

#define CHANNELS 4
#define FULL_LEN (2 + 3 * CHANNELS + 1) /* seq, status, 24-bit samples, checksum */

static eni_wbci_t g_bci;

/* Queue one packet of len bytes with a valid checksum; every sample is 1. */
static void queue_packet(uint32_t len)
{
    eni_wbci_raw_pkt_t *pkt = &g_bci.rx_ring[g_bci.rx_head];
    memset(pkt, 0, sizeof(*pkt));
    for (uint32_t ch = 0; ch < CHANNELS; ch++) pkt->raw[2 + 3 * ch + 2] = 1;
    pkt->len = len;
    if (len > 0) {
        uint8_t sum = 0;
        for (uint32_t i = 0; i + 1 < len; i++) sum = (uint8_t)(sum + pkt->raw[i]);
        pkt->raw[len - 1] = (uint8_t)~sum;
    }
    g_bci.rx_head = (g_bci.rx_head + 1) % ENI_WBCI_RX_RING_SIZE;
    g_bci.rx_count++;
}

int main(void)
{
    eni_wbci_config_t cfg;
    float samples[CHANNELS];
    uint32_t n = 0;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_channels = CHANNELS;
    assert(eni_wbci_init(&g_bci, &cfg) == ENI_WBCI_OK);
    assert(eni_wbci_connect(&g_bci) == ENI_WBCI_OK);

    queue_packet(FULL_LEN);
    assert(eni_wbci_poll(&g_bci, samples, &n, NULL) == ENI_WBCI_OK);
    assert(n == CHANNELS);
    for (int ch = 0; ch < CHANNELS; ch++)
        assert(samples[ch] == 187.5f / 8388607.0f);

    /* Too short for the configured channels: an error, not samples. */
    const uint32_t bad[] = { 0, 1, 2, 8, FULL_LEN - 1 };
    for (uint32_t i = 0; i < 5; i++) {
        queue_packet(bad[i]);
        assert(eni_wbci_poll(&g_bci, samples, &n, NULL) == ENI_WBCI_ERR_IO);
        assert(g_bci.pkts_dropped == i + 1);
        assert(g_bci.rx_count == 0);
    }
    assert(g_bci.pkts_received == 1);
    assert(g_bci.crc_errors == 0);

    /* A wrong checksum is still counted as such. */
    queue_packet(FULL_LEN);
    g_bci.rx_ring[g_bci.rx_tail].raw[3] ^= 0x40;
    assert(eni_wbci_poll(&g_bci, samples, &n, NULL) == ENI_WBCI_ERR_IO);
    assert(g_bci.crc_errors == 1);

    eni_wbci_deinit(&g_bci);
    printf("[PASS] wireless_bci\n");
    return 0;
}
