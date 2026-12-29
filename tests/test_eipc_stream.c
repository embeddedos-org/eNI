// SPDX-License-Identifier: MIT
// Tests for the EIPC streaming integration (integrations/eipc_streaming)

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/eipc_stream.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)

static eni_stream_session_t session; /* large ring buffer: keep it off the stack */

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

/* Listen on loopback; *port 0 picks a free port and stores it. */
static int listen_loopback(uint16_t *port)
{
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);
    int on = 1;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(*port);

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);
    assert(setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)) == 0);
    assert(bind(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0);
    assert(listen(fd, 4) == 0);
    assert(getsockname(fd, (struct sockaddr *)&addr, &len) == 0);
    *port = ntohs(addr.sin_port);
    return fd;
}

/* Accept one client; reading from it gives up after two seconds. */
static int accept_client(int listener)
{
    const struct timeval tv = {2, 0};
    int fd = accept(listener, NULL, NULL);
    assert(fd >= 0);
    assert(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0);
    return fd;
}
#endif

static void test_local_buffer_raw(void)
{
    TEST(stream_local_buffer_raw);
    eni_stream_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.compression = ENI_STREAM_COMPRESS_NONE;

    assert(eni_stream_init(&session, &cfg) == ENI_STREAM_OK);
    assert(eni_stream_connect(&session) == ENI_STREAM_OK); /* no endpoint: local buffer mode */

    const float samples[8] = {0.f, 1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f};
    assert(eni_stream_send(&session, samples, 8, 1000u) == ENI_STREAM_OK);
    assert(eni_stream_send(&session, samples, 8, 2000u) == ENI_STREAM_OK);

    uint64_t bytes = 0;
    uint32_t packets = 0, drops = 0;
    eni_stream_get_stats(&session, &bytes, &packets, &drops);
    assert(bytes == 2u * 8u * sizeof(float));
    assert(packets == 2u);
    assert(drops == 0u);

    eni_stream_deinit(&session);
    PASS();
}

static void test_local_buffer_delta(void)
{
    TEST(stream_local_buffer_delta);
    eni_stream_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.compression = ENI_STREAM_COMPRESS_DELTA;

    assert(eni_stream_init(&session, &cfg) == ENI_STREAM_OK);
    assert(eni_stream_connect(&session) == ENI_STREAM_OK);

    const float samples[4] = {1.f, 3.f, 6.f, 10.f};
    assert(eni_stream_send(&session, samples, 4, 1u) == ENI_STREAM_OK);

    /* First sample as-is, then the deltas 2, 3, 4 */
    const eni_stream_packet_t *pkt = &session.ring[0];
    float decoded[4];
    assert(pkt->data_len == sizeof(decoded));
    memcpy(decoded, pkt->data, sizeof(decoded));
    assert(decoded[0] == 1.f && decoded[1] == 2.f && decoded[2] == 3.f && decoded[3] == 4.f);

    eni_stream_deinit(&session);
    PASS();
}

#ifndef _WIN32
static void test_two_sessions(void)
{
    TEST(stream_two_sessions);
    static eni_stream_session_t other;
    uint16_t port_a = 0, port_b = 0;
    int listen_a = listen_loopback(&port_a), listen_b = listen_loopback(&port_b);
    eni_stream_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.endpoint = "127.0.0.1";

    cfg.port = port_a;
    assert(eni_stream_init(&session, &cfg) == ENI_STREAM_OK);
    assert(eni_stream_connect(&session) == ENI_STREAM_OK);
    cfg.port = port_b;
    assert(eni_stream_init(&other, &cfg) == ENI_STREAM_OK);
    assert(eni_stream_connect(&other) == ENI_STREAM_OK);
    int conn_a = accept_client(listen_a), conn_b = accept_client(listen_b);

    /* Each session's packet (28-byte header and one sample) reaches its own
     * server, and disconnecting one session leaves the other connected. */
    const float a = 1.f, b = 2.f;
    float got = 0.f;
    uint8_t packet[32];
    assert(eni_stream_send(&session, &a, 1, 0u) == ENI_STREAM_OK);
    assert(eni_stream_send(&other, &b, 1, 0u) == ENI_STREAM_OK);
    assert(eni_stream_disconnect(&other) == ENI_STREAM_OK);
    assert(eni_stream_send(&session, &a, 1, 0u) == ENI_STREAM_OK);
    assert(eni_stream_disconnect(&session) == ENI_STREAM_OK);

    for (int i = 0; i < 2; i++) {
        assert(recv(conn_a, packet, sizeof(packet), MSG_WAITALL) == (ssize_t)sizeof(packet));
        memcpy(&got, packet + 28, sizeof(got));
        assert(got == a);
    }
    assert(recv(conn_a, packet, 1, 0) == 0);
    assert(recv(conn_b, packet, sizeof(packet), MSG_WAITALL) == (ssize_t)sizeof(packet));
    memcpy(&got, packet + 28, sizeof(got));
    assert(got == b);
    assert(recv(conn_b, packet, 1, 0) == 0);

    close(conn_a); close(conn_b); close(listen_a); close(listen_b);
    PASS();
}
#endif

static void test_connect_refused(void)
{
    TEST(stream_connect_refused);
    eni_stream_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.endpoint = "127.0.0.1";
    cfg.port = 1; /* nothing listens on loopback port 1 */

    assert(eni_stream_init(&session, &cfg) == ENI_STREAM_OK);
    assert(eni_stream_connect(&session) == ENI_STREAM_ERR_CONNECT);
    assert(session.connected == 0);

    eni_stream_deinit(&session);
    PASS();
}

static void test_null_args(void)
{
    TEST(stream_null_args);
    eni_stream_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    assert(eni_stream_init(NULL, &cfg) == ENI_STREAM_ERR_INIT);
    assert(eni_stream_init(&session, NULL) == ENI_STREAM_ERR_INIT);
    assert(eni_stream_connect(NULL) == ENI_STREAM_ERR_INIT);
    PASS();
}

int main(void)
{
    printf("=== EIPC Streaming Tests ===\n");
    test_local_buffer_raw();
    test_local_buffer_delta();
#ifndef _WIN32
    test_two_sessions();
#endif
    test_connect_refused();
    test_null_args();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
