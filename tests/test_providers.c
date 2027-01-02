// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#ifdef ENI_HAS_EEG
#include "eeg.h"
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

/* Like FAIL, but names the failing condition and line. */
#define EXPECT(cond) do { if (!(cond)) { \
    tests_failed++; printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    return; } } while(0)

/* ---- provider.c contract with hand-written hooks ---- */

static int g_start_calls, g_stop_calls, g_shutdown_calls, g_init_calls;
static eni_status_t g_start_rc, g_init_rc;
static const void *g_init_config;
static char g_init_name[ENI_PROVIDER_NAME_MAX];
static const eni_provider_ops_t *g_init_ops;

static eni_status_t hk_init(eni_provider_t *prov, const void *config)
{
    g_init_calls++;
    g_init_config = config;
    g_init_ops = prov->ops;
    memcpy(g_init_name, prov->name, sizeof(g_init_name));
    return g_init_rc;
}
static eni_status_t hk_start(eni_provider_t *prov) { (void)prov; g_start_calls++; return g_start_rc; }
static eni_status_t hk_stop(eni_provider_t *prov) { (void)prov; g_stop_calls++; return ENI_OK; }
static void hk_shutdown(eni_provider_t *prov) { (void)prov; g_shutdown_calls++; }

static const eni_provider_ops_t hk_ops = {
    .name = "hooks", .init = hk_init, .start = hk_start,
    .stop = hk_stop, .shutdown = hk_shutdown,
};

static void hk_reset(void)
{
    g_start_calls = g_stop_calls = g_shutdown_calls = g_init_calls = 0;
    g_start_rc = ENI_OK;
    g_init_rc = ENI_OK;
    g_init_config = NULL;
    g_init_ops = NULL;
    memset(g_init_name, 0, sizeof(g_init_name));
}

static void test_init_hook_sees_name_ops_config(void)
{
    TEST(init_hook_sees_name_ops_config);
    hk_reset();
    int cfg = 7;
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    EXPECT(eni_provider_init(&prov, &hk_ops, "hk0", &cfg) == ENI_OK);
    EXPECT(g_init_calls == 1);
    EXPECT(g_init_config == &cfg);          /* config forwarded untouched */
    EXPECT(g_init_ops == &hk_ops);          /* ops set before the hook runs */
    EXPECT(strcmp(g_init_name, "hk0") == 0); /* name set before the hook runs */
    EXPECT(prov.running == false);
    eni_provider_shutdown(&prov);
    EXPECT(g_shutdown_calls == 1);
    EXPECT(g_stop_calls == 0);              /* never started: no stop */
    PASS();
}

static void test_init_hook_status_propagated(void)
{
    TEST(init_hook_status_propagated);
    hk_reset();
    g_init_rc = ENI_ERR_CONFIG;
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    EXPECT(eni_provider_init(&prov, &hk_ops, "hk1", NULL) == ENI_ERR_CONFIG);
    EXPECT(g_init_calls == 1);
    EXPECT(g_init_config == NULL);
    EXPECT(prov.running == false);
    PASS();
}

static void test_start_failure_leaves_provider_stopped(void)
{
    TEST(start_failure_leaves_provider_stopped);
    hk_reset();
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    eni_event_t ev;
    EXPECT(eni_provider_init(&prov, &hk_ops, "hk2", NULL) == ENI_OK);
    g_start_rc = ENI_ERR_IO;
    EXPECT(eni_provider_start(&prov) == ENI_ERR_IO);
    EXPECT(prov.running == false);
    EXPECT(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME);
    EXPECT(eni_provider_stop(&prov) == ENI_OK);
    EXPECT(g_stop_calls == 0);              /* stop hook not run: never started */

    /* a failed start is retried, not treated as "already running" */
    EXPECT(eni_provider_start(&prov) == ENI_ERR_IO);
    EXPECT(g_start_calls == 2);
    g_start_rc = ENI_OK;
    EXPECT(eni_provider_start(&prov) == ENI_OK);
    EXPECT(g_start_calls == 3);
    EXPECT(prov.running == true);
    /* hooks provide no poll: the running provider reports it */
    EXPECT(eni_provider_poll(&prov, &ev) == ENI_ERR_UNSUPPORTED);
    eni_provider_shutdown(&prov);
    EXPECT(g_stop_calls == 1);
    EXPECT(g_shutdown_calls == 1);
    EXPECT(prov.running == false);
    PASS();
}

#ifdef ENI_HAS_EEG
/* ---- EEG provider driven through provider.c ---- */

static void eeg_setup(uint32_t channels)
{
    eni_eeg_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.channels = channels;
    cfg.sample_rate = 250;   /* whole 4000 us sample period */
    eni_eeg_init(&cfg);
}

static void test_eeg_contract_lifecycle(void)
{
    TEST(eeg_contract_lifecycle);
    const eni_provider_ops_t *ops = eni_eeg_get_provider();
    eni_provider_t prov;
    eni_event_t ev;
    memset(&prov, 0, sizeof(prov));
    eeg_setup(8);

    EXPECT(eni_provider_init(&prov, ops, "eeg0", NULL) == ENI_OK);
    EXPECT(strcmp(prov.name, "eeg0") == 0);
    EXPECT(eni_eeg_connect("sim:EEG-PROV") == 0);
    EXPECT(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME);   /* not started */
    EXPECT(eni_provider_start(&prov) == ENI_OK);
    EXPECT(prov.running == true);
    EXPECT(eni_provider_poll(&prov, NULL) == ENI_ERR_INVALID);

    memset(&ev, 0xA5, sizeof(ev));
    EXPECT(eni_provider_poll(&prov, &ev) == ENI_OK);
    EXPECT(ev.type == ENI_EVENT_RAW);
    EXPECT(ev.payload.raw.len == 8 * sizeof(float));
    EXPECT(ev.timestamp.sec == 0 && ev.timestamp.nsec == 0);  /* packet 0 */

    /* stop is a no-op for the device: still streaming, polls resume */
    EXPECT(eni_provider_stop(&prov) == ENI_OK);
    EXPECT(eni_eeg_get_state() == ENI_EEG_STATE_STREAMING);
    EXPECT(eni_provider_poll(&prov, &ev) == ENI_ERR_RUNTIME);
    EXPECT(eni_provider_start(&prov) == ENI_OK);
    EXPECT(eni_provider_poll(&prov, &ev) == ENI_OK);

    /* the device going away surfaces as a timeout, not a crash */
    EXPECT(eni_eeg_disconnect() == 0);
    EXPECT(eni_provider_poll(&prov, &ev) == ENI_ERR_TIMEOUT);

    /* shutdown through the contract de-initialises the EEG module */
    EXPECT(eni_eeg_connect("sim:EEG-PROV") == 0);
    eni_provider_shutdown(&prov);
    EXPECT(prov.running == false);
    EXPECT(eni_eeg_get_state() == ENI_EEG_STATE_DISCONNECTED);
    EXPECT(eni_eeg_get_device_addr() == NULL);
    EXPECT(eni_eeg_connect("sim:EEG-PROV") == -1);           /* not initialised */
    PASS();
}

static void test_eeg_contract_payload_matches_packet(void)
{
    TEST(eeg_contract_payload_matches_packet);
    const eni_provider_ops_t *ops = eni_eeg_get_provider();
    eni_eeg_packet_t ref[3];
    eni_event_t ev;
    eni_provider_t prov;

    /* reference: the first three packets read directly */
    eeg_setup(4);
    EXPECT(eni_eeg_connect("sim:REF") == 0);
    for (int i = 0; i < 3; i++) EXPECT(eni_eeg_read_packet(&ref[i]) == 0);
    eni_eeg_deinit();

    /* the same packets, polled through the provider */
    eeg_setup(4);
    EXPECT(eni_eeg_connect("sim:REF") == 0);
    memset(&prov, 0, sizeof(prov));
    EXPECT(eni_provider_init(&prov, ops, "eeg1", NULL) == ENI_OK);
    EXPECT(eni_provider_start(&prov) == ENI_OK);
    for (int i = 0; i < 3; i++) {
        EXPECT(eni_provider_poll(&prov, &ev) == ENI_OK);
        EXPECT(ev.payload.raw.len == 4 * sizeof(float));
        EXPECT(memcmp(ev.payload.raw.data, ref[i].channel_data,
                      4 * sizeof(float)) == 0);
    }
    /* packet 2 at 250 Hz: 8000 us */
    EXPECT(ev.timestamp.sec == 0);
    EXPECT(ev.timestamp.nsec == 8000000u);
    eni_provider_shutdown(&prov);
    PASS();
}

static void test_eeg_contract_timestamp_split(void)
{
    TEST(eeg_contract_timestamp_split);
    const eni_provider_ops_t *ops = eni_eeg_get_provider();
    eni_event_t ev;
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    eeg_setup(2);
    EXPECT(eni_eeg_connect("sim:TS") == 0);
    EXPECT(eni_provider_init(&prov, ops, "eeg2", NULL) == ENI_OK);
    EXPECT(eni_provider_start(&prov) == ENI_OK);
    /* packet 249 at 250 Hz: 996000 us, still second 0 */
    for (int i = 0; i <= 249; i++) EXPECT(eni_provider_poll(&prov, &ev) == ENI_OK);
    EXPECT(ev.timestamp.sec == 0);
    EXPECT(ev.timestamp.nsec == 996000000u);
    /* packet 250: exactly 1 s */
    EXPECT(eni_provider_poll(&prov, &ev) == ENI_OK);
    EXPECT(ev.timestamp.sec == 1);
    EXPECT(ev.timestamp.nsec == 0u);
    /* packet 251: 1 s + 4000 us */
    EXPECT(eni_provider_poll(&prov, &ev) == ENI_OK);
    EXPECT(ev.timestamp.sec == 1);
    EXPECT(ev.timestamp.nsec == 4000000u);
    eni_provider_shutdown(&prov);
    PASS();
}

static void test_eeg_contract_channel_counts(void)
{
    TEST(eeg_contract_channel_counts);
    const eni_provider_ops_t *ops = eni_eeg_get_provider();
    static const struct { uint32_t cfg, want; } cases[] = {
        { 0, 21 },                                       /* default montage size */
        { 1, 1 },
        { ENI_EEG_MAX_CHANNELS, ENI_EEG_MAX_CHANNELS },
        { ENI_EEG_MAX_CHANNELS + 1, ENI_EEG_MAX_CHANNELS }, /* clamped */
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        eni_provider_t prov;
        eni_event_t ev;
        memset(&prov, 0, sizeof(prov));
        eeg_setup(cases[i].cfg);
        EXPECT(eni_eeg_connect("sim:CH") == 0);
        EXPECT(eni_provider_init(&prov, ops, "eeg3", NULL) == ENI_OK);
        EXPECT(eni_provider_start(&prov) == ENI_OK);
        EXPECT(eni_provider_poll(&prov, &ev) == ENI_OK);
        EXPECT(ev.payload.raw.len == cases[i].want * sizeof(float));
        eni_provider_shutdown(&prov);
    }
    PASS();
}

static void test_eeg_ops_direct_null_event(void)
{
    TEST(eeg_ops_direct_null_event);
    const eni_provider_ops_t *ops = eni_eeg_get_provider();
    eni_provider_t prov;
    memset(&prov, 0, sizeof(prov));
    eeg_setup(2);
    EXPECT(eni_eeg_connect("sim:NULL") == 0);
    EXPECT(ops->poll(&prov, NULL) == ENI_ERR_INVALID);
    eni_eeg_packet_t pkt;
    EXPECT(eni_eeg_read_packet(&pkt) == 0);
    EXPECT(pkt.sample_index == 0);           /* the rejected poll read nothing */
    eni_eeg_deinit();
    PASS();
}
#endif /* ENI_HAS_EEG */

int main(void)
{
    printf("=== ENI Provider Tests ===\n\n");
    test_simulator_ops_exist();
    test_provider_init();
    test_init_hook_sees_name_ops_config();
    test_init_hook_status_propagated();
    test_start_failure_leaves_provider_stopped();
#ifdef ENI_HAS_EEG
    test_eeg_contract_lifecycle();
    test_eeg_contract_payload_matches_packet();
    test_eeg_contract_timestamp_split();
    test_eeg_contract_channel_counts();
    test_eeg_ops_direct_null_event();
#endif
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
