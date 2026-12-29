// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// The C headers can be included from C++: one call per header, so that a
// declaration without C linkage fails to link.

#include <cstdio>
#include <cstring>

#include "eni/common.h"

static int failures = 0;

static void expect(bool ok, const char *what)
{
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

int main()
{
    static eni_policy_engine_t policy;
    static eni_tool_registry_t tools;
    static eni_config_t        config;
    static eni_event_t         event;
    static eni_provider_t      provider;

    expect(std::strcmp(eni_status_str(ENI_OK), "OK") == 0, "types.h");
    expect(eni_event_init(&event, ENI_EVENT_INTENT, "cpp") == ENI_OK, "event.h");
    expect(eni_policy_init(&policy) == ENI_OK, "policy.h");
    expect(eni_tool_registry_init(&tools) == ENI_OK, "tool_call.h");
    expect(eni_config_load_defaults(&config, ENI_VARIANT_MIN) == ENI_OK, "config.h");
    expect(eni_provider_start(&provider) == ENI_ERR_INVALID, "provider_contract.h");
    eni_log_set_level(ENI_LOG_ERROR);
    ENI_LOG_INFO("cpp", "not printed");
    expect(true, "log.h");
    return failures > 0 ? 1 : 0;
}
