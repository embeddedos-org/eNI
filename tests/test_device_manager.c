// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Device manager: scanning again must not drop a connected device.

#include "eni/device_manager.h"
#include <stdio.h>

static int failures;

#define CHECK(cond)                                            \
    do {                                                       \
        if (!(cond)) {                                         \
            printf("  FAIL line %d: %s\n", __LINE__, #cond);   \
            failures++;                                        \
        }                                                      \
    } while (0)

static eni_device_status_t status_of(const eni_device_manager_t *mgr, uint32_t index)
{
    eni_device_info_t info = { .status = ENI_DEVICE_ERROR };
    CHECK(eni_device_manager_get_device_info(mgr, index, &info) == ENI_OK);
    return info.status;
}

static void test_scan_finds_a_disconnected_device(eni_device_manager_t *mgr)
{
    printf("first scan finds a disconnected device\n");
    CHECK(eni_device_manager_scan(mgr) == ENI_OK);
    CHECK(eni_device_manager_get_device_count(mgr) == 1);
    CHECK(status_of(mgr, 0) == ENI_DEVICE_DISCONNECTED);
    CHECK(eni_device_manager_sync_start(mgr) == ENI_ERR_NOT_FOUND);
}

static void test_rescan_keeps_connected_device(eni_device_manager_t *mgr)
{
    printf("rescan keeps a connected device connected\n");
    CHECK(eni_device_manager_connect(mgr, 0) == ENI_OK);
    CHECK(eni_device_manager_scan(mgr) == ENI_OK);
    CHECK(eni_device_manager_get_device_count(mgr) == 1);
    CHECK(status_of(mgr, 0) == ENI_DEVICE_CONNECTED);
}

static void test_sync_start_after_rescan(eni_device_manager_t *mgr)
{
    printf("sync_start works after a rescan\n");
    CHECK(eni_device_manager_sync_start(mgr) == ENI_OK);
}

static void test_rescan_keeps_disconnected_device(eni_device_manager_t *mgr)
{
    printf("rescan does not reconnect a disconnected device\n");
    CHECK(eni_device_manager_disconnect(mgr, 0) == ENI_OK);
    CHECK(eni_device_manager_scan(mgr) == ENI_OK);
    CHECK(status_of(mgr, 0) == ENI_DEVICE_DISCONNECTED);
}

int main(void)
{
    eni_device_manager_t mgr;
    CHECK(eni_device_manager_init(&mgr) == ENI_OK);

    test_scan_finds_a_disconnected_device(&mgr);
    test_rescan_keeps_connected_device(&mgr);
    test_sync_start_after_rescan(&mgr);
    test_rescan_keeps_disconnected_device(&mgr);

    eni_device_manager_shutdown(&mgr);
    printf("%s: %d failed check(s)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
