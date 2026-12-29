// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: common/feedback/src/feedback_loop.c — minimum interval between stimuli

#include <stdio.h>
#include "eni/feedback_loop.h"

static int failures = 0;

static void expect(int ok, const char *what)
{
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

static const eni_fl_config_t base_config = {
    .enabled_modalities = {1, 1, 1, 1},
    .max_electrical_ma = 1.0f,
    .min_interval_ms = 100,
    .safety_interlock = 1,
};

int main(void)
{
    static const eni_fl_command_t cmd = { .modality = ENI_FL_HAPTIC };
    eni_fl_controller_t ctrl;

    /* The first stimulus at time 0, as with a clock that starts at 0 */
    expect(eni_fl_init(&ctrl, &base_config) == 0, "init with a 100 ms interval");
    expect(eni_fl_send(&ctrl, &cmd, 0) == 0, "first stimulus at 0 is allowed");
    expect(eni_fl_send(&ctrl, &cmd, 1) == -3, "1 us after it is refused");
    expect(eni_fl_send(&ctrl, &cmd, 99999) == -3, "99.999 ms after it is refused");
    expect(eni_fl_send(&ctrl, &cmd, 100000) == 0, "100 ms after it is allowed");

    eni_fl_reset(&ctrl);
    expect(eni_fl_send(&ctrl, &cmd, 100001) == 0, "first stimulus after a reset is allowed");

    eni_fl_reset(&ctrl);
    expect(eni_fl_send(&ctrl, &cmd, 5000000) == 0, "stimulus at 5 s");
    expect(eni_fl_send(&ctrl, &cmd, 4990000) == -3, "a clock that went back is refused");
    expect(eni_fl_send(&ctrl, &cmd, 5100000) == 0, "and works again after the interval");
    return failures > 0 ? 1 : 0;
}
