// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_neuralink.c
 * @brief Unit tests for ENI Neuralink provider
 */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <math.h>

#ifdef ENI_HAS_NEURALINK
#include "neuralink.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

/* ---- Tests ---- */
static void test_init(void) {
    eni_nl_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.mode = ENI_NL_MODE_INTENT;
    cfg.channels = 256;
    cfg.sample_rate = 30000;
    int rc = eni_neuralink_init(&cfg);
    assert(rc == ENI_OK);
    assert(eni_neuralink_get_state() == ENI_NL_STATE_DISCONNECTED);
    PASS("init");
}

static void test_init_null(void) {
    int rc = eni_neuralink_init(NULL);
    assert(rc == -1);
    PASS("init_null");
}

static void test_connect(void) {
    eni_nl_config_t cfg = {0};
    cfg.channels = 64;
    eni_neuralink_init(&cfg);
    int rc = eni_neuralink_connect("NL-001-AB:CD:EF");
    assert(rc == ENI_OK);
    assert(eni_neuralink_get_state() == ENI_NL_STATE_STREAMING);
    PASS("connect");
}

static void test_connect_empty_addr(void) {
    eni_nl_config_t cfg = {0};
    eni_neuralink_init(&cfg);
    int rc = eni_neuralink_connect("");
    assert(rc == 0);
    eni_nl_status_t status;
    assert(eni_neuralink_get_status(&status) == 0);
    assert(status.device_id[0] == '\0');
    PASS("connect_empty_addr");
}

static void test_disconnect(void) {
    eni_nl_config_t cfg = {0};
    eni_neuralink_init(&cfg);
    eni_neuralink_connect("NL-001");
    int rc = eni_neuralink_disconnect();
    assert(rc == ENI_OK);
    assert(eni_neuralink_get_state() == ENI_NL_STATE_DISCONNECTED);
    PASS("disconnect");
}

static void test_read_packet(void) {
    eni_nl_config_t cfg = {0};
    cfg.channels = 128;
    eni_neuralink_init(&cfg);
    eni_neuralink_connect("NL-002");
    eni_nl_packet_t pkt;
    int rc = eni_neuralink_read_packet(&pkt);
    assert(rc == ENI_OK);
    assert(pkt.channel_count == 128);
    assert(pkt.signal_quality > 0.0f);
    PASS("read_packet");
}

static void test_read_packet_disconnected(void) {
    eni_nl_config_t cfg = {0};
    eni_neuralink_init(&cfg);
    eni_nl_packet_t pkt;
    int rc = eni_neuralink_read_packet(&pkt);
    assert(rc == -1);
    PASS("read_packet_disconnected");
}

static void test_decode_intent(void) {
    eni_nl_config_t cfg = {0};
    eni_neuralink_init(&cfg);
    eni_nl_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.channel_count = 4;
    char intent[64];
    float confidence;
    int rc = eni_neuralink_decode_intent(&pkt, intent, 64, &confidence);
    assert(rc == ENI_OK);
    assert(strcmp(intent, "idle") == 0);
    assert(confidence > 0.8f);
    PASS("decode_intent");
}

static void test_calibrate(void) {
    eni_nl_config_t cfg = {0};
    eni_neuralink_init(&cfg);
    eni_neuralink_connect("NL-003");
    int rc = eni_neuralink_calibrate(5000);
    assert(rc == ENI_OK);
    PASS("calibrate");
}

static void test_set_threshold(void) {
    eni_nl_config_t cfg = {0};
    eni_neuralink_init(&cfg);
    int rc = eni_neuralink_set_threshold(0.75f);
    assert(rc == ENI_OK);
    PASS("set_threshold");
}

static void test_get_status(void) {
    eni_nl_config_t cfg = {0};
    eni_neuralink_init(&cfg);
    eni_neuralink_connect("NL-004");
    eni_nl_status_t status;
    int rc = eni_neuralink_get_status(&status);
    assert(rc == ENI_OK);
    assert(strcmp(status.device_id, "NL-004") == 0);
    assert(status.battery_pct > 0.0f);
    PASS("get_status");
}

static void test_constants(void) {
    assert(ENI_NEURALINK_MAX_CHANNELS == 1024);
    assert(ENI_NEURALINK_SAMPLE_RATE == 30000);
    assert(ENI_NEURALINK_PACKET_SIZE == 256);
    PASS("constants");
}

static void test_mode_enum(void) {
    assert(ENI_NL_MODE_RAW == 0);
    assert(ENI_NL_MODE_DECODED == 1);
    assert(ENI_NL_MODE_INTENT == 2);
    assert(ENI_NL_MODE_MOTOR == 3);
    PASS("mode_enum");
}

static void test_deinit(void) {
    eni_nl_config_t cfg = {0};
    eni_neuralink_init(&cfg);
    eni_neuralink_connect("NL-005");
    eni_neuralink_deinit();
    assert(eni_neuralink_get_state() == ENI_NL_STATE_DISCONNECTED);
    PASS("deinit");
}

/* ---- Real provider: defaults, state, packets, calibration, decoding ---- */

static int    g_pkt_calls;
static void  *g_pkt_ctx;
static const eni_nl_packet_t *g_pkt_last;
static int    g_intent_calls;
static char   g_intent_name[32];
static float  g_intent_conf;
static void  *g_intent_ctx;

static void on_packet_cb(const eni_nl_packet_t *pkt, void *ctx) {
    g_pkt_calls++;
    g_pkt_ctx = ctx;
    g_pkt_last = pkt;
}

static void on_intent_cb(const char *intent, float confidence, void *ctx) {
    g_intent_calls++;
    strncpy(g_intent_name, intent, sizeof(g_intent_name) - 1);
    g_intent_name[sizeof(g_intent_name) - 1] = '\0';
    g_intent_conf = confidence;
    g_intent_ctx = ctx;
}

static void test_nl_init_defaults(void) {
    eni_nl_config_t cfg;
    eni_nl_status_t st;
    memset(&cfg, 0, sizeof(cfg));
    assert(eni_neuralink_init(&cfg) == 0);
    assert(eni_neuralink_get_status(&st) == 0);
    assert(st.electrode_count == 32);                    /* channels 0 -> 32 */
    assert(st.sample_rate == ENI_NEURALINK_SAMPLE_RATE); /* rate 0 -> 30 kHz */
    assert(strcmp(st.firmware_version, "0.1.0") == 0);
    assert(st.battery_pct == 100.0f);
    assert(st.state == ENI_NL_STATE_DISCONNECTED);
    assert(st.packets_received == 0);
    assert(eni_neuralink_get_status(NULL) == -1);

    cfg.channels = 7;
    cfg.sample_rate = 1000;
    assert(eni_neuralink_init(&cfg) == 0);
    assert(eni_neuralink_get_status(&st) == 0);
    assert(st.electrode_count == 7);
    assert(st.sample_rate == 1000);
    eni_neuralink_deinit();
    PASS("nl_init_defaults");
}

static void test_nl_uninitialised_refused(void) {
    eni_nl_config_t cfg = {0};
    eni_nl_packet_t pkt;
    eni_nl_status_t st;
    eni_neuralink_init(&cfg);
    eni_neuralink_deinit();
    assert(eni_neuralink_connect("NL-X") == -1);
    assert(eni_neuralink_disconnect() == -1);
    assert(eni_neuralink_start_stream() == -1);
    assert(eni_neuralink_stop_stream() == -1);
    assert(eni_neuralink_read_packet(&pkt) == -1);
    assert(eni_neuralink_calibrate(10) == -1);
    assert(eni_neuralink_set_threshold(1.0f) == -1);
    assert(eni_neuralink_get_status(&st) == -1);
    assert(eni_neuralink_get_state() == ENI_NL_STATE_DISCONNECTED);
    PASS("nl_uninitialised_refused");
}

static void test_nl_connect_states(void) {
    eni_nl_config_t cfg = {0};
    eni_nl_status_t st;
    assert(eni_neuralink_init(&cfg) == 0);
    assert(eni_neuralink_start_stream() == -1);          /* not connected */
    assert(eni_neuralink_connect("NL-STATE-1") == 0);
    assert(eni_neuralink_connect("NL-STATE-2") == -1);   /* already connected */
    assert(eni_neuralink_get_status(&st) == 0);
    assert(strcmp(st.device_id, "NL-STATE-1") == 0);
    assert(st.state == ENI_NL_STATE_STREAMING);
    assert(eni_neuralink_start_stream() == 0);

    assert(eni_neuralink_disconnect() == 0);
    assert(eni_neuralink_get_status(&st) == 0);
    assert(st.state == ENI_NL_STATE_DISCONNECTED);
    assert(eni_neuralink_start_stream() == -1);
    assert(eni_neuralink_disconnect() == 0);             /* again: still fine */

    assert(eni_neuralink_connect("NL-STATE-2") == 0);    /* reconnect */
    assert(eni_neuralink_get_status(&st) == 0);
    assert(strcmp(st.device_id, "NL-STATE-2") == 0);
    eni_neuralink_deinit();
    PASS("nl_connect_states");
}

static void test_nl_read_packet_fields(void) {
    eni_nl_config_t cfg = {0};
    eni_nl_packet_t pkt;
    eni_nl_status_t st;
    int ctx_token = 0;
    cfg.channels = 3;
    cfg.sample_rate = 1000;
    cfg.on_packet = on_packet_cb;
    cfg.user_ctx = &ctx_token;
    g_pkt_calls = 0;
    assert(eni_neuralink_init(&cfg) == 0);
    assert(eni_neuralink_connect("NL-PKT") == 0);
    assert(eni_neuralink_read_packet(NULL) == -1);
    assert(g_pkt_calls == 0);
    for (uint32_t i = 0; i < 3; i++) {
        memset(&pkt, 0xA5, sizeof(pkt));
        assert(eni_neuralink_read_packet(&pkt) == 0);
        assert(pkt.sample_index == i);
        assert(pkt.channel_count == 3);
        assert(pkt.electrode_id == 0);
        assert(pkt.signal_quality == 0.95f);
        assert(pkt.channel_data[3] == 0.0f);   /* past channel_count: cleared */
        for (uint32_t ch = 0; ch < 3; ch++) assert(isfinite(pkt.channel_data[ch]));
    }
    assert(g_pkt_calls == 3);
    assert(g_pkt_last == &pkt);                /* the caller's packet */
    assert(g_pkt_ctx == &ctx_token);
    assert(eni_neuralink_get_status(&st) == 0);
    assert(st.packets_received == 3);
    eni_neuralink_deinit();
    PASS("nl_read_packet_fields");
}

static void test_nl_channel_count_clamp(void) {
    static const struct { uint32_t cfg, want; } cases[] = {
        { 1, 1 },
        { ENI_NEURALINK_PACKET_SIZE, ENI_NEURALINK_PACKET_SIZE },
        { ENI_NEURALINK_PACKET_SIZE + 1, ENI_NEURALINK_PACKET_SIZE },
        { ENI_NEURALINK_MAX_CHANNELS, ENI_NEURALINK_PACKET_SIZE },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        eni_nl_config_t cfg = {0};
        eni_nl_packet_t pkt;
        eni_nl_status_t st;
        cfg.channels = cases[i].cfg;
        cfg.sample_rate = 1000;
        assert(eni_neuralink_init(&cfg) == 0);
        assert(eni_neuralink_get_status(&st) == 0);
        assert(st.electrode_count == cases[i].cfg);  /* status keeps the config */
        assert(eni_neuralink_connect("NL-CLAMP") == 0);
        assert(eni_neuralink_read_packet(&pkt) == 0);
        assert(pkt.channel_count == cases[i].want);
        eni_neuralink_deinit();
    }
    PASS("nl_channel_count_clamp");
}

static void test_nl_calibrate_sample_count(void) {
    eni_nl_config_t cfg = {0};
    eni_nl_status_t st;
    cfg.channels = 2;
    cfg.sample_rate = 1000;
    cfg.on_packet = on_packet_cb;
    assert(eni_neuralink_init(&cfg) == 0);
    assert(eni_neuralink_calibrate(10) == -1);           /* not connected */
    assert(eni_neuralink_connect("NL-CAL") == 0);

    g_pkt_calls = 0;
    assert(eni_neuralink_calibrate(10) == 0);            /* 1000 Hz * 10 ms */
    assert(g_pkt_calls == 10);
    assert(eni_neuralink_get_state() == ENI_NL_STATE_STREAMING);
    assert(eni_neuralink_get_status(&st) == 0);
    assert(st.packets_received == 10);
    assert(st.state == ENI_NL_STATE_STREAMING);

    g_pkt_calls = 0;
    assert(eni_neuralink_calibrate(0) == 0);             /* 0 samples -> 100 */
    assert(g_pkt_calls == 100);

    g_pkt_calls = 0;
    assert(eni_neuralink_calibrate(1) == 0);             /* exactly 1 sample */
    assert(g_pkt_calls == 1);

    /* the stream goes on where calibration left it */
    eni_nl_packet_t pkt;
    assert(eni_neuralink_read_packet(&pkt) == 0);
    assert(pkt.sample_index == 111);
    eni_neuralink_deinit();
    PASS("nl_calibrate_sample_count");
}

/* One channel holding v has an RMS energy of |v|. */
static const char *decode_one(float v, float *conf) {
    static char intent[32];
    eni_nl_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.channel_count = 1;
    pkt.channel_data[0] = v;
    assert(eni_neuralink_decode_intent(&pkt, intent, (int)sizeof(intent), conf) == 0);
    return intent;
}

static void test_nl_decode_levels(void) {
    eni_nl_config_t cfg = {0};
    float c;
    assert(eni_neuralink_init(&cfg) == 0);               /* threshold 0 -> 0.5 */

    assert(strcmp(decode_one(0.4f, &c), "idle") == 0 && c == 0.95f);
    assert(strcmp(decode_one(0.5f, &c), "idle") == 0);   /* not above 0.5 */
    assert(strcmp(decode_one(0.6f, &c), "attention") == 0 && c == 0.65f);
    assert(strcmp(decode_one(1.0f, &c), "attention") == 0);      /* not above 1.0 */
    assert(strcmp(decode_one(1.01f, &c), "motor_intent") == 0 && c == 0.78f);
    assert(strcmp(decode_one(2.0f, &c), "motor_intent") == 0);   /* not above 2.0 */
    assert(strcmp(decode_one(2.01f, &c), "motor_execute") == 0 && c == 0.92f);
    assert(strcmp(decode_one(-3.0f, &c), "motor_execute") == 0); /* sign ignored */

    /* RMS over channels: {1,1,1,1} and {2,0,0,0} both have energy 1 */
    eni_nl_packet_t pkt;
    char intent[32];
    memset(&pkt, 0, sizeof(pkt));
    pkt.channel_count = 4;
    for (int i = 0; i < 4; i++) pkt.channel_data[i] = 1.0f;
    assert(eni_neuralink_decode_intent(&pkt, intent, 32, &c) == 0);
    assert(strcmp(intent, "attention") == 0);
    memset(&pkt, 0, sizeof(pkt));
    pkt.channel_count = 4;
    pkt.channel_data[0] = 2.0f;
    pkt.channel_data[5] = 100.0f;                 /* past channel_count: ignored */
    assert(eni_neuralink_decode_intent(&pkt, intent, 32, &c) == 0);
    assert(strcmp(intent, "attention") == 0);

    /* a new threshold moves every level */
    assert(eni_neuralink_set_threshold(1.0f) == 0);
    assert(strcmp(decode_one(0.9f, &c), "idle") == 0);
    assert(strcmp(decode_one(1.5f, &c), "attention") == 0);
    assert(strcmp(decode_one(2.5f, &c), "motor_intent") == 0);
    assert(strcmp(decode_one(4.5f, &c), "motor_execute") == 0);

    /* a negative configured threshold also falls back to 0.5 */
    cfg.signal_threshold = -1.0f;
    assert(eni_neuralink_init(&cfg) == 0);
    assert(strcmp(decode_one(0.6f, &c), "attention") == 0);
    eni_neuralink_deinit();
    PASS("nl_decode_levels");
}

static void test_nl_decode_args_and_callback(void) {
    eni_nl_config_t cfg = {0};
    eni_nl_packet_t pkt;
    char intent[32];
    float c = -1.0f;
    int ctx_token = 0;
    cfg.on_intent = on_intent_cb;
    cfg.user_ctx = &ctx_token;
    assert(eni_neuralink_init(&cfg) == 0);
    memset(&pkt, 0, sizeof(pkt));
    pkt.channel_count = 1;
    pkt.channel_data[0] = 3.0f;                   /* motor_execute */

    g_intent_calls = 0;
    assert(eni_neuralink_decode_intent(NULL, intent, 32, &c) == -1);
    assert(eni_neuralink_decode_intent(&pkt, NULL, 32, &c) == -1);
    assert(eni_neuralink_decode_intent(&pkt, intent, 0, &c) == -1);
    assert(eni_neuralink_decode_intent(&pkt, intent, -1, &c) == -1);
    assert(g_intent_calls == 0);
    assert(c == -1.0f);

    /* confidence is optional */
    assert(eni_neuralink_decode_intent(&pkt, intent, 32, NULL) == 0);
    assert(strcmp(intent, "motor_execute") == 0);
    assert(g_intent_calls == 1);
    assert(strcmp(g_intent_name, "motor_execute") == 0);
    assert(g_intent_conf == 0.92f);
    assert(g_intent_ctx == &ctx_token);

    /* a short buffer gets a cut, terminated name */
    memset(intent, 'x', sizeof(intent));
    assert(eni_neuralink_decode_intent(&pkt, intent, 5, &c) == 0);
    assert(strcmp(intent, "moto") == 0);
    assert(intent[5] == 'x');                      /* nothing written past maxlen */
    assert(eni_neuralink_decode_intent(&pkt, intent, 1, &c) == 0);
    assert(intent[0] == '\0');
    eni_neuralink_deinit();
    PASS("nl_decode_args_and_callback");
}

static void test_nl_provider_ops(void) {
    const eni_provider_ops_t *ops = eni_neuralink_get_provider();
    eni_nl_config_t cfg = {0};
    eni_nl_status_t st;
    eni_event_t ev;
    eni_provider_t prov;
    assert(ops != NULL);
    assert(strcmp(ops->name, "neuralink") == 0);
    assert(ops->init && ops->poll && ops->start && ops->stop && ops->shutdown);

    cfg.sample_rate = 1000;
    assert(eni_neuralink_init(&cfg) == 0);
    memset(&prov, 0, sizeof(prov));
    assert(ops->init(&prov, NULL) == ENI_OK);
    assert(ops->poll(&prov, NULL) == ENI_ERR_INVALID);
    assert(ops->poll(&prov, &ev) == ENI_ERR_TIMEOUT);   /* not connected */

    assert(eni_neuralink_connect("NL-OPS") == 0);
    assert(ops->poll(&prov, &ev) == ENI_OK);
    assert(ev.type == ENI_EVENT_RAW);
    assert(eni_neuralink_get_status(&st) == 0);
    assert(st.packets_received == 1);                   /* one packet per poll */

    /* shutdown de-initialises the provider module */
    ops->shutdown(&prov);
    assert(eni_neuralink_get_state() == ENI_NL_STATE_DISCONNECTED);
    assert(eni_neuralink_connect("NL-OPS") == -1);
    assert(ops->poll(&prov, &ev) == ENI_ERR_TIMEOUT);
    PASS("nl_provider_ops");
}

int main(void) {
    printf("=== eni Neuralink Provider Tests ===\n");
    test_init();
    test_init_null();
    test_connect();
    test_connect_empty_addr();
    test_disconnect();
    test_read_packet();
    test_read_packet_disconnected();
    test_decode_intent();
    test_calibrate();
    test_set_threshold();
    test_get_status();
    test_constants();
    test_mode_enum();
    test_deinit();
    test_nl_init_defaults();
    test_nl_uninitialised_refused();
    test_nl_connect_states();
    test_nl_read_packet_fields();
    test_nl_channel_count_clamp();
    test_nl_calibrate_sample_count();
    test_nl_decode_levels();
    test_nl_decode_args_and_callback();
    test_nl_provider_ops();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}

#else /* !ENI_HAS_NEURALINK */

/* Built with ENI_PROVIDER_NEURALINK=OFF: there is no provider to test. */
int main(void) {
    printf("=== eni Neuralink Provider Tests: SKIPPED (ENI_PROVIDER_NEURALINK=OFF) ===\n");
    return 0;
}

#endif /* ENI_HAS_NEURALINK */
