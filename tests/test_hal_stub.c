// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: common/hal/src — the stub backend, used through the public header

#include <stdio.h>
#include "eni/hal.h"

static int failures = 0;

static void expect(int ok, const char *what)
{
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

int main(void)
{
    eni_hal_t hal;
    uint16_t adc = 123;

    expect(eni_hal_init(&hal) == ENI_HAL_OK, "init");
    expect(eni_hal_register_stub(&hal) == ENI_HAL_OK, "register the stub");
    expect(eni_hal_register(&hal, &eni_hal_stub_ops, NULL) == ENI_HAL_OK, "register its ops table");
    expect(eni_hal_adc_read(&hal, 0, &adc) == ENI_HAL_OK && adc == 0, "read through the stub");
    return failures > 0 ? 1 : 0;
}
