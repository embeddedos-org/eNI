// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eni/common.h"
#ifdef ENI_TEST_GENERIC_PROVIDER
#include "generic.h"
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

#ifdef ENI_TEST_GENERIC_PROVIDER
/* A port that is not a number must be refused, not read as another port. */
static void test_generic_endpoint_port(void)
{
    TEST(generic_endpoint_port);
    static const char *const bad[] = {
        "127.0.0.1:", "127.0.0.1:abc", "127.0.0.1:1O00", "127.0.0.1:0",
        "127.0.0.1:-1", "127.0.0.1:65536",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        eni_generic_config_t cfg = { ENI_TRANSPORT_TCP, bad[i], 10 };
        eni_provider_t prov;
        memset(&prov, 0, sizeof(prov));
        if (eni_provider_init(&prov, &eni_provider_generic_ops, "generic", &cfg) != ENI_OK) {
            FAIL("init failed"); return;
        }
        eni_status_t st = eni_provider_start(&prov);
        eni_provider_shutdown(&prov);
        if (st != ENI_ERR_CONFIG) { printf("(%s) ", bad[i]); FAIL("bad port not refused"); return; }
    }
    PASS();
}
#endif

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

int main(void)
{
    printf("=== ENI Provider Tests ===\n\n");
    test_simulator_ops_exist();
#ifdef ENI_TEST_GENERIC_PROVIDER
    test_generic_endpoint_port();
#endif
    test_provider_init();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
