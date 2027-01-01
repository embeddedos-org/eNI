# Disable static analysis for test code — clang-tidy --warnings-as-errors
# prevents test binaries from compiling, causing "Not Run" in ctest.
set(CMAKE_C_CPPCHECK "")
set(CMAKE_C_CLANG_TIDY "")

# Tests put side-effecting calls inside assert() (e.g. assert(init(...) == ENI_OK));
# -DNDEBUG from Release flags compiled them out, so keep asserts live in every build type.
foreach(cfg RELEASE RELWITHDEBINFO MINSIZEREL)
    string(REGEX REPLACE "(^| )[-/]DNDEBUG( |$)" " " CMAKE_C_FLAGS_${cfg} "${CMAKE_C_FLAGS_${cfg}}")
endforeach()

add_executable(eni_test_common test_common.c)
target_link_libraries(eni_test_common PRIVATE eni_common)
add_test(NAME eni_common_tests COMMAND eni_test_common)
set_tests_properties(eni_common_tests PROPERTIES LABELS "unit")
eni_add_memcheck_target(eni_test_common)

add_executable(eni_test_min test_min.c)
target_link_libraries(eni_test_min PRIVATE eni_common eni_min)
add_test(NAME eni_min_tests COMMAND eni_test_min)
set_tests_properties(eni_min_tests PROPERTIES LABELS "unit")
eni_add_memcheck_target(eni_test_min)

add_executable(eni_test_framework test_framework.c)
target_link_libraries(eni_test_framework PRIVATE eni_common eni_framework)
add_test(NAME eni_framework_tests COMMAND eni_test_framework)
set_tests_properties(eni_framework_tests PROPERTIES LABELS "unit")
eni_add_memcheck_target(eni_test_framework)

# The runtime headers must also work in a C++ program. Skipped without a C++ compiler.
include(CheckLanguage)
check_language(CXX)
if(CMAKE_CXX_COMPILER)
    enable_language(CXX)
    add_executable(eni_test_runtime_headers_cpp test_runtime_headers_cpp.cpp)
    set_target_properties(eni_test_runtime_headers_cpp PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON)
    if(TARGET eni_min)
        target_compile_definitions(eni_test_runtime_headers_cpp PRIVATE ENI_TEST_MIN)
        target_link_libraries(eni_test_runtime_headers_cpp PRIVATE eni_min)
    endif()
    if(TARGET eni_framework)
        target_compile_definitions(eni_test_runtime_headers_cpp PRIVATE ENI_TEST_FRAMEWORK)
        target_link_libraries(eni_test_runtime_headers_cpp PRIVATE eni_framework)
    endif()
    add_test(NAME eni_runtime_headers_cpp_tests COMMAND eni_test_runtime_headers_cpp)
    set_tests_properties(eni_runtime_headers_cpp_tests PROPERTIES LABELS "unit")
endif()

# test_fw_bandpass: framework signal processor band-pass response
if(ENI_BUILD_DSP)
    add_executable(eni_test_fw_bandpass test_fw_bandpass.c)
    target_link_libraries(eni_test_fw_bandpass PRIVATE eni_common eni_framework)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_fw_bandpass PRIVATE m)
    endif()
    add_test(NAME eni_fw_bandpass_tests COMMAND eni_test_fw_bandpass)
    set_tests_properties(eni_fw_bandpass_tests PROPERTIES LABELS "unit")
endif()

# test_fw_decoder_ensemble: framework ensemble decoder, members with different class orders
if(ENI_BUILD_DECODER)
    add_executable(eni_test_fw_decoder_ensemble test_fw_decoder_ensemble.c)
    target_link_libraries(eni_test_fw_decoder_ensemble PRIVATE eni_common eni_framework)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_fw_decoder_ensemble PRIVATE m)
    endif()
    add_test(NAME eni_fw_decoder_ensemble_tests COMMAND eni_test_fw_decoder_ensemble)
    set_tests_properties(eni_fw_decoder_ensemble_tests PROPERTIES LABELS "unit")
endif()

add_executable(eni_test_providers test_providers.c)
target_link_libraries(eni_test_providers PRIVATE eni_common eni_providers)
add_test(NAME eni_provider_tests COMMAND eni_test_providers)
set_tests_properties(eni_provider_tests PROPERTIES LABELS "unit")
eni_add_memcheck_target(eni_test_providers)

# --- test_event: Event system ---
add_executable(eni_test_event test_event.c)
target_link_libraries(eni_test_event PRIVATE eni_common)
add_test(NAME eni_event_tests COMMAND eni_test_event)
set_tests_properties(eni_event_tests PROPERTIES LABELS "unit")
eni_add_memcheck_target(eni_test_event)

# --- test_policy: Policy engine ---
add_executable(eni_test_policy test_policy.c)
target_link_libraries(eni_test_policy PRIVATE eni_common)
add_test(NAME eni_policy_tests COMMAND eni_test_policy)
set_tests_properties(eni_policy_tests PROPERTIES LABELS "unit")
eni_add_memcheck_target(eni_test_policy)

# --- test_neuralink: Neuralink provider ---
add_executable(eni_test_neuralink test_neuralink.c)
target_link_libraries(eni_test_neuralink PRIVATE eni_common eni_providers)
add_test(NAME eni_neuralink_tests COMMAND eni_test_neuralink)
set_tests_properties(eni_neuralink_tests PROPERTIES LABELS "unit")
eni_add_memcheck_target(eni_test_neuralink)

# --- test_filter: Min filter ---
add_executable(eni_test_filter test_filter.c)
target_link_libraries(eni_test_filter PRIVATE eni_common eni_min)
add_test(NAME eni_filter_tests COMMAND eni_test_filter)
set_tests_properties(eni_filter_tests PROPERTIES LABELS "unit")
eni_add_memcheck_target(eni_test_filter)

# --- test_normalizer: Min normalizer ---
add_executable(eni_test_normalizer test_normalizer.c)
target_link_libraries(eni_test_normalizer PRIVATE eni_common eni_min)
add_test(NAME eni_normalizer_tests COMMAND eni_test_normalizer)
set_tests_properties(eni_normalizer_tests PROPERTIES LABELS "unit")
eni_add_memcheck_target(eni_test_normalizer)

# --- BCI Feature Tests ---

# test_event_feedback: Feedback event types
add_executable(eni_test_event_feedback test_event_feedback.c)
target_link_libraries(eni_test_event_feedback PRIVATE eni_common)
add_test(NAME eni_event_feedback_tests COMMAND eni_test_event_feedback)
set_tests_properties(eni_event_feedback_tests PROPERTIES LABELS "unit")

# test_provider_eeg: EEG non-invasive provider
if(ENI_PROVIDER_EEG)
    add_executable(eni_test_provider_eeg test_provider_eeg.c)
    target_link_libraries(eni_test_provider_eeg PRIVATE eni_common eni_providers)
    add_test(NAME eni_provider_eeg_tests COMMAND eni_test_provider_eeg)
    set_tests_properties(eni_provider_eeg_tests PROPERTIES LABELS "unit")
endif()

# test_hal: HAL registry, dispatch and stub backend. No library builds
# common/hal/src, so the sources are compiled into the test.
add_executable(eni_test_hal
    test_hal.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/hal/src/hal.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/hal/src/hal_stub.c)
target_include_directories(eni_test_hal PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/hal/include)
add_test(NAME eni_hal_tests COMMAND eni_test_hal)
set_tests_properties(eni_hal_tests PROPERTIES LABELS "unit")

# ============================================================
# Coverage Improvement Tests
# ============================================================

# test_fw_decoder: Decoder (energy + nn) tests
if(ENI_BUILD_DECODER)
    add_executable(eni_test_fw_decoder test_fw_decoder.c)
    target_link_libraries(eni_test_fw_decoder PRIVATE eni_common)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_fw_decoder PRIVATE m)
    endif()
    add_test(NAME eni_fw_decoder_tests COMMAND eni_test_fw_decoder)
    set_tests_properties(eni_fw_decoder_tests PROPERTIES LABELS "unit")
endif()

# test_fw_feedback: Feedback controller tests
if(ENI_BUILD_STIMULATOR)
    add_executable(eni_test_fw_feedback test_fw_feedback.c)
    target_link_libraries(eni_test_fw_feedback PRIVATE eni_common eni_framework)
    add_test(NAME eni_fw_feedback_tests COMMAND eni_test_fw_feedback)
    set_tests_properties(eni_fw_feedback_tests PROPERTIES LABELS "unit")
endif()

# test_fw_router: framework event router rules, capacity and classification
add_executable(eni_test_fw_router test_fw_router.c)
target_link_libraries(eni_test_fw_router PRIVATE eni_common eni_framework)
add_test(NAME eni_fw_router_tests COMMAND eni_test_fw_router)
set_tests_properties(eni_fw_router_tests PROPERTIES LABELS "unit")
eni_add_memcheck_target(eni_test_fw_router)

# test_config_extended: Config loading (KV, JSON, new keys)
add_executable(eni_test_config_extended test_config_extended.c)
target_link_libraries(eni_test_config_extended PRIVATE eni_common)
add_test(NAME eni_config_extended_tests COMMAND eni_test_config_extended)
set_tests_properties(eni_config_extended_tests PROPERTIES LABELS "unit")

# test_onnx_loader_api: ONNX protobuf loader (common/nn). No library builds
# common/nn/src, so compile the source into the test.
if(ENI_BUILD_NN)
    add_executable(eni_test_onnx_loader_api
        test_onnx_loader_api.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/src/onnx_loader.c)
    target_include_directories(eni_test_onnx_loader_api PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/include)
    add_test(NAME eni_onnx_loader_api_tests COMMAND eni_test_onnx_loader_api)
    set_tests_properties(eni_onnx_loader_api_tests PROPERTIES LABELS "unit")
endif()

# test_stream_bus_extended: Stream bus overflow, pop_wait, stats
add_executable(eni_test_stream_bus_extended test_stream_bus_extended.c)
target_link_libraries(eni_test_stream_bus_extended PRIVATE eni_common eni_framework eni_platform)
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(eni_test_stream_bus_extended PRIVATE Threads::Threads)
endif()
add_test(NAME eni_stream_bus_extended_tests COMMAND eni_test_stream_bus_extended)
set_tests_properties(eni_stream_bus_extended_tests PROPERTIES LABELS "unit")

# test_quantized: INT8 linear, quantise, dequantise and conv1d checks
# (common/nn). No library builds common/nn/src, so compile the source
# into the test.
if(ENI_BUILD_NN)
    add_executable(eni_test_quantized
        test_quantized.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/src/quantized.c)
    target_include_directories(eni_test_quantized PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/include)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_quantized PRIVATE m)
    endif()
    add_test(NAME eni_quantized_tests COMMAND eni_test_quantized)
    set_tests_properties(eni_quantized_tests PROPERTIES LABELS "unit")
endif()

# test_stim_safety_coverage: Stim safety extended coverage
if(ENI_BUILD_STIMULATOR)
    add_executable(eni_test_stim_safety_coverage test_stim_safety_coverage.c)
    target_link_libraries(eni_test_stim_safety_coverage PRIVATE eni_common)
    add_test(NAME eni_stim_safety_coverage_tests COMMAND eni_test_stim_safety_coverage)
    set_tests_properties(eni_stim_safety_coverage_tests PROPERTIES LABELS "unit")
endif()

# test_online_learning: online-learning model (common/nn). No library builds
# common/nn/src, so compile the source into the test.
if(ENI_BUILD_NN)
    add_executable(eni_test_online_learning
        test_online_learning.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/src/online_learning.c)
    target_include_directories(eni_test_online_learning PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/include)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_online_learning PRIVATE m)
    endif()
    add_test(NAME eni_online_learning_tests COMMAND eni_test_online_learning)
    set_tests_properties(eni_online_learning_tests PROPERTIES LABELS "unit")
endif()

# test_platform_extended: Platform threading, condvar, atomics
add_executable(eni_test_platform_extended test_platform_extended.c)
target_link_libraries(eni_test_platform_extended PRIVATE eni_common eni_platform)
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(eni_test_platform_extended PRIVATE Threads::Threads)
endif()
add_test(NAME eni_platform_extended_tests COMMAND eni_test_platform_extended)
set_tests_properties(eni_platform_extended_tests PROPERTIES LABELS "unit")

# test_dsp: DSP signal processing
if(ENI_BUILD_DSP)
    add_executable(eni_test_dsp test_dsp.c)
    target_link_libraries(eni_test_dsp PRIVATE eni_common)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_dsp PRIVATE m)
    endif()
    add_test(NAME eni_dsp_tests COMMAND eni_test_dsp)
    set_tests_properties(eni_dsp_tests PROPERTIES LABELS "unit")
endif()

# test_adaptive_filter: LMS, NLMS and RLS filters (common/dsp). No library
# builds common/dsp/src, so compile the source into the test.
if(ENI_BUILD_DSP)
    add_executable(eni_test_adaptive_filter
        test_adaptive_filter.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/dsp/src/adaptive_filter.c)
    target_include_directories(eni_test_adaptive_filter PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/dsp/include)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_adaptive_filter PRIVATE m)
    endif()
    add_test(NAME eni_adaptive_filter_tests COMMAND eni_test_adaptive_filter)
    set_tests_properties(eni_adaptive_filter_tests PROPERTIES LABELS "unit")
endif()

# test_nn: Neural network inference
if(ENI_BUILD_NN)
    add_executable(eni_test_nn test_nn.c)
    target_link_libraries(eni_test_nn PRIVATE eni_common)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_nn PRIVATE m)
    endif()
    add_test(NAME eni_nn_tests COMMAND eni_test_nn)
    set_tests_properties(eni_nn_tests PROPERTIES LABELS "unit")
endif()

# test_cnn_decoder_api: CNN intent decoder (common/nn). No library builds
# common/nn/src, so compile the source into the test.
if(ENI_BUILD_NN)
    add_executable(eni_test_cnn_decoder_api
        test_cnn_decoder_api.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/src/cnn_decoder.c)
    target_include_directories(eni_test_cnn_decoder_api PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/include)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_cnn_decoder_api PRIVATE m)
    endif()
    add_test(NAME eni_cnn_decoder_api_tests COMMAND eni_test_cnn_decoder_api)
    set_tests_properties(eni_cnn_decoder_api_tests PROPERTIES LABELS "unit")
endif()

# test_quant_conv1d: INT8 conv1d padding (common/nn). No library builds
# common/nn/src, so compile the source into the test.
if(ENI_BUILD_NN)
    add_executable(eni_test_quant_conv1d
        test_quant_conv1d.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/src/quantized.c)
    target_include_directories(eni_test_quant_conv1d PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/include)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_quant_conv1d PRIVATE m)
    endif()
    add_test(NAME eni_quant_conv1d_tests COMMAND eni_test_quant_conv1d)
    set_tests_properties(eni_quant_conv1d_tests PROPERTIES LABELS "unit")
endif()

# test_lstm: LSTM cell (common/nn). No library builds
# common/nn/src, so compile the source into the test.
if(ENI_BUILD_NN)
    add_executable(eni_test_lstm
        test_lstm.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/src/lstm.c)
    target_include_directories(eni_test_lstm PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/nn/include)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_lstm PRIVATE m)
    endif()
    add_test(NAME eni_lstm_tests COMMAND eni_test_lstm)
    set_tests_properties(eni_lstm_tests PROPERTIES LABELS "unit")
endif()

# test_decoder: Neural decoder
if(ENI_BUILD_DECODER)
    add_executable(eni_test_decoder test_decoder.c)
    target_link_libraries(eni_test_decoder PRIVATE eni_common)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_decoder PRIVATE m)
    endif()
    add_test(NAME eni_decoder_tests COMMAND eni_test_decoder)
    set_tests_properties(eni_decoder_tests PROPERTIES LABELS "unit")
endif()

# test_stimulator: Simulated stimulator
if(ENI_PROVIDER_STIMULATOR_SIM AND ENI_BUILD_STIMULATOR)
    add_executable(eni_test_stimulator test_stimulator.c)
    target_link_libraries(eni_test_stimulator PRIVATE eni_common eni_providers)
    add_test(NAME eni_stimulator_tests COMMAND eni_test_stimulator)
    set_tests_properties(eni_stimulator_tests PROPERTIES LABELS "unit")
endif()

# test_feedback_loop: multi-modal feedback loop. No library builds
# common/feedback/src, so the source is compiled into the test.
add_executable(eni_test_feedback_loop
    test_feedback_loop.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/feedback/src/feedback_loop.c)
target_include_directories(eni_test_feedback_loop PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/feedback/include)
add_test(NAME eni_feedback_loop_tests COMMAND eni_test_feedback_loop)
set_tests_properties(eni_feedback_loop_tests PROPERTIES LABELS "unit")

# test_stim_safety: Stimulation safety system
if(ENI_BUILD_STIMULATOR)
    add_executable(eni_test_stim_safety test_stim_safety.c)
    target_link_libraries(eni_test_stim_safety PRIVATE eni_common)
    add_test(NAME eni_stim_safety_tests COMMAND eni_test_stim_safety)
    set_tests_properties(eni_stim_safety_tests PROPERTIES LABELS "unit")
endif()

# test_bci_pipeline: End-to-end integration
if(ENI_PROVIDER_EEG AND ENI_BUILD_DSP AND ENI_BUILD_DECODER AND ENI_BUILD_STIMULATOR AND ENI_PROVIDER_STIMULATOR_SIM)
    add_executable(eni_test_bci_pipeline test_bci_pipeline.c)
    target_link_libraries(eni_test_bci_pipeline PRIVATE eni_common eni_providers)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_bci_pipeline PRIVATE m)
    endif()
    add_test(NAME eni_bci_pipeline_tests COMMAND eni_test_bci_pipeline)
    set_tests_properties(eni_bci_pipeline_tests PROPERTIES LABELS "integration")
endif()

# test_feature_fusion: coherence, CSP, normalisation and channel selection
# (common/dsp). No library builds common/dsp/src, so compile the source into
# the test.
if(ENI_BUILD_DSP)
    add_executable(eni_test_feature_fusion
        test_feature_fusion.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/dsp/src/feature_fusion.c)
    target_include_directories(eni_test_feature_fusion PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common/dsp/include)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_feature_fusion PRIVATE m)
    endif()
    add_test(NAME eni_feature_fusion_tests COMMAND eni_test_feature_fusion)
    set_tests_properties(eni_feature_fusion_tests PROPERTIES LABELS "unit")
endif()

# ============================================================
# Phase 5: Extended Tests & Mock Infrastructure
# ============================================================

# Mock library (shared by extended tests)
add_library(eni_test_mocks STATIC mocks/mock_neural_input.c mocks/mock_provider.c)
target_include_directories(eni_test_mocks PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/mocks)
target_link_libraries(eni_test_mocks PUBLIC eni_common)
if(UNIX AND NOT APPLE)
    target_link_libraries(eni_test_mocks PRIVATE m)
endif()

# min/src/decoder.c: ENI-Min decoder wrapper (scripted backend + energy decoder)
if(ENI_BUILD_MIN AND ENI_BUILD_DECODER)
    add_executable(eni_test_min_decoder test_min_decoder.c)
    target_link_libraries(eni_test_min_decoder PRIVATE eni_common eni_min)
    add_test(NAME eni_min_decoder_tests COMMAND eni_test_min_decoder)
    set_tests_properties(eni_min_decoder_tests PROPERTIES LABELS "unit")
endif()

# Extended DSP tests
if(ENI_BUILD_DSP)
    add_executable(eni_test_dsp_extended test_dsp_extended.c)
    target_link_libraries(eni_test_dsp_extended PRIVATE eni_common eni_test_mocks)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_dsp_extended PRIVATE m)
    endif()
    add_test(NAME eni_dsp_extended_tests COMMAND eni_test_dsp_extended)
    set_tests_properties(eni_dsp_extended_tests PROPERTIES LABELS "unit")
endif()

# Extended NN tests
if(ENI_BUILD_NN)
    add_executable(eni_test_nn_extended test_nn_extended.c)
    target_link_libraries(eni_test_nn_extended PRIVATE eni_common eni_test_mocks)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_nn_extended PRIVATE m)
    endif()
    add_test(NAME eni_nn_extended_tests COMMAND eni_test_nn_extended)
    set_tests_properties(eni_nn_extended_tests PROPERTIES LABELS "unit")
endif()

# Extended decoder tests
if(ENI_BUILD_DECODER)
    add_executable(eni_test_decoder_extended test_decoder_extended.c)
    target_link_libraries(eni_test_decoder_extended PRIVATE eni_common eni_test_mocks)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_decoder_extended PRIVATE m)
    endif()
    add_test(NAME eni_decoder_extended_tests COMMAND eni_test_decoder_extended)
    set_tests_properties(eni_decoder_extended_tests PROPERTIES LABELS "unit")
endif()

# Provider lifecycle tests
add_executable(eni_test_provider_lifecycle test_provider_lifecycle.c)
target_link_libraries(eni_test_provider_lifecycle PRIVATE eni_common eni_test_mocks)
add_test(NAME eni_provider_lifecycle_tests COMMAND eni_test_provider_lifecycle)
set_tests_properties(eni_provider_lifecycle_tests PROPERTIES LABELS "unit")

# Extended stim safety tests
if(ENI_BUILD_STIMULATOR)
    add_executable(eni_test_stim_safety_extended test_stim_safety_extended.c)
    target_link_libraries(eni_test_stim_safety_extended PRIVATE eni_common eni_test_mocks)
    add_test(NAME eni_stim_safety_extended_tests COMMAND eni_test_stim_safety_extended)
    set_tests_properties(eni_stim_safety_extended_tests PROPERTIES LABELS "unit")
endif()

# min/src/input.c: ENI-Min input stage (scripted provider + simulator)
if(ENI_BUILD_MIN)
    add_executable(eni_test_min_input test_min_input.c)
    target_link_libraries(eni_test_min_input PRIVATE eni_common eni_min eni_providers)
    if(ENI_PROVIDER_SIMULATOR)
        target_compile_definitions(eni_test_min_input PRIVATE ENI_TEST_HAS_SIMULATOR)
    endif()
    add_test(NAME eni_min_input_tests COMMAND eni_test_min_input)
    set_tests_properties(eni_min_input_tests PROPERTIES LABELS "unit")
endif()

# Full pipeline integration test
if(ENI_BUILD_DSP AND ENI_BUILD_DECODER AND ENI_BUILD_STIMULATOR)
    add_executable(eni_test_full_pipeline integration/test_full_pipeline.c)
    target_link_libraries(eni_test_full_pipeline PRIVATE eni_common eni_providers eni_test_mocks)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_full_pipeline PRIVATE m)
    endif()
    add_test(NAME eni_full_pipeline_tests COMMAND eni_test_full_pipeline)
    set_tests_properties(eni_full_pipeline_tests PROPERTIES LABELS "integration")
endif()

# ============================================================
# Phase 7: World-Class Upgrade Tests
# ============================================================

# JSON parser tests
add_executable(eni_test_json test_json.c)
target_link_libraries(eni_test_json PRIVATE eni_common)
add_test(NAME eni_json_tests COMMAND eni_test_json)
set_tests_properties(eni_json_tests PROPERTIES LABELS "unit")

# Recovery (exponential backoff) tests
add_executable(eni_test_recovery test_recovery.c)
target_link_libraries(eni_test_recovery PRIVATE eni_common eni_platform)
add_test(NAME eni_recovery_tests COMMAND eni_test_recovery)
set_tests_properties(eni_recovery_tests PROPERTIES LABELS "unit")

# Thread safety tests
add_executable(eni_test_thread_safety test_thread_safety.c)
target_link_libraries(eni_test_thread_safety PRIVATE eni_common eni_framework eni_platform)
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(eni_test_thread_safety PRIVATE Threads::Threads)
endif()
add_test(NAME eni_thread_safety_tests COMMAND eni_test_thread_safety)
set_tests_properties(eni_thread_safety_tests PROPERTIES LABELS "unit")

# test_device_manager_api: device manager scan, connect, sync and shutdown
add_executable(eni_test_device_manager_api test_device_manager_api.c)
target_link_libraries(eni_test_device_manager_api PRIVATE eni_common eni_platform)
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(eni_test_device_manager_api PRIVATE Threads::Threads)
endif()
add_test(NAME eni_device_manager_api_tests COMMAND eni_test_device_manager_api)
set_tests_properties(eni_device_manager_api_tests PROPERTIES LABELS "unit")

# Data format tests (EDF+, BDF+, XDF, annotations)
if(ENI_BUILD_DATA_FORMATS)
    add_executable(eni_test_data_formats test_data_formats.c)
    target_link_libraries(eni_test_data_formats PRIVATE eni_common eni_platform)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_data_formats PRIVATE m)
    endif()
    add_test(NAME eni_data_format_tests COMMAND eni_test_data_formats)
    set_tests_properties(eni_data_format_tests PROPERTIES LABELS "unit")

    add_executable(eni_test_player test_player.c)
    target_link_libraries(eni_test_player PRIVATE eni_common eni_platform)
    add_test(NAME eni_player_tests COMMAND eni_test_player)
    set_tests_properties(eni_player_tests PROPERTIES LABELS "unit")
endif()

# Session, calibration, profile tests
if(ENI_BUILD_SESSION)
    add_executable(eni_test_session_calibration test_session_calibration.c)
    target_link_libraries(eni_test_session_calibration PRIVATE eni_common eni_platform)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_session_calibration PRIVATE m)
    endif()
    add_test(NAME eni_session_calibration_tests COMMAND eni_test_session_calibration)
    set_tests_properties(eni_session_calibration_tests PROPERTIES LABELS "unit")
endif()

# ============================================================
# Coverage Gap Tests — types.c, log.c, event.c, policy.c
# ============================================================

# types.c: all eni_status_str branches + eni_timestamp_now
add_executable(eni_test_types_coverage test_types_coverage.c)
target_link_libraries(eni_test_types_coverage PRIVATE eni_common)
add_test(NAME eni_types_coverage_tests COMMAND eni_test_types_coverage)
set_tests_properties(eni_types_coverage_tests PROPERTIES LABELS "unit")

# log.c: all log levels, filtering, output redirect, null module
add_executable(eni_test_log_coverage test_log_coverage.c)
target_link_libraries(eni_test_log_coverage PRIVATE eni_common)
add_test(NAME eni_log_coverage_tests COMMAND eni_test_log_coverage)
set_tests_properties(eni_log_coverage_tests PROPERTIES LABELS "unit")

# event.c: eni_event_print all branches, overflow, null/long inputs
add_executable(eni_test_event_coverage test_event_coverage.c)
target_link_libraries(eni_test_event_coverage PRIVATE eni_common)
add_test(NAME eni_event_coverage_tests COMMAND eni_test_event_coverage)
set_tests_properties(eni_event_coverage_tests PROPERTIES LABELS "unit")

# xdf.c: XDF stream headers, samples, clock offsets, limits, error paths
if(ENI_BUILD_DATA_FORMATS)
    add_executable(eni_test_xdf test_xdf.c)
    target_link_libraries(eni_test_xdf PRIVATE eni_common)
    add_test(NAME eni_xdf_tests COMMAND eni_test_xdf)
    set_tests_properties(eni_xdf_tests PROPERTIES LABELS "unit")
endif()

# policy.c: eni_policy_dump all branches, overflow, long action, null guards
add_executable(eni_test_policy_coverage test_policy_coverage.c)
target_link_libraries(eni_test_policy_coverage PRIVATE eni_common)
add_test(NAME eni_policy_coverage_tests COMMAND eni_test_policy_coverage)
set_tests_properties(eni_policy_coverage_tests PROPERTIES LABELS "unit")

# bdf.c: BDF+ round trip, 24-bit samples, header fields, error paths
if(ENI_BUILD_DATA_FORMATS)
    add_executable(eni_test_bdf test_bdf.c)
    target_link_libraries(eni_test_bdf PRIVATE eni_common)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_bdf PRIVATE m)
    endif()
    add_test(NAME eni_bdf_tests COMMAND eni_test_bdf)
    set_tests_properties(eni_bdf_tests PROPERTIES LABELS "unit")
endif()

# ============================================================
# Integration Tests: End-to-End Workflows
# ============================================================

# Calibration + Session lifecycle integration test
if(ENI_BUILD_SESSION)
    add_executable(eni_test_calibration_session integration/test_calibration_session.c)
    target_link_libraries(eni_test_calibration_session PRIVATE eni_common eni_platform)
    if(UNIX)
        find_package(Threads REQUIRED)
        target_link_libraries(eni_test_calibration_session PRIVATE Threads::Threads)
    endif()
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_calibration_session PRIVATE m)
    endif()
    add_test(NAME eni_calibration_session_tests COMMAND eni_test_calibration_session)
    set_tests_properties(eni_calibration_session_tests PROPERTIES LABELS "integration")
    if(WIN32)
        set_tests_properties(eni_calibration_session_tests PROPERTIES
            WILL_FAIL TRUE
            DISABLED TRUE
        )
    endif()
endif()

# eni_format.c: native format round trip, chunk layout, skipped chunks, error paths
if(ENI_BUILD_DATA_FORMATS)
    add_executable(eni_test_eni_format test_eni_format.c)
    target_link_libraries(eni_test_eni_format PRIVATE eni_common)
    add_test(NAME eni_eni_format_tests COMMAND eni_test_eni_format)
    set_tests_properties(eni_eni_format_tests PROPERTIES LABELS "unit")
endif()

# Minimal session debug test (always builds)
if(ENI_BUILD_SESSION)
    add_executable(eni_test_mini_session test_mini_session.c)
    target_link_libraries(eni_test_mini_session PRIVATE eni_common eni_platform)
    if(UNIX)
        find_package(Threads REQUIRED)
        target_link_libraries(eni_test_mini_session PRIVATE Threads::Threads)
    endif()
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_mini_session PRIVATE m)
    endif()
    add_test(NAME eni_mini_session_tests COMMAND eni_test_mini_session)
    set_tests_properties(eni_mini_session_tests PROPERTIES LABELS "unit")
endif()

# test_profile: user profile init, channel calibration, save/load round trip
if(ENI_BUILD_SESSION)
    add_executable(eni_test_profile test_profile.c)
    target_link_libraries(eni_test_profile PRIVATE eni_common eni_platform)
    add_test(NAME eni_profile_tests COMMAND eni_test_profile)
    set_tests_properties(eni_profile_tests PROPERTIES LABELS "unit")
endif()

# ============================================================
# Stress Tests: Concurrency & Multi-Device
# ============================================================

# Multi-device sync, concurrent calibration, thread contention
if(ENI_BUILD_SESSION)
    add_executable(eni_test_concurrent_stress stress/test_concurrent_stress.c)
    target_link_libraries(eni_test_concurrent_stress PRIVATE eni_common eni_framework eni_platform)
    if(UNIX)
        find_package(Threads REQUIRED)
        target_link_libraries(eni_test_concurrent_stress PRIVATE Threads::Threads)
    endif()
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_concurrent_stress PRIVATE m)
    endif()
    add_test(NAME eni_concurrent_stress_tests COMMAND eni_test_concurrent_stress)
    set_tests_properties(eni_concurrent_stress_tests PROPERTIES
        LABELS "stress"
        TIMEOUT 120
    )
endif()

# test_fw_signal_processor: framework signal processor config, lifecycle and features
if(ENI_BUILD_DSP)
    add_executable(eni_test_fw_signal_processor test_fw_signal_processor.c)
    target_link_libraries(eni_test_fw_signal_processor PRIVATE eni_common eni_framework)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_fw_signal_processor PRIVATE m)
    endif()
    add_test(NAME eni_fw_signal_processor_tests COMMAND eni_test_fw_signal_processor)
    set_tests_properties(eni_fw_signal_processor_tests PROPERTIES LABELS "unit")
endif()

# ============================================================
# CLI end-to-end: neural intent -> tool -> simulated effector
# ============================================================

if(ENI_BUILD_CLI)
    function(eni_add_cli_test name)
        cmake_parse_arguments(T "" "ARGS;EXPECT_EXIT;REQUIRE;FORBID;POSITIVE" "" ${ARGN})
        set(cmd ${CMAKE_COMMAND} "-DENI_CLI=$<TARGET_FILE:eni>"
                "-DCLI_ARGS=${T_ARGS}" "-DEXPECT_EXIT=${T_EXPECT_EXIT}")
        foreach(k REQUIRE FORBID POSITIVE)
            if(DEFINED T_${k})
                list(APPEND cmd "-D${k}=${T_${k}}")
            endif()
        endforeach()
        list(APPEND cmd -P ${CMAKE_CURRENT_SOURCE_DIR}/integration/cli_check.cmake)
        add_test(NAME ${name} COMMAND ${cmd})
        set_tests_properties(${name} PROPERTIES LABELS "integration")
    endfunction()

    set(ENI_CLI_NO_RUN "ENI-(Min|Framework) running")

    eni_add_cli_test(eni_cli_run_fw_executes_tools
        ARGS "run-fw" EXPECT_EXIT zero
        REQUIRE "\\[effector\\] #1 [a-z.]+ via move_left -> cursor=\\(40,50\\)"
        FORBID "tool not found|dispatch failed"
        POSITIVE "\\[orchestrator\\] executed=([0-9]+)")
    eni_add_cli_test(eni_cli_run_fw_metrics_count_executions
        ARGS "run-fw" EXPECT_EXIT zero
        POSITIVE "\\[metrics\\] ingested=[0-9]+ routed=[0-9]+ executed=([0-9]+)")
    eni_add_cli_test(eni_cli_run_min_executes_tools
        ARGS "run-min" EXPECT_EXIT zero
        REQUIRE "\\[effector\\] final cursor=\\([0-9]+,[0-9]+\\)"
        FORBID "tool not found|no mapping"
        POSITIVE "\\[eni-min\\] state=running processed=[0-9]+ filtered=[0-9]+ executed=([0-9]+)")
    # The simulator's first intent (tick 3) has confidence 0.75 < min_confidence 0.80.
    eni_add_cli_test(eni_cli_run_min_5_ticks_below_threshold
        ARGS "run-min 5" EXPECT_EXIT zero
        REQUIRE "processed=1 filtered=1 executed=0")

    eni_add_cli_test(eni_cli_rejects_unknown_option
        ARGS "run-min --bogus" EXPECT_EXIT nonzero
        REQUIRE "unknown option: --bogus" FORBID "${ENI_CLI_NO_RUN}")
    eni_add_cli_test(eni_cli_run_min_rejects_model
        ARGS "run-min --model=model.bin" EXPECT_EXIT nonzero
        REQUIRE "run-min does not support --model" FORBID "${ENI_CLI_NO_RUN}")
    eni_add_cli_test(eni_cli_run_min_rejects_decoder_without_eeg
        ARGS "run-min --decoder=energy" EXPECT_EXIT nonzero
        REQUIRE "run-min does not support --decoder" FORBID "${ENI_CLI_NO_RUN}")
    eni_add_cli_test(eni_cli_run_fw_rejects_eeg
        ARGS "run-fw --eeg" EXPECT_EXIT nonzero
        REQUIRE "run-fw does not support --eeg" FORBID "${ENI_CLI_NO_RUN}")
    eni_add_cli_test(eni_cli_run_fw_rejects_decoder
        ARGS "run-fw --decoder=nn" EXPECT_EXIT nonzero
        REQUIRE "run-fw does not support --decoder" FORBID "${ENI_CLI_NO_RUN}")
    eni_add_cli_test(eni_cli_run_fw_rejects_model
        ARGS "run-fw --model=model.bin" EXPECT_EXIT nonzero
        REQUIRE "run-fw does not support --model" FORBID "${ENI_CLI_NO_RUN}")

    if(ENI_PROVIDER_EEG AND ENI_BUILD_DSP AND ENI_BUILD_DECODER)
        foreach(dec energy nn)
            eni_add_cli_test(eni_cli_run_min_eeg_${dec}
                ARGS "run-min --eeg --decoder=${dec}" EXPECT_EXIT zero
                REQUIRE "executed=[1-9][0-9]*"
                FORBID "tool not found|no mapping"
                POSITIVE "\\[decoder\\] type=${dec} decoded=([0-9]+)")
        endforeach()
        eni_add_cli_test(eni_cli_run_min_rejects_unknown_decoder
            ARGS "run-min --eeg --decoder=bogus" EXPECT_EXIT nonzero
            REQUIRE "unknown decoder 'bogus'" FORBID "${ENI_CLI_NO_RUN}")
    endif()

    if(ENI_BUILD_STIMULATOR AND ENI_PROVIDER_STIMULATOR_SIM)
        eni_add_cli_test(eni_cli_run_min_feedback
            ARGS "run-min --feedback" EXPECT_EXIT zero
            REQUIRE "stimulate: type=haptic"
            POSITIVE "\\[feedback\\] stimulations=([0-9]+)")
        eni_add_cli_test(eni_cli_run_fw_feedback
            ARGS "run-fw --feedback" EXPECT_EXIT zero
            REQUIRE "stimulate: type=haptic"
            POSITIVE "\\[feedback\\] evaluations=[0-9]+ delivered=([0-9]+)")
    endif()
endif()

# test_sim_api: simulation clock, EEG and BCI generators (sim/). ENI_BUILD_SIM
# is OFF by default, so this only builds with -DENI_BUILD_SIM=ON.
if(ENI_BUILD_SIM)
    add_executable(eni_test_sim_api test_sim_api.c)
    target_link_libraries(eni_test_sim_api PRIVATE eni_sim)
    if(UNIX AND NOT APPLE)
        target_link_libraries(eni_test_sim_api PRIVATE m)
    endif()
    add_test(NAME eni_sim_api_tests COMMAND eni_test_sim_api)
    set_tests_properties(eni_sim_api_tests PROPERTIES LABELS "unit")
endif()

# EIPC streaming integration (opt-in; built with -DENI_BUILD_EIPC_STREAM=ON)
if(ENI_BUILD_EIPC_STREAM)
    add_executable(eni_test_eipc_stream test_eipc_stream.c)
    target_link_libraries(eni_test_eipc_stream PRIVATE eni_eipc_stream)
    add_test(NAME eni_eipc_stream_tests COMMAND eni_test_eipc_stream)
    set_tests_properties(eni_eipc_stream_tests PROPERTIES LABELS "integration")
endif()

# test_artifact_removal: sliding-window artifact engine (common/dsp). No
# library builds common/dsp/src, so compile the source into the test.
add_executable(eni_test_artifact_removal
    test_artifact_removal.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/dsp/src/artifact_removal.c)
target_include_directories(eni_test_artifact_removal PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/dsp/include)
if(UNIX AND NOT APPLE)
    target_link_libraries(eni_test_artifact_removal PRIVATE m)
endif()
add_test(NAME eni_artifact_removal_tests COMMAND eni_test_artifact_removal)
set_tests_properties(eni_artifact_removal_tests PROPERTIES LABELS "unit")
