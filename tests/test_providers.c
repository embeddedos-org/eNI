// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#ifdef ENI_TEST_GENERIC_PROVIDER
#include "generic.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

extern const eni_provider_ops_t eni_provider_simulator_ops;

static void test_simulator_ops_exist(void)
{
    TEST(simulator_ops_exist);
    if (!eni_provider_simulator_ops.name) { FAIL("name is NULL"); return; }
    if (!eni_provider_simulator_ops.init) { FAIL("init is NULL"); return; }
    if (!eni_provider_simulator_ops.poll) { FAIL("poll is NULL"); return; }
    PASS();
}

static void test_provider_init(void)
{
    TEST(provider_init);
    eni_provider_t prov;
    eni_status_t st = eni_provider_init(&prov, &eni_provider_simulator_ops, "sim0", NULL);
    if (st != ENI_OK) { FAIL("init failed"); return; }
    /* init allocates provider-private state; shut down on every path out of
     * here, including the failing one, or the allocation leaks. */
    if (strcmp(prov.name, "sim0") != 0) { FAIL("wrong name"); eni_provider_shutdown(&prov); return; }
    eni_provider_shutdown(&prov);
    PASS();
}

#ifdef ENI_TEST_GENERIC_PROVIDER
/* Find a UDP port that is free right now. Returns 0 on failure. */
static int free_udp_port(void)
{
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);
    int port = 0;
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return 0;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) == 0 &&
        getsockname(s, (struct sockaddr *)&addr, &len) == 0)
        port = ntohs(addr.sin_port);
    close(s);
    return port;
}

/* A datagram sent to the endpoint must come out of poll(). */
static void test_generic_udp_receive(void)
{
    TEST(generic_udp_receive);
    int port = free_udp_port();
    if (port == 0) { FAIL("no loopback UDP port"); return; }
    char endpoint[32];
    snprintf(endpoint, sizeof(endpoint), "127.0.0.1:%d", port);

    eni_generic_config_t cfg = { ENI_TRANSPORT_SHARED_MEM, endpoint, 1000 };
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    if (eni_provider_init(&prov, &eni_provider_generic_ops, "generic", &cfg) != ENI_OK) {
        FAIL("init failed"); return;
    }
    if (eni_provider_start(&prov) != ENI_OK) {
        FAIL("start failed"); eni_provider_shutdown(&prov); return;
    }

    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    to.sin_port = htons((uint16_t)port);
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    ssize_t sent = sendto(s, "abcd", 4, 0, (struct sockaddr *)&to, sizeof(to));
    close(s);

    eni_event_t ev;
    memset(&ev, 0, sizeof(ev));
    eni_status_t st = eni_provider_poll(&prov, &ev);
    eni_provider_shutdown(&prov);
    if (sent != 4) { FAIL("could not send the datagram"); return; }
    if (st != ENI_OK) { FAIL("datagram not received"); return; }
    if (ev.payload.raw.len != 4 || memcmp(ev.payload.raw.data, "abcd", 4) != 0) {
        FAIL("wrong payload"); return;
    }
    PASS();
}
#endif

int main(void)
{
    printf("=== ENI Provider Tests ===\n\n");
    test_simulator_ops_exist();
    test_provider_init();
#ifdef ENI_TEST_GENERIC_PROVIDER
    test_generic_udp_receive();
#endif
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
