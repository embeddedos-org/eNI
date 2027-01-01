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
#include <signal.h>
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

/* Reset the connection from the server side, then send until the client
 * notices. Returns the number of packets that were sent before that. */
static uint32_t break_link(eni_stream_session_t *s, int conn)
{
    const struct linger lg = {1, 0};
    const float sample = 1.f;
    uint32_t sent = 0;
    assert(setsockopt(conn, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg)) == 0);
    close(conn);
    while (eni_stream_send(s, &sample, 1, 0u) == ENI_STREAM_OK) {
        assert(++sent < 1000u);
        usleep(1000);
    }
    return sent;
}

/* Read one packet of the wire format: a 28-byte header, then the samples.
 * Returns its sequence number. */
static uint32_t read_packet(int conn, float *out, uint32_t count)
{
    uint8_t hdr[28];
    uint32_t seq;
    assert(recv(conn, hdr, sizeof(hdr), MSG_WAITALL) == (ssize_t)sizeof(hdr));
    assert(recv(conn, out, count * sizeof(float), MSG_WAITALL) == (ssize_t)(count * sizeof(float)));
    memcpy(&seq, hdr + 8, sizeof(seq));
    return seq;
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

#ifndef _WIN32
static void test_retry_order(void)
{
    TEST(stream_retry_order);
    signal(SIGPIPE, SIG_IGN); /* a send after the reset must return an error */

    uint16_t port = 0;
    int listener = listen_loopback(&port);
    eni_stream_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.endpoint = "127.0.0.1";
    cfg.port = port;
    cfg.auto_reconnect = 1;
    assert(eni_stream_init(&session, &cfg) == ENI_STREAM_OK);
    assert(eni_stream_connect(&session) == ENI_STREAM_OK);

    /* The packet that fails stays queued, and the session reconnects */
    uint32_t failed = break_link(&session, accept_client(listener));
    int conn = accept_client(listener);
    assert(session.connected == 1 && session.ring_count == 1);

    /* The next send delivers the queued packet and then its own, once each */
    const float next = 2.f;
    float got = 0.f;
    assert(eni_stream_send(&session, &next, 1, 0u) == ENI_STREAM_OK);
    assert(session.ring_count == 0 && session.packets_sent == failed + 2u);
    assert(eni_stream_disconnect(&session) == ENI_STREAM_OK);
    assert(read_packet(conn, &got, 1) == failed && got == 1.f);
    assert(read_packet(conn, &got, 1) == failed + 1u && got == next);
    assert(recv(conn, &got, 1, 0) == 0);

    close(conn); close(listener);
    PASS();
}
#endif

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
    test_connect_refused();
#ifndef _WIN32
    test_retry_order();
#endif
    test_null_args();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
