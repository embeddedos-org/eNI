// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// The ENI-Min and ENI-Framework headers can be used from C++: one call per
// header, so that a declaration without C linkage fails to link.

#include <cstdio>

#ifdef ENI_TEST_MIN
#include "eni_min/service.h"
#endif
#ifdef ENI_TEST_FRAMEWORK
#include "eni_fw/service.h"
#endif

static int failures = 0;

static void expect(bool ok, const char *what)
{
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

int main()
{
#ifdef ENI_TEST_MIN
    static eni_min_normalizer_t  normalizer;
    static eni_min_filter_t      filter;
    static eni_min_mapper_t      mapper;
    static eni_min_tool_bridge_t bridge;

    expect(eni_min_input_connect(nullptr) == ENI_ERR_INVALID, "eni_min/input.h");
    expect(eni_min_normalizer_init(&normalizer, ENI_MODE_INTENT) == ENI_OK, "eni_min/normalizer.h");
    expect(eni_min_filter_init(&filter, 0.8f, 100) == ENI_OK, "eni_min/filter.h");
    expect(eni_min_mapper_init(&mapper) == ENI_OK, "eni_min/mapper.h");
    expect(eni_min_tool_bridge_init(&bridge, nullptr) == ENI_OK, "eni_min/tool_bridge.h");
    expect(eni_min_service_tick(nullptr) == ENI_ERR_INVALID, "eni_min/service.h");
#ifdef ENI_HAS_DSP
    expect(eni_min_signal_processor_init(nullptr, 256, 256, 100.0f) == ENI_ERR_INVALID,
           "eni_min/signal_processor.h");
#endif
#ifdef ENI_HAS_DECODER
    expect(eni_min_decoder_init(nullptr, nullptr, nullptr) == ENI_ERR_INVALID, "eni_min/decoder.h");
#endif
#ifdef ENI_HAS_STIMULATOR
    expect(eni_min_feedback_init(nullptr, nullptr, 1.0f, 100) == ENI_ERR_INVALID, "eni_min/feedback.h");
#endif
#endif

#ifdef ENI_TEST_FRAMEWORK
    static eni_fw_provider_manager_t  providers;
    static eni_fw_router_t            router;
    static eni_fw_orchestrator_t      orchestrator;
    static eni_fw_connector_manager_t connectors;
    static eni_fw_observability_t     observability;

    expect(eni_fw_provider_manager_init(&providers) == ENI_OK, "eni_fw/provider_manager.h");
    expect(eni_fw_router_init(&router) == ENI_OK, "eni_fw/router.h");
    expect(eni_fw_orchestrator_init(&orchestrator, nullptr, &router) == ENI_OK, "eni_fw/orchestrator.h");
    expect(eni_fw_connector_manager_init(&connectors) == ENI_OK, "eni_fw/connectors.h");
    expect(eni_fw_observability_init(&observability, true, true, false) == ENI_OK, "eni_fw/observability.h");
    expect(eni_fw_service_tick(nullptr) == ENI_ERR_INVALID, "eni_fw/service.h");
#endif
    return failures > 0 ? 1 : 0;
}
