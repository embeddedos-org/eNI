// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: common/feedback/src/feedback_loop.c — electrical amplitude limits

#include <stdio.h>
#include <math.h>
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

static int send_ma(eni_fl_controller_t *ctrl, float amplitude_ma)
{
    eni_fl_command_t cmd = { .modality = ENI_FL_ELECTRICAL };
    cmd.params.electrical.amplitude_ma = amplitude_ma;
    eni_fl_reset(ctrl); /* no rate limit between the cases */
    return eni_fl_send(ctrl, &cmd, 1000000);
}

int main(void)
{
    eni_fl_controller_t ctrl;
    eni_fl_config_t config = base_config;

    expect(eni_fl_init(&ctrl, &config) == 0, "init with a 1 mA ceiling");
    expect(send_ma(&ctrl, 0.0f) == 0, "0 mA is allowed");
    expect(send_ma(&ctrl, 1.0f) == 0, "the ceiling itself is allowed");
    expect(send_ma(&ctrl, 1.1f) == -2, "above the ceiling is refused");
    expect(send_ma(&ctrl, -0.1f) == -2, "a negative amplitude is refused");
    expect(send_ma(&ctrl, NAN) == -2, "a NaN amplitude is refused");

    config.max_electrical_ma = NAN;
    expect(eni_fl_init(&ctrl, &config) == -1, "a NaN ceiling is refused");
    eni_fl_command_t cmd = { .modality = ENI_FL_ELECTRICAL };
    cmd.params.electrical.amplitude_ma = 0.5f;
    expect(eni_fl_send(&ctrl, &cmd, 1000000) == -1, "and the controller does not send after that");
    return failures > 0 ? 1 : 0;
}
