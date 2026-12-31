// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the device manager (common/src/device_manager.c) through
 * eni/device_manager.h: init, scan, connect, disconnect, device info,
 * sync start and shutdown, their error paths, and concurrent use from
 * several threads.
 *
 * Left out on purpose: what a second scan does to a device that is already
 * connected. Open PR #288 changes that (a rescan keeps the connection).
 */
#include <stdio.h>
#include <string.h>
#include "eni/device_manager.h"
#include "eni_platform/platform.h"

static int passed = 0;
static int failed = 0;

#define CHECK(cond)                                                  \
    do {                                                             \
        if (!(cond)) {                                               \
            printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failed++;                                                \
            return;                                                  \
        }                                                            \
    } while (0)

#define RUN(fn)                                                      \
    do {                                                             \
        int before = failed;                                         \
        fn();                                                        \
        if (failed == before) {                                      \
            printf("[PASS] %s\n", #fn);                              \
            passed++;                                                \
        }                                                            \
    } while (0)

static eni_device_manager_t mgr;

static eni_device_status_t status_of(uint32_t index)
{
    eni_device_info_t info;
    memset(&info, 0, sizeof(info));
    info.status = ENI_DEVICE_ERROR;
    if (eni_device_manager_get_device_info(&mgr, index, &info) != ENI_OK)
        return ENI_DEVICE_ERROR;
    return info.status;
}

/* ---- init --------------------------------------------------------------- */

static void test_init(void)
{
    CHECK(eni_device_manager_init(NULL) == ENI_ERR_INVALID);

    memset(&mgr, 0xA5, sizeof(mgr));
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(mgr.initialized);
    CHECK(mgr.device_count == 0);
    CHECK(eni_device_manager_get_device_count(&mgr) == 0);
    eni_device_manager_shutdown(&mgr);
}

/* Every call on a manager that was never initialised is refused. */
static void test_uninitialised(void)
{
    eni_device_info_t info;
    memset(&mgr, 0, sizeof(mgr));
    mgr.device_count = 3; /* must not be reported while uninitialised */
    CHECK(eni_device_manager_scan(&mgr) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_connect(&mgr, 0) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_disconnect(&mgr, 0) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_get_device_count(&mgr) == 0);
    CHECK(eni_device_manager_get_device_info(&mgr, 0, &info) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_sync_start(&mgr) == ENI_ERR_INVALID);
    eni_device_manager_shutdown(&mgr); /* no-op, must not crash */
    CHECK(mgr.device_count == 3);
}

static void test_null(void)
{
    eni_device_info_t info;
    CHECK(eni_device_manager_scan(NULL) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_connect(NULL, 0) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_disconnect(NULL, 0) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_get_device_count(NULL) == 0);
    CHECK(eni_device_manager_get_device_info(NULL, 0, &info) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_sync_start(NULL) == ENI_ERR_INVALID);
    eni_device_manager_shutdown(NULL);

    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_scan(&mgr) == ENI_OK);
    CHECK(eni_device_manager_get_device_info(&mgr, 0, NULL) == ENI_ERR_INVALID);
    eni_device_manager_shutdown(&mgr);
}

/* ---- scan and device info ----------------------------------------------- */

static void test_no_devices_before_scan(void)
{
    eni_device_info_t info;
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_get_device_info(&mgr, 0, &info) == ENI_ERR_NOT_FOUND);
    CHECK(eni_device_manager_connect(&mgr, 0) == ENI_ERR_NOT_FOUND);
    CHECK(eni_device_manager_disconnect(&mgr, 0) == ENI_ERR_NOT_FOUND);
    CHECK(eni_device_manager_sync_start(&mgr) == ENI_ERR_NOT_FOUND);
    eni_device_manager_shutdown(&mgr);
}

static void test_scan_finds_simulator(void)
{
    eni_device_info_t info;
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_scan(&mgr) == ENI_OK);
    CHECK(eni_device_manager_get_device_count(&mgr) == 1);

    memset(&info, 0xFF, sizeof(info));
    CHECK(eni_device_manager_get_device_info(&mgr, 0, &info) == ENI_OK);
    CHECK(strcmp(info.name, "eNI Simulator") == 0);
    CHECK(strcmp(info.id, "sim-0") == 0);
    CHECK(info.type == ENI_DEVICE_SIMULATOR);
    CHECK(info.status == ENI_DEVICE_DISCONNECTED);
    CHECK(info.channel_count == 8);
    CHECK(info.sample_rate == 256);

    /* Just past the end. */
    CHECK(eni_device_manager_get_device_info(&mgr, 1, &info) == ENI_ERR_NOT_FOUND);
    CHECK(eni_device_manager_get_device_info(&mgr, ENI_DEVICE_MAX, &info) == ENI_ERR_NOT_FOUND);
    CHECK(eni_device_manager_get_device_info(&mgr, UINT32_MAX, &info) == ENI_ERR_NOT_FOUND);
    eni_device_manager_shutdown(&mgr);
}

/* A scan rebuilds the list rather than appending to it. */
static void test_rescan_does_not_duplicate(void)
{
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    for (int i = 0; i < ENI_DEVICE_MAX + 4; i++)
        CHECK(eni_device_manager_scan(&mgr) == ENI_OK);
    CHECK(eni_device_manager_get_device_count(&mgr) == 1);
    CHECK(status_of(0) == ENI_DEVICE_DISCONNECTED);
    eni_device_manager_shutdown(&mgr);
}

/* get_device_info hands out a copy: changing it leaves the manager alone. */
static void test_info_is_a_copy(void)
{
    eni_device_info_t info;
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_scan(&mgr) == ENI_OK);
    CHECK(eni_device_manager_get_device_info(&mgr, 0, &info) == ENI_OK);
    info.status = ENI_DEVICE_CONNECTED;
    info.channel_count = 99;
    strcpy(info.name, "changed");
    CHECK(eni_device_manager_get_device_info(&mgr, 0, &info) == ENI_OK);
    CHECK(info.status == ENI_DEVICE_DISCONNECTED);
    CHECK(info.channel_count == 8);
    CHECK(strcmp(info.name, "eNI Simulator") == 0);
    eni_device_manager_shutdown(&mgr);
}

/* ---- connect / disconnect ----------------------------------------------- */

static void test_connect_disconnect(void)
{
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_scan(&mgr) == ENI_OK);

    CHECK(eni_device_manager_connect(&mgr, 1) == ENI_ERR_NOT_FOUND);
    CHECK(eni_device_manager_connect(&mgr, UINT32_MAX) == ENI_ERR_NOT_FOUND);
    CHECK(status_of(0) == ENI_DEVICE_DISCONNECTED);

    CHECK(eni_device_manager_connect(&mgr, 0) == ENI_OK);
    CHECK(status_of(0) == ENI_DEVICE_CONNECTED);
    CHECK(eni_device_manager_connect(&mgr, 0) == ENI_OK); /* already connected */
    CHECK(status_of(0) == ENI_DEVICE_CONNECTED);

    CHECK(eni_device_manager_disconnect(&mgr, 1) == ENI_ERR_NOT_FOUND);
    CHECK(status_of(0) == ENI_DEVICE_CONNECTED);

    CHECK(eni_device_manager_disconnect(&mgr, 0) == ENI_OK);
    CHECK(status_of(0) == ENI_DEVICE_DISCONNECTED);
    CHECK(eni_device_manager_disconnect(&mgr, 0) == ENI_OK); /* already off */
    CHECK(status_of(0) == ENI_DEVICE_DISCONNECTED);

    /* Connect works again after a disconnect. */
    CHECK(eni_device_manager_connect(&mgr, 0) == ENI_OK);
    CHECK(status_of(0) == ENI_DEVICE_CONNECTED);
    CHECK(eni_device_manager_get_device_count(&mgr) == 1);
    eni_device_manager_shutdown(&mgr);
}

/* A device left in the error state is reconnected by connect and cleared
 * by disconnect. */
static void test_error_state_transitions(void)
{
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_scan(&mgr) == ENI_OK);
    mgr.devices[0].status = ENI_DEVICE_ERROR;
    CHECK(eni_device_manager_disconnect(&mgr, 0) == ENI_OK);
    CHECK(status_of(0) == ENI_DEVICE_DISCONNECTED);

    mgr.devices[0].status = ENI_DEVICE_ERROR;
    CHECK(eni_device_manager_connect(&mgr, 0) == ENI_OK);
    CHECK(status_of(0) == ENI_DEVICE_CONNECTED);
    eni_device_manager_shutdown(&mgr);
}

/* ---- sync start --------------------------------------------------------- */

static void test_sync_start(void)
{
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_scan(&mgr) == ENI_OK);
    CHECK(eni_device_manager_sync_start(&mgr) == ENI_ERR_NOT_FOUND);

    CHECK(eni_device_manager_connect(&mgr, 0) == ENI_OK);
    CHECK(eni_device_manager_sync_start(&mgr) == ENI_OK);
    CHECK(status_of(0) == ENI_DEVICE_CONNECTED); /* sync leaves it connected */

    CHECK(eni_device_manager_disconnect(&mgr, 0) == ENI_OK);
    CHECK(eni_device_manager_sync_start(&mgr) == ENI_ERR_NOT_FOUND);

    /* A device in the error state does not count as connected. */
    mgr.devices[0].status = ENI_DEVICE_ERROR;
    CHECK(eni_device_manager_sync_start(&mgr) == ENI_ERR_NOT_FOUND);
    mgr.devices[0].status = ENI_DEVICE_CONNECTING;
    CHECK(eni_device_manager_sync_start(&mgr) == ENI_ERR_NOT_FOUND);
    eni_device_manager_shutdown(&mgr);
}

/* ---- shutdown ----------------------------------------------------------- */

static void test_shutdown(void)
{
    eni_device_info_t info;
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_scan(&mgr) == ENI_OK);
    CHECK(eni_device_manager_connect(&mgr, 0) == ENI_OK);

    eni_device_manager_shutdown(&mgr);
    CHECK(!mgr.initialized);
    CHECK(mgr.device_count == 0);
    CHECK(mgr.devices[0].status == ENI_DEVICE_DISCONNECTED);
    CHECK(eni_device_manager_get_device_count(&mgr) == 0);
    CHECK(eni_device_manager_scan(&mgr) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_connect(&mgr, 0) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_get_device_info(&mgr, 0, &info) == ENI_ERR_INVALID);
    CHECK(eni_device_manager_sync_start(&mgr) == ENI_ERR_INVALID);

    eni_device_manager_shutdown(&mgr); /* second shutdown is a no-op */
    CHECK(!mgr.initialized);

    /* The manager can be initialised and used again. */
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_get_device_count(&mgr) == 0);
    CHECK(eni_device_manager_scan(&mgr) == ENI_OK);
    CHECK(status_of(0) == ENI_DEVICE_DISCONNECTED);
    eni_device_manager_shutdown(&mgr);
}

/* Two managers are independent of each other. */
static void test_two_managers(void)
{
    static eni_device_manager_t other;
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_init(&other) == ENI_OK);
    CHECK(eni_device_manager_scan(&mgr) == ENI_OK);
    CHECK(eni_device_manager_get_device_count(&other) == 0);
    CHECK(eni_device_manager_scan(&other) == ENI_OK);
    CHECK(eni_device_manager_connect(&mgr, 0) == ENI_OK);
    CHECK(other.devices[0].status == ENI_DEVICE_DISCONNECTED);
    CHECK(eni_device_manager_sync_start(&other) == ENI_ERR_NOT_FOUND);
    eni_device_manager_shutdown(&other);
    CHECK(eni_device_manager_sync_start(&mgr) == ENI_OK);
    eni_device_manager_shutdown(&mgr);
}

/* ---- concurrency -------------------------------------------------------- */

#define WORKERS    4
#define ITERATIONS 500

static void *worker(void *arg)
{
    int *errors = (int *)arg;
    for (int i = 0; i < ITERATIONS; i++) {
        eni_device_info_t info;
        if (eni_device_manager_connect(&mgr, 0) != ENI_OK) (*errors)++;
        if (eni_device_manager_get_device_info(&mgr, 0, &info) != ENI_OK) (*errors)++;
        else if (info.status != ENI_DEVICE_CONNECTED &&
                 info.status != ENI_DEVICE_DISCONNECTED &&
                 info.status != ENI_DEVICE_CONNECTING) (*errors)++;
        if (eni_device_manager_get_device_count(&mgr) != 1) (*errors)++;
        if (eni_device_manager_disconnect(&mgr, 0) != ENI_OK) (*errors)++;
    }
    return NULL;
}

static void test_concurrent_connect_disconnect(void)
{
    eni_thread_t threads[WORKERS];
    int errors[WORKERS] = { 0 };
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);
    CHECK(eni_device_manager_scan(&mgr) == ENI_OK);
    for (int i = 0; i < WORKERS; i++)
        CHECK(eni_thread_create(&threads[i], worker, &errors[i]) == ENI_OK);
    for (int i = 0; i < WORKERS; i++)
        CHECK(eni_thread_join(&threads[i], NULL) == ENI_OK);
    for (int i = 0; i < WORKERS; i++)
        CHECK(errors[i] == 0);
    /* Every worker ended with a disconnect. */
    CHECK(status_of(0) == ENI_DEVICE_DISCONNECTED);
    CHECK(eni_device_manager_get_device_count(&mgr) == 1);
    eni_device_manager_shutdown(&mgr);
}

int main(void)
{
    printf("=== eNI device manager tests ===\n");

    RUN(test_init);
    RUN(test_uninitialised);
    RUN(test_null);
    RUN(test_no_devices_before_scan);
    RUN(test_scan_finds_simulator);
    RUN(test_rescan_does_not_duplicate);
    RUN(test_info_is_a_copy);
    RUN(test_connect_disconnect);
    RUN(test_error_state_transitions);
    RUN(test_sync_start);
    RUN(test_shutdown);
    RUN(test_two_managers);
    RUN(test_concurrent_connect_disconnect);

    printf("\n=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
