// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Tests for providers/generic/generic.c against a loopback TCP peer.
#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#include "generic.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET tsock_t;
#define TSOCK_BAD INVALID_SOCKET
#define tsock_close closesocket
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
typedef int tsock_t;
#define TSOCK_BAD (-1)
#define tsock_close close
#endif

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* Listen on 127.0.0.1 with a kernel-chosen port; returns the port. */
static tsock_t listen_loopback(int *port)
{
    tsock_t s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == TSOCK_BAD) return TSOCK_BAD;
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    socklen_t len = sizeof(addr);
    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(s, 1) != 0 ||
        getsockname(s, (struct sockaddr *)&addr, &len) != 0) {
        tsock_close(s);
        return TSOCK_BAD;
    }
    *port = ntohs(addr.sin_port);
    return s;
}

/* When the peer closes the connection, poll must report it instead of
 * returning ENI_ERR_TIMEOUT ("no data yet") forever. */
static void test_tcp_peer_close_is_reported(void)
{
    TEST(tcp_peer_close_is_reported);
    int port = 0;
    tsock_t lst = listen_loopback(&port);
    if (lst == TSOCK_BAD) { FAIL("cannot listen on loopback"); return; }

    char endpoint[64];
    snprintf(endpoint, sizeof(endpoint), "127.0.0.1:%d", port);
    eni_generic_config_t cfg = { ENI_TRANSPORT_TCP, endpoint, 200 };

    eni_provider_t prov;
    if (eni_provider_init(&prov, &eni_provider_generic_ops, "generic", &cfg) != ENI_OK) {
        FAIL("init failed"); tsock_close(lst); return;
    }
    if (eni_provider_start(&prov) != ENI_OK) {
        FAIL("start failed"); eni_provider_shutdown(&prov); tsock_close(lst); return;
    }
    tsock_t peer = accept(lst, NULL, NULL);
    if (peer == TSOCK_BAD) {
        FAIL("accept failed"); eni_provider_shutdown(&prov); tsock_close(lst); return;
    }
    tsock_close(peer); /* orderly shutdown: the provider's recv() now returns 0 */

    eni_event_t ev;
    eni_status_t st = eni_provider_poll(&prov, &ev);
    printf("(poll after peer close -> %s) ", eni_status_str(st));
    if (st != ENI_ERR_CONNECT) { FAIL("peer close reported as something other than ENI_ERR_CONNECT"); }
    else if (eni_provider_poll(&prov, &ev) != ENI_ERR_CONNECT) { FAIL("later poll forgot the link is down"); }
    else { PASS(); }

    eni_provider_shutdown(&prov);
    tsock_close(lst);
}

int main(void)
{
    printf("=== ENI Generic Provider Tests ===\n\n");
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    test_tcp_peer_close_is_reported();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
