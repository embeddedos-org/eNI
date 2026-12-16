# eNI: component design

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This file has one subsection per subsystem of the repository (39 in total, listed in the [README coverage table](README.md#subsystem-coverage)). Every subsection gives the path, the responsibility, the public interface (names read from the headers and sources), the internal structure, the dependencies and the tests that exist for it. Subsections 1 to 8 are parts of the `eni_common` library; they are listed separately because each has its own CMake switch and its own tests.

## Component table

Owner for every path is the same set of four maintainers, named in the single wildcard rule (`*`) of [`CODEOWNERS`](../../CODEOWNERS); no path has a separate owner. The design requires an independent protection owner for the stimulation path (architecture.md, ownership table), which this file lists as a gap.

Built by the default CMake configuration ([`CMakeLists.txt`](../../CMakeLists.txt) options that default to `ON`):

| Component | Path | Responsibility | CMake target and switch |
| --- | --- | --- | --- |
| Common core | [`common/src/`](../../common/src/), [`common/include/eni/`](../../common/include/eni/) | Types and status codes, events, logging, configuration, JSON, policy, tool registry, provider wrapper, recovery, memory pool, device manager | `eni_common` ([`common/CMakeLists.txt`](../../common/CMakeLists.txt)) |
| DSP | [`common/src/dsp.c`](../../common/src/dsp.c) | FFT, power spectral density, band power, artifact detection, epoching, feature extraction | `eni_common`, `ENI_BUILD_DSP` |
| Decoders | [`common/src/decoder.c`](../../common/src/decoder.c) | `energy` and `nn` intent decoders behind one ops table | `eni_common`, `ENI_BUILD_DECODER` |
| NN engine | [`common/src/nn.c`](../../common/src/nn.c) | Fixed-size dense, conv1d and batch-norm inference from an in-memory `ENN1` blob | `eni_common`, `ENI_BUILD_NN` |
| Stimulation limits and feedback | [`common/src/stim_safety.c`](../../common/src/stim_safety.c), [`common/src/feedback.c`](../../common/src/feedback.c) | Limit check before a stimulator call; rule-based feedback controller | `eni_common`, `ENI_BUILD_STIMULATOR` |
| Data formats, recorder, player | [`common/src/`](../../common/src/) | EDF+, BDF+, XDF and native ENI files; annotations; background recorder and player | `eni_common`, `ENI_BUILD_DATA_FORMATS` |
| Sessions, profiles, calibration, transfer | [`common/src/`](../../common/src/) | Session state machine, user profiles, calibration stages, transfer alignment | `eni_common`, `ENI_BUILD_SESSION` |
| ENI-Min runtime | [`min/`](../../min/) | Single-pipeline tick loop | `eni_min` ([`min/CMakeLists.txt`](../../min/CMakeLists.txt)), `ENI_BUILD_MIN` |
| ENI-Framework runtime | [`framework/`](../../framework/) | Provider manager, stream bus, router, orchestrator, connectors, observability, health, multi-channel DSP, ensemble decoder, adaptive feedback | `eni_framework` ([`framework/CMakeLists.txt`](../../framework/CMakeLists.txt)), `ENI_BUILD_FRAMEWORK` |
| Built providers | [`providers/`](../../providers/) | `simulator`, `eeg`, `neuralink`, `generic` (not on bare metal), `stimulator_sim` | `eni_providers` ([`providers/CMakeLists.txt`](../../providers/CMakeLists.txt)) |
| Platform layer | [`platform/`](../../platform/) | Threads, mutexes, condition variables, atomics, time | `eni_platform` ([`platform/CMakeLists.txt`](../../platform/CMakeLists.txt)) |
| CLI | [`cli/`](../../cli/) | `run-min`, `run-fw`, `info`, `version`, `help` with a simulated effector | `eni` ([`cli/CMakeLists.txt`](../../cli/CMakeLists.txt)), `ENI_BUILD_CLI` |

Optional, unwired or outside the CMake build:

| Component | Path | State |
| --- | --- | --- |
| eIPC bridge | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) | `ENI_EIPC_ENABLED` (off), adds the sibling checkout `../eipc/sdk/c` |
| DSP extensions | [`common/dsp/`](../../common/dsp/) | No library target; one source compiled into a test |
| NN extensions | [`common/nn/`](../../common/nn/) | No library target; one source compiled into a test |
| Feedback loop | [`common/feedback/`](../../common/feedback/) | No target |
| HAL | [`common/hal/`](../../common/hal/) | No target |
| Math headers | [`common/math/`](../../common/math/) | Header-only; included by no built source |
| TinyML bridge | [`common/tinyml/`](../../common/tinyml/) | Has its own `CMakeLists.txt`; no `add_subdirectory` reaches it |
| Unwired providers | [`providers/lsl/`](../../providers/lsl/), [`providers/template/`](../../providers/template/), [`providers/wireless/`](../../providers/wireless/) | Not in `eni_providers`; `wireless` has a standalone `CMakeLists.txt` |
| Simulation library | [`sim/`](../../sim/) | `ENI_BUILD_SIM` (off) |
| eIPC streaming | [`integrations/eipc_streaming/`](../../integrations/eipc_streaming/) | `ENI_BUILD_EIPC_STREAM` (off; on in `ci.yml`) |
| ONI layer | [`integrations/oni/`](../../integrations/oni/) | `ENI_BUILD_ONI` (off) |
| ROS 2 node | [`integrations/ros2/`](../../integrations/ros2/) | `ENI_BUILD_ROS2` (off) |
| C++ bindings | [`bindings/cpp/`](../../bindings/cpp/) | `ENI_BUILD_BINDINGS_CPP` (off) |
| Java, Python, Rust bindings | [`bindings/`](../../bindings/) | Not built by CMake |
| Python SDK | [`sdk/python/`](../../sdk/python/) | `setup.py` package; tested in `ci.yml` |
| Node.js SDK | [`sdk/nodejs/`](../../sdk/nodejs/) | TypeScript package; not built in CI |
| Web GUI | [`gui/`](../../gui/) | React front end and FastAPI backend |
| Python helpers | [`eni/`](../../eni/), [`network/`](../../network/) | Pure-Python modules, tested by pytest |
| Model tooling | [`tools/`](../../tools/), [`models/`](../../models/) | Python tool; no model files shipped |
| Test suites | [`tests/`](../../tests/) | `ENI_BUILD_TESTS` (off; on in CI) and pytest |
| Build configuration | [`cmake/`](../../cmake/), [`CMakePresets.json`](../../CMakePresets.json), [`build.yaml`](../../build.yaml) | Toolchains, analysis modules, presets |
| CI workflows | [`.github/workflows/`](../../.github/workflows/) | Fifteen workflow files |
| Containers | [`Dockerfile`](../../Dockerfile), [`docker/`](../../docker/) | Not built in CI |
| Documentation, process documents, promo media, CTest output | [`docs/`](../), [`.ai/`](../../.ai/), [`promo/`](../../promo/), [`Testing/Temporary/`](../../Testing/Temporary/) | Non-code collections |

## Public interfaces

| Interface | Header | Shape |
| --- | --- | --- |
| Status codes | [`common/include/eni/types.h`](../../common/include/eni/types.h) | `eni_status_t`, 15 values from `ENI_OK` to `ENI_ERR_OVERFLOW`; `eni_status_str`, `eni_timestamp_now` |
| Events | [`common/include/eni/event.h`](../../common/include/eni/event.h) | `eni_event_t`; `eni_event_init`, `eni_event_set_intent`, `eni_event_add_feature`, `eni_event_set_raw`, `eni_event_print` |
| Provider contract | [`common/include/eni/provider_contract.h`](../../common/include/eni/provider_contract.h) | `eni_provider_ops_t` (`init`, `poll`, `start`, `stop`, `shutdown`); wrappers `eni_provider_init` to `eni_provider_shutdown` |
| Stimulator contract | [`common/include/eni/stimulator.h`](../../common/include/eni/stimulator.h) | `eni_stimulator_ops_t` (`init`, `stimulate`, `stop`, `get_status`, `shutdown`); `eni_stim_params_t` |
| Stimulation limits | [`common/include/eni/stim_safety.h`](../../common/include/eni/stim_safety.h) | `eni_stim_safety_init`, `eni_stim_safety_check`, `eni_stim_safety_record`, `eni_stim_safety_reset_daily` |
| Decoder contract | [`common/include/eni/decoder.h`](../../common/include/eni/decoder.h) | `eni_decoder_ops_t`; `eni_decoder_energy_ops`, `eni_decoder_nn_ops` |
| Policy | [`common/include/eni/policy.h`](../../common/include/eni/policy.h) | Action classes safe, controlled, restricted; verdicts allow, deny, confirm; `eni_policy_set_default_deny` |
| Tool calls | [`common/include/eni/tool_call.h`](../../common/include/eni/tool_call.h) | `eni_tool_registry_init`, `eni_tool_register`, `eni_tool_find`, `eni_tool_exec`, `eni_tool_registry_list` |
| Platform | [`platform/include/eni_platform/platform.h`](../../platform/include/eni_platform/platform.h) | `eni_platform_*`, `eni_mutex_*`, `eni_condvar_*`, `eni_thread_*`, `eni_atomic_*` |
| Min runtime | [`min/include/eni_min/service.h`](../../min/include/eni_min/service.h) | `eni_min_service_init`, `_start`, `_tick`, `_stop`, `_stats`, `_shutdown` |
| Framework runtime | [`framework/include/eni_fw/service.h`](../../framework/include/eni_fw/service.h) | `eni_fw_service_init`, `_add_provider`, `_start`, `_tick`, `_stop`, `_stats`, `_shutdown` |
| CLI | [`cli/main.c`](../../cli/main.c) | Exit 0 on success, 1 for an unknown command or a runtime failure, 2 (`CLI_EXIT_USAGE`) for bad options |

## Component diagram

```mermaid
flowchart TB
  CLI["eni (cli/main.c)"]
  FW["eni_framework (framework/)"]
  MIN["eni_min (min/)"]
  PROV["eni_providers (providers/)"]
  COMMON["eni_common (common/)"]
  PLAT["eni_platform (platform/)"]
  EIPCSDK["eipc_c (../eipc/sdk/c, optional)"]
  STREAM["eni_eipc_stream (optional)"]
  ONI["eni_oni (optional)"]
  ROS["eni_ros2 (optional)"]
  CPP["eni_cpp (optional, header-only)"]
  SIM["eni_sim (optional, standalone)"]
  CLI --> FW
  CLI --> MIN
  CLI --> PROV
  CLI --> PLAT
  FW --> MIN
  FW --> PLAT
  FW --> COMMON
  MIN --> COMMON
  PROV --> COMMON
  PLAT --> COMMON
  COMMON -.->|"calls eni_mutex_*, eni_thread_* (no link edge)"| PLAT
  COMMON -.->|"ENI_EIPC_ENABLED"| EIPCSDK
  STREAM --> COMMON
  ONI --> COMMON
  ROS --> COMMON
  CPP --> COMMON
```

Solid edges follow `target_link_libraries` in [`cli/CMakeLists.txt`](../../cli/CMakeLists.txt), [`framework/CMakeLists.txt`](../../framework/CMakeLists.txt), [`min/CMakeLists.txt`](../../min/CMakeLists.txt), [`providers/CMakeLists.txt`](../../providers/CMakeLists.txt), [`platform/CMakeLists.txt`](../../platform/CMakeLists.txt), [`common/CMakeLists.txt`](../../common/CMakeLists.txt), [`integrations/eipc_streaming/CMakeLists.txt`](../../integrations/eipc_streaming/CMakeLists.txt), [`integrations/oni/CMakeLists.txt`](../../integrations/oni/CMakeLists.txt), [`integrations/ros2/CMakeLists.txt`](../../integrations/ros2/CMakeLists.txt) and [`bindings/cpp/CMakeLists.txt`](../../bindings/cpp/CMakeLists.txt). The dashed common-to-platform edge is a call dependency without a link edge (see §19). `eni_sim` links only `m` ([`sim/CMakeLists.txt`](../../sim/CMakeLists.txt)).

## Subsystems

### 1. Common core

- **Path:** [`common/src/`](../../common/src/) (`types.c`, `event.c`, `log.c`, `config.c`, `json.c`, `policy.c`, `tool_call.c`, `provider.c`, `recovery.c`, `mempool.c`, `device_manager.c`), headers in [`common/include/eni/`](../../common/include/eni/).
- **Responsibility:** the shared vocabulary of every other part: status codes, the event type, logging, configuration loading, a small JSON parser, the policy engine, the tool registry, the provider wrapper, retry and reconnect, a fixed-block memory pool and a device manager.
- **Public interface:** `eni_status_str`, `eni_timestamp_now` ([`types.h`](../../common/include/eni/types.h)); `eni_event_*` ([`event.h`](../../common/include/eni/event.h)); `eni_log_set_level`, `eni_log_set_output`, `eni_log_write` and the `ENI_LOG_*` macros ([`log.h`](../../common/include/eni/log.h)); `eni_config_init`, `eni_config_load_file`, `eni_config_load_defaults`, `eni_config_dump` ([`config.h`](../../common/include/eni/config.h)); `eni_json_parse`, `eni_json_get*`, `eni_json_free` ([`json.h`](../../common/include/eni/json.h)); `eni_policy_init`, `eni_policy_add_rule`, `eni_policy_evaluate`, `eni_policy_set_default_deny`, `eni_policy_dump` ([`policy.h`](../../common/include/eni/policy.h)); `eni_tool_*` ([`tool_call.h`](../../common/include/eni/tool_call.h)); `eni_provider_*` ([`provider_contract.h`](../../common/include/eni/provider_contract.h)); `eni_recovery_*`, `eni_auto_reconnect_*` ([`recovery.h`](../../common/include/eni/recovery.h)); `eni_mempool_*` ([`mempool.h`](../../common/include/eni/mempool.h)); `eni_device_manager_*` ([`device_manager.h`](../../common/include/eni/device_manager.h)); `eni_strlcpy`, `eni_strlcat`, `eni_secure_zero`, `eni_memcpy_s`, `eni_memset_s` ([`safe_string.h`](../../common/include/eni/safe_string.h)).
- **Internal structure:** fixed-capacity structures throughout, no heap in the hot path: events carry up to 4096 bytes of raw payload, 32 features and a 64-byte intent name ([`event.h`](../../common/include/eni/event.h)); the policy engine holds up to 64 rules (`ENI_POLICY_MAX_RULES`); the tool registry holds up to 64 tools with 16 arguments each ([`tool_call.h`](../../common/include/eni/tool_call.h)); configuration holds up to 8 providers and 32 allow and deny entries ([`config.h`](../../common/include/eni/config.h)). Configuration selects a variant (`min`, `framework`) and a mode (`intent`, `features`, `raw`, `features_intent`) ([`types.h`](../../common/include/eni/types.h)). The device manager models USB, BLE, serial, network and simulator devices, but `eni_device_manager_scan` discovers only a simulator device ([`common/src/device_manager.c`](../../common/src/device_manager.c)).
- **Dependencies:** C standard library, `libm` on Linux ([`common/CMakeLists.txt`](../../common/CMakeLists.txt)); calls into `eni_platform` from `device_manager.c`, `mempool.c`, `recovery.c` (see §19).
- **Tests:** [`tests/test_common.c`](../../tests/test_common.c), [`tests/test_event.c`](../../tests/test_event.c), [`tests/test_event_coverage.c`](../../tests/test_event_coverage.c), [`tests/test_policy.c`](../../tests/test_policy.c), [`tests/test_policy_coverage.c`](../../tests/test_policy_coverage.c), [`tests/test_config_extended.c`](../../tests/test_config_extended.c), [`tests/test_json.c`](../../tests/test_json.c), [`tests/test_log_coverage.c`](../../tests/test_log_coverage.c), [`tests/test_types_coverage.c`](../../tests/test_types_coverage.c), [`tests/test_recovery.c`](../../tests/test_recovery.c), all registered in [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt).

```mermaid
flowchart LR
  subgraph core["eni_common core"]
    TYPES["types.c: eni_status_t, timestamps"]
    EVT["event.c: eni_event_t"]
    LOG["log.c"]
    CFG["config.c + json.c"]
    POL["policy.c: allow, deny, confirm"]
    TOOL["tool_call.c: registry, exec"]
    PROV["provider.c: ops wrapper"]
    REC["recovery.c: backoff, reconnect"]
    POOL["mempool.c"]
    DEV["device_manager.c"]
  end
  CFG --> POL
  TOOL --> POL
  PROV --> EVT
  EVT --> TYPES
  DEV -.-> REC
```

### 2. DSP

- **Path:** [`common/src/dsp.c`](../../common/src/dsp.c), [`common/include/eni/dsp.h`](../../common/include/eni/dsp.h).
- **Responsibility:** turn a window of samples into spectral features for the decoders.
- **Public interface:** `eni_dsp_fft_init`, `eni_dsp_fft`, `eni_dsp_psd`, `eni_dsp_band_power`, `eni_dsp_delta_power` to `eni_dsp_gamma_power`, `eni_dsp_artifact_detect`, `eni_dsp_epoch_init`, `eni_dsp_epoch_push`, `eni_dsp_epoch_ready`, `eni_dsp_epoch_reset`, `eni_dsp_extract_features`.
- **Internal structure:** radix-2 FFT with precomputed twiddles up to 512 points (`ENI_DSP_MAX_FFT_SIZE`), up to 256 PSD bins; the feature set `eni_dsp_features_t` holds five band powers (delta, theta, alpha, beta, gamma), total power, spectral entropy and the three Hjorth parameters.
- **Dependencies:** `libm`; no other module.
- **Tests:** [`tests/test_dsp.c`](../../tests/test_dsp.c), [`tests/test_dsp_extended.c`](../../tests/test_dsp_extended.c) (with the mocks in [`tests/mocks/`](../../tests/mocks/)).

### 3. Decoders

- **Path:** [`common/src/decoder.c`](../../common/src/decoder.c), [`common/include/eni/decoder.h`](../../common/include/eni/decoder.h).
- **Responsibility:** map a DSP feature set to ranked intents.
- **Public interface:** `eni_decoder_init`, `eni_decoder_decode`, `eni_decoder_shutdown`; ops tables `eni_decoder_energy_ops` and `eni_decoder_nn_ops`; up to 16 classes (`ENI_DECODE_MAX_CLASSES`).
- **Internal structure:** the `energy` decoder scores band ratios. The `nn` decoder feeds ten features into `eni_nn_forward` when a model is loaded; otherwise it computes a heuristic from the alpha ratio and Hjorth parameters (`nn_decode`). Its context is a single static `g_nn_ctx`, and the CLI offers no way to load a model ([`cli/main.c`](../../cli/main.c), `--model` is rejected). Class labels are fixed (`idle`, `attention`, `motor_intent`, `motor_execute` and twelve more).
- **Dependencies:** DSP (§2), NN engine (§4).
- **Tests:** [`tests/test_decoder.c`](../../tests/test_decoder.c), [`tests/test_decoder_extended.c`](../../tests/test_decoder_extended.c), [`tests/test_fw_decoder.c`](../../tests/test_fw_decoder.c); CLI checks `eni_cli_run_min_eeg_energy` and `eni_cli_run_min_eeg_nn` in [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt).

### 4. NN engine

- **Path:** [`common/src/nn.c`](../../common/src/nn.c), [`common/include/eni/nn.h`](../../common/include/eni/nn.h).
- **Responsibility:** small fixed-size inference for decoders.
- **Public interface:** `eni_nn_load` (from a memory buffer), `eni_nn_forward`.
- **Internal structure:** layer types dense, conv1d, batch norm; activations ReLU, sigmoid, tanh, softmax, linear; compile-time capacity limits are defined in [`nn.h`](../../common/include/eni/nn.h); the blob starts with magic `0x454E4E31` ("ENN1"). There is no file loader.
- **Dependencies:** `libm`.
- **Tests:** [`tests/test_nn.c`](../../tests/test_nn.c), [`tests/test_nn_extended.c`](../../tests/test_nn_extended.c).

### 5. Stimulation limits and feedback

- **Path:** [`common/src/stim_safety.c`](../../common/src/stim_safety.c), [`common/src/feedback.c`](../../common/src/feedback.c), headers [`stim_safety.h`](../../common/include/eni/stim_safety.h), [`feedback.h`](../../common/include/eni/feedback.h), [`stimulator.h`](../../common/include/eni/stimulator.h).
- **Responsibility:** decide whether a feedback rule fires for an intent and, if it does, check the stimulation request against configured and absolute limits before the stimulator back end is called.
- **Public interface:** `eni_stim_safety_init`, `eni_stim_safety_check`, `eni_stim_safety_record`, `eni_stim_safety_reset_daily`; `eni_feedback_controller_init`, `eni_feedback_controller_add_rule`, `eni_feedback_controller_evaluate`, `eni_feedback_controller_shutdown`; the stimulator ops table and `eni_stim_params_t` (type, channel, amplitude, duration, frequency, pattern). Stimulation types are visual, auditory, haptic, neural, tACS and tDCS ([`types.h`](../../common/include/eni/types.h)).
- **Internal structure:** `eni_stim_safety_t` keeps maximum amplitude, maximum duration, minimum interval, maximum daily count and counters; the compile-time ceilings are `ENI_STIM_ABSOLUTE_MAX_AMPLITUDE` (2.0 mA) and `ENI_STIM_ABSOLUTE_MAX_DURATION_MS` (30 minutes). A refused request returns `ENI_ERR_PERMISSION` and the controller does not call `stimulate`.
- **Dependencies:** the stimulator ops table; the only built back end is `stimulator_sim` (§17).
- **Tests:** [`tests/test_stim_safety.c`](../../tests/test_stim_safety.c), [`tests/test_stim_safety_extended.c`](../../tests/test_stim_safety_extended.c), [`tests/test_stim_safety_coverage.c`](../../tests/test_stim_safety_coverage.c), [`tests/test_stimulator.c`](../../tests/test_stimulator.c), [`tests/test_event_feedback.c`](../../tests/test_event_feedback.c), [`tests/test_fw_feedback.c`](../../tests/test_fw_feedback.c); CLI checks `eni_cli_run_min_feedback` and `eni_cli_run_fw_feedback`.

### 6. Data formats, recorder and player

- **Path:** [`common/src/data_format.c`](../../common/src/data_format.c), [`edf.c`](../../common/src/edf.c), [`bdf.c`](../../common/src/bdf.c), [`xdf.c`](../../common/src/xdf.c), [`eni_format.c`](../../common/src/eni_format.c), [`annotation.c`](../../common/src/annotation.c), [`recorder.c`](../../common/src/recorder.c), [`player.c`](../../common/src/player.c).
- **Responsibility:** read and write neural data files and play them back as a live stream.
- **Public interface:** `eni_data_format_detect`, `eni_data_format_detect_file`, `eni_data_header_init`; `eni_edf_open`, `_read_record`, `_read_annotations`, `_create`, `_write_record`, `_write_annotation`, `_finalize`, `_close`; the same family for `eni_bdf_*`; `eni_xdf_open`, `_read_samples`, `_create`, `_add_stream`, `_write_samples`, `_write_clock_offset`, `_finalize`; `eni_native_open`, `_read_samples`, `_create`, `_write_samples`, `_write_event`, `_finalize`; `eni_annotation_*`; `eni_recorder_init`, `_start`, `_push_samples`, `_pause`, `_resume`, `_stop`, `_destroy`; `eni_player_open`, `_play`, `_pause`, `_stop`, `_seek`, `_set_speed`, `_set_loop`, `_close`.
- **Internal structure:** formats `ENI_FORMAT_EDF`, `BDF`, `XDF`, `ENI` ([`data_format.h`](../../common/include/eni/data_format.h)); up to 256 channels. The native format starts with `ENI1` and is chunked (header, channel, data, event, meta chunks; [`eni_format.h`](../../common/include/eni/eni_format.h)). The recorder buffers into a 65536-sample ring and flushes from its own thread (`eni_thread_create` in `recorder.c`); the player delivers samples from a playback thread (`player.c`).
- **Dependencies:** `eni_platform` threads and mutexes.
- **Tests:** [`tests/test_data_formats.c`](../../tests/test_data_formats.c), [`tests/test_player.c`](../../tests/test_player.c).

### 7. Sessions, profiles, calibration and transfer

- **Path:** [`common/src/session.c`](../../common/src/session.c), [`profile.c`](../../common/src/profile.c), [`calibration.c`](../../common/src/calibration.c), [`transfer.c`](../../common/src/transfer.c).
- **Responsibility:** manage a recording session, keep a per-user calibration profile, run the calibration procedure and align decoders between sessions.
- **Public interface:** `eni_session_*` (`init`, `set_subject`, `set_meta`, `start_calibration`, `start`, `pause`, `resume`, `stop`, `get_state`, `elapsed_ms`, `destroy`); `eni_profile_init`, `_save`, `_load`, `_set_channel_cal`, `_update_session`; `eni_calibration_*` (impedance, baseline, thresholds, validation, finalize); `eni_transfer_init`, `_fit_source`, `_fit_target`, `_compute_alignment`, `_apply`.
- **Internal structure:** session states idle, calibrating, running, paused, stopped, error ([`session.h`](../../common/include/eni/session.h)); calibration stages idle, impedance check, baseline, threshold, validation, complete, failed ([`calibration.h`](../../common/include/eni/calibration.h)); profiles are JSON files with up to 64 channels of gain, offset and impedance baseline.
- **Dependencies:** JSON (§1), `eni_platform`.
- **Tests:** [`tests/test_session_calibration.c`](../../tests/test_session_calibration.c), [`tests/integration/test_calibration_session.c`](../../tests/integration/test_calibration_session.c), [`tests/test_mini_session.c`](../../tests/test_mini_session.c).

### 8. eIPC bridge

- **Path:** [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c), [`common/include/eni/eipc_bridge.h`](../../common/include/eni/eipc_bridge.h).
- **Responsibility:** send decoded intents and tool requests to an eIPC peer.
- **Public interface:** `eni_eipc_bridge_init` (mode `ENI_EIPC_MODE_FORWARD` or `ENI_EIPC_MODE_DUAL`), `_connect` (address, HMAC key, service ID), `_send_intent`, `_send_tool_request`, `_poll_ack`, `_close`, `_stats`.
- **Internal structure:** wraps an `eipc_client_t` and counts sent, acknowledged and failed messages. In forward mode ENI-Min sends the intent and does not execute the tool locally; in dual mode it does both ([`min/src/service.c`](../../min/src/service.c)).
- **Dependencies:** eIPC C SDK `eipc_c` from `../eipc/sdk/c`, unpinned ([`CMakeLists.txt`](../../CMakeLists.txt)).
- **Tests:** none in [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt); CI never sets `ENI_EIPC_ENABLED`.

### 9. DSP extensions (unwired)

- **Path:** [`common/dsp/`](../../common/dsp/).
- **Responsibility:** adaptive filters, artifact removal and multi-channel feature fusion.
- **Public interface:** `eni_lms_*`, `eni_nlms_*`, `eni_rls_*` ([`adaptive_filter.h`](../../common/dsp/include/eni/adaptive_filter.h)); `eni_artifact_init`, `_process`, `_detect_blink`, `_detect_emg`, `_reset` ([`artifact_removal.h`](../../common/dsp/include/eni/artifact_removal.h)); `eni_fusion_cross_coherence`, `eni_fusion_csp_transform`, `eni_fusion_normalize`, `eni_fusion_select_channels` ([`feature_fusion.h`](../../common/dsp/include/eni/feature_fusion.h)).
- **Internal structure:** three independent C files; no library target.
- **Dependencies:** `libm`.
- **Tests:** [`tests/test_artifact_removal.c`](../../tests/test_artifact_removal.c) compiles `artifact_removal.c` directly into the test; the other two files have no test.

### 10. NN extensions (unwired)

- **Path:** [`common/nn/`](../../common/nn/).
- **Responsibility:** CNN and LSTM decoders, an ONNX protobuf subset parser, INT8 quantized kernels and online learning.
- **Public interface:** `eni_cnn_decoder_init`, `_forward`, `_get_intent`; `eni_lstm_init`, `_forward`, `_reset_state`, `_set_weights`; `eni_onnx_load_from_buffer`, `eni_onnx_load_from_file`, `eni_onnx_validate`, `eni_onnx_get_layer*`; `eni_quant_linear`, `eni_quant_conv1d`, `eni_quant_quantize`, `eni_quant_dequantize`; `eni_ol_init`, `_update`, `_predict`, `_replay_add`, `_replay_train`, `_save_checkpoint`, `_load_checkpoint`.
- **Internal structure:** five C files with their own headers; `ENI_ONNX_ENABLED` is declared in [`CMakeLists.txt`](../../CMakeLists.txt) and printed, but no target compiles these files.
- **Dependencies:** `libm`.
- **Tests:** [`tests/test_quant_conv1d.c`](../../tests/test_quant_conv1d.c) compiles `quantized.c` directly; the other four files have no test.

### 11. Feedback loop (unwired)

- **Path:** [`common/feedback/`](../../common/feedback/).
- **Responsibility:** closed-loop latency tracking for feedback commands.
- **Public interface:** `eni_fl_init`, `eni_fl_send`, `eni_fl_record_response`, `eni_fl_get_avg_latency`, `eni_fl_is_safe`, `eni_fl_reset` ([`feedback_loop.h`](../../common/feedback/include/eni/feedback_loop.h)).
- **Internal structure:** one C file; no target; overlaps the built feedback controller (§5) and the framework feedback (§16).
- **Dependencies:** none beyond the C library.
- **Tests:** none.

### 12. HAL (unwired)

- **Path:** [`common/hal/`](../../common/hal/).
- **Responsibility:** a hardware abstraction for SPI, I2C, GPIO, UART, ADC, delay and tick, with a backend registry.
- **Public interface:** `eni_hal_init`, `eni_hal_register`, `eni_hal_select`, `eni_hal_spi_transfer`, `eni_hal_i2c_read`, `eni_hal_i2c_write`, `eni_hal_gpio_set`, `eni_hal_gpio_get`, `eni_hal_uart_send`, `eni_hal_uart_recv`, `eni_hal_adc_read`, `eni_hal_delay_ms`, `eni_hal_get_tick_us`; status `eni_hal_status_t` ([`hal.h`](../../common/hal/include/eni/hal.h)).
- **Internal structure:** `hal.c` dispatches to a registered backend; `hal_stub.c` is a stub backend. No target builds it; the unwired wireless provider includes its headers ([`providers/wireless/CMakeLists.txt`](../../providers/wireless/CMakeLists.txt)).
- **Dependencies:** none.
- **Tests:** none.
- **Design placement:** ADR-206 decision 3 places HAL work in `eos/hal` and forbids duplicate HAL homes; this subsystem conflicts with that decision ([README gap 4](README.md#gaps)).

### 13. Math headers

- **Path:** [`common/math/`](../../common/math/).
- **Responsibility:** Q15 and Q31 fixed-point arithmetic and float vector, window and feature helpers for MCU targets.
- **Public interface:** `eni_q15_*`, `eni_q31_*`, `eni_float_to_q15` and related ([`fixed_point.h`](../../common/math/include/eni/fixed_point.h)); `eni_math_*` including windows, softmax, Hjorth and spectral entropy ([`math_ops.h`](../../common/math/include/eni/math_ops.h)).
- **Internal structure:** header-only inline functions; no built source includes them.
- **Dependencies:** `libm`.
- **Tests:** none.

### 14. TinyML bridge (unwired)

- **Path:** [`common/tinyml/`](../../common/tinyml/).
- **Responsibility:** a C bridge to TensorFlow Lite Micro, with a fallback that parses the TFLite FlatBuffer header when `ENI_HAS_TFLITE_MICRO` is not defined ([`tflite_micro_bridge.c`](../../common/tinyml/src/tflite_micro_bridge.c)).
- **Public interface:** `eni_tflite_init`, `_set_input`, `_invoke`, `_get_output`, `_get_input_info`, `_get_output_info`, `_deinit` ([`tflite_micro.h`](../../common/tinyml/include/eni/tflite_micro.h)).
- **Internal structure:** `eni_tinyml` target in [`common/tinyml/CMakeLists.txt`](../../common/tinyml/CMakeLists.txt); no `add_subdirectory` includes it, and the `ENI_BUILD_TFLITE` option only prints.
- **Dependencies:** `eni_common`; TFLite Micro when enabled (not pinned anywhere).
- **Tests:** none.

### 15. ENI-Min runtime

- **Path:** [`min/src/`](../../min/src/), [`min/include/eni_min/`](../../min/include/eni_min/).
- **Responsibility:** a single-pipeline runtime for constrained targets: one provider, one decoder, one feedback controller.
- **Public interface:** `eni_min_service_*` ([`service.h`](../../min/include/eni_min/service.h)); stage modules `eni_min_input_*`, `eni_min_normalizer_*`, `eni_min_signal_processor_*`, `eni_min_decoder_*`, `eni_min_filter_init`, `eni_min_filter_accept`, `eni_min_mapper_init`, `_add`, `_resolve`, `_dump`, `eni_min_tool_bridge_init`, `_register`, `_exec`, `eni_min_feedback_*`.
- **Internal structure:** `eni_min_service_tick` polls the input, normalizes, optionally runs DSP and the decoder, filters by confidence and debounce, maps the intent to a tool call (up to 64 mappings, `ENI_MAPPER_MAX_ENTRIES`), optionally sends it over eIPC, executes it through the tool bridge (policy verdict first) and evaluates feedback rules. States are `INIT`, `RUNNING`, `STOPPED`, `ERROR`. `signal_processor.c`, `decoder.c` and `feedback.c` are compiled only with their switches ([`min/CMakeLists.txt`](../../min/CMakeLists.txt)).
- **Dependencies:** `eni_common`.
- **Tests:** [`tests/test_min.c`](../../tests/test_min.c), [`tests/test_filter.c`](../../tests/test_filter.c), [`tests/test_normalizer.c`](../../tests/test_normalizer.c); CLI checks `eni_cli_run_min_*`.

```mermaid
flowchart LR
  IN["input.c (provider poll)"] --> NORM["normalizer.c"]
  NORM --> SP["signal_processor.c (ENI_BUILD_DSP)"]
  SP --> DEC["decoder.c (ENI_BUILD_DECODER)"]
  DEC --> FLT["filter.c (confidence, debounce)"]
  NORM -->|"no DSP"| FLT
  FLT --> MAP["mapper.c (intent to tool)"]
  MAP -.->|"ENI_EIPC_ENABLED"| BR["eIPC bridge"]
  MAP --> TB["tool_bridge.c (policy, then registry)"]
  FLT --> FB["feedback.c (ENI_BUILD_STIMULATOR)"]
  FB --> LIM["eni_stim_safety_check"]
  LIM --> STIM["stimulator ops"]
```

### 16. ENI-Framework runtime

- **Path:** [`framework/src/`](../../framework/src/), [`framework/include/eni_fw/`](../../framework/include/eni_fw/).
- **Responsibility:** a multi-provider runtime with buffering, routing, orchestration, connectors, health and observability.
- **Public interface:** `eni_fw_service_*`; `eni_fw_provider_manager_*` (up to 16 providers); `eni_fw_stream_bus_init`, `_push`, `_pop`, `_pop_wait`, `_pending`, `_empty`, `_stats`, `_destroy` (256 events); `eni_fw_router_init`, `_add_rule`, `_classify` (priorities critical, normal, low; 32 routes); `eni_fw_orchestrator_init`, `_register_tool`, `_dispatch`, `_stats`; `eni_fw_connector_manager_*`, `eni_fw_connector_broadcast` (16 connectors); `eni_fw_observability_*` (audit ring of 512 entries); `eni_health_monitor_*` (16 checks); `eni_fw_signal_processor_*` (256 channels, 16 filters of type band-pass, notch, low-pass, high-pass or custom); `eni_fw_decoder_*` (ensemble of up to 4, exponential smoothing, `eni_fw_decoder_swap_model`); `eni_fw_feedback_*` (16 rules, 4 outputs, adaptation modes none, confidence, performance, fatigue).
- **Internal structure:** `eni_fw_service_tick` polls any provider into the stream bus, pops one event, classifies it, dispatches intents of critical or normal priority through the orchestrator (policy check inside), records results, broadcasts the event to connectors and audits intents ([`framework/src/service.c`](../../framework/src/service.c)). The multi-channel signal processor, ensemble decoder and adaptive feedback are separate modules that a caller wires up; the CLI attaches feedback as a connector ([`cli/main.c`](../../cli/main.c)). Stream bus, health, decoder, feedback and signal processor use platform mutexes.
- **Dependencies:** `eni_common`, `eni_min`, `eni_platform` ([`framework/CMakeLists.txt`](../../framework/CMakeLists.txt)).
- **Tests:** [`tests/test_framework.c`](../../tests/test_framework.c), [`tests/test_fw_bandpass.c`](../../tests/test_fw_bandpass.c), [`tests/test_stream_bus_extended.c`](../../tests/test_stream_bus_extended.c), [`tests/test_thread_safety.c`](../../tests/test_thread_safety.c), [`tests/stress/test_concurrent_stress.c`](../../tests/stress/test_concurrent_stress.c); CLI checks `eni_cli_run_fw_*`.

```mermaid
flowchart LR
  PM["provider_manager.c (poll_any)"] --> BUS["stream_bus.c (256, mutex + condvar)"]
  BUS --> RT["router.c (critical, normal, low)"]
  RT -->|"intent, critical or normal"| OR["orchestrator.c (policy, tools)"]
  RT --> CN["connectors.c (broadcast)"]
  OR --> OB["observability.c (metrics, audit ring)"]
  CN --> FBC["feedback connector (CLI)"]
  FBC --> FB["feedback.c (adaptive rules, limit check)"]
  HM["health.c (watchdog)"]
  SPX["signal_processor.c"] -.-> DECX["decoder.c (ensemble)"]
```

### 17. Built providers

- **Path:** [`providers/simulator/`](../../providers/simulator/), [`providers/eeg/`](../../providers/eeg/), [`providers/neuralink/`](../../providers/neuralink/), [`providers/generic/`](../../providers/generic/), [`providers/stimulator_sim/`](../../providers/stimulator_sim/).
- **Responsibility:** signal sources behind `eni_provider_ops_t` and the one stimulator back end.
- **Public interface:** `eni_provider_simulator_ops`; `eni_eeg_init`, `_connect`, `_read_packet`, `_calibrate`, `_check_impedance`, `_filter_sample`, `eni_eeg_get_provider`, `eni_eeg_montage_standard_10_20` ([`eeg.h`](../../providers/eeg/eeg.h)); `eni_neuralink_*` and `eni_neuralink_get_provider` ([`neuralink.h`](../../providers/neuralink/neuralink.h)); the generic TCP provider ([`generic.h`](../../providers/generic/generic.h)); `eni_stimulator_sim_ops` ([`stimulator_sim.h`](../../providers/stimulator_sim/stimulator_sim.h)).
- **Internal structure:** `simulator` cycles through fixed intents (`move_left` and others) with confidence from 0.75 rising per cycle ([`simulator.c`](../../providers/simulator/simulator.c)); `eeg` accepts only `sim:<name>` addresses and generates synthetic EEG ([`eeg.c`](../../providers/eeg/eeg.c)); `neuralink` generates simulated spike data ([`neuralink.c`](../../providers/neuralink/neuralink.c)); `generic` connects to `host:port` over TCP and returns received bytes as raw events ([`generic.c`](../../providers/generic/generic.c)), and is excluded when `CMAKE_SYSTEM_NAME` is `Generic` (bare metal). Each provider has a CMake switch (`ENI_PROVIDER_SIMULATOR`, `_EEG`, `_NEURALINK`, `_GENERIC`, `_STIMULATOR_SIM`, all on).
- **Dependencies:** `eni_common`, `libm`; sockets for `generic`.
- **Tests:** [`tests/test_providers.c`](../../tests/test_providers.c), [`tests/test_neuralink.c`](../../tests/test_neuralink.c), [`tests/test_provider_eeg.c`](../../tests/test_provider_eeg.c), [`tests/test_provider_lifecycle.c`](../../tests/test_provider_lifecycle.c), [`tests/test_bci_pipeline.c`](../../tests/test_bci_pipeline.c), [`tests/integration/test_full_pipeline.c`](../../tests/integration/test_full_pipeline.c), [`tests/test_stimulator.c`](../../tests/test_stimulator.c).

### 18. Unwired providers

- **Path:** [`providers/lsl/`](../../providers/lsl/), [`providers/template/`](../../providers/template/), [`providers/wireless/`](../../providers/wireless/).
- **Responsibility:** a Lab Streaming Layer provider over TCP and UDP multicast sockets, a template for new providers, and a wireless BCI provider over BLE or Wi-Fi through the HAL (§12).
- **Public interface:** `eni_lsl_provider_*` ([`lsl_provider.h`](../../providers/lsl/lsl_provider.h)); `eni_template_*` and `eni_template_get_ops` ([`template_provider.h`](../../providers/template/template_provider.h)); `eni_wbci_*` and `eni_wbci_get_ops` ([`wireless_bci.h`](../../providers/wireless/wireless_bci.h)).
- **Internal structure:** not listed in [`providers/CMakeLists.txt`](../../providers/CMakeLists.txt); `ENI_WIRELESS_ENABLED` only prints; `wireless` has a standalone CMake project.
- **Dependencies:** sockets (`lsl`), `common/hal` (`wireless`).
- **Tests:** none.

### 19. Platform layer

- **Path:** [`platform/`](../../platform/) with [`linux/platform_linux.c`](../../platform/linux/platform_linux.c), [`macos/platform_macos.c`](../../platform/macos/platform_macos.c), [`windows/platform_windows.c`](../../platform/windows/platform_windows.c), [`posix/platform_posix.c`](../../platform/posix/platform_posix.c), [`eos/platform_eos.c`](../../platform/eos/platform_eos.c).
- **Responsibility:** operating-system services behind one header.
- **Public interface:** `eni_platform_init`, `_info`, `_sleep_ms`, `_monotonic_ms`; `eni_mutex_*`; `eni_condvar_*` including `eni_condvar_timedwait`; `eni_thread_create`, `_join`, `_detach`; `eni_atomic_*` ([`platform.h`](../../platform/include/eni_platform/platform.h)).
- **Internal structure:** exactly one source is compiled, selected in [`platform/CMakeLists.txt`](../../platform/CMakeLists.txt): `eos` when `ENI_PLATFORM_EOS`, else Windows, else Apple, else Unix, else POSIX. The eos adapter returns `ENI_OK` without calling eos ([eNI#135](https://github.com/embeddedos-org/eNI/issues/135)). `eni_platform` links `eni_common`, and `eni_common` puts `platform/include` on its include path and calls platform functions from `calibration.c`, `device_manager.c`, `mempool.c`, `player.c`, `recorder.c`, `recovery.c` and `session.c` without a link edge, so the two static libraries depend on each other.
- **Dependencies:** `Threads::Threads` on Unix.
- **Tests:** [`tests/test_platform_extended.c`](../../tests/test_platform_extended.c), [`tests/test_thread_safety.c`](../../tests/test_thread_safety.c).

### 20. CLI

- **Path:** [`cli/main.c`](../../cli/main.c), [`cli/CMakeLists.txt`](../../cli/CMakeLists.txt).
- **Responsibility:** run either runtime against the simulator or the simulated EEG pipeline, with a simulated cursor effector and optional simulated feedback.
- **Public interface:** `eni run-min [TICKS] [--eeg] [--decoder=energy|nn] [--feedback]`, `eni run-fw [TICKS] [--feedback]`, `eni info`, `eni version`, `eni help`; exit codes 0, 1, 2.
- **Internal structure:** a binding table maps simulator intents and decoder labels to tools (`ui.cursor.left`, `ui.select`, `ui.activate`, `ui.hold` and others) that move a simulated cursor; ENI-Min registers mapper entries plus tools, ENI-Framework registers tools under the intent name. Feedback uses a fixed haptic pulse (0.5 amplitude, 100 ms, 50 Hz) and fires on `select` and `motor_execute` at confidence 0.80. Unsupported flag combinations exit 2 before the runtime starts.
- **Dependencies:** all five default libraries.
- **Tests:** the CLI checks registered with `eni_add_cli_test` in [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt), evaluated by [`tests/integration/cli_check.cmake`](../../tests/integration/cli_check.cmake) (required and forbidden output patterns, a positive counter and the exit status).

### 21. Simulation library

- **Path:** [`sim/`](../../sim/).
- **Responsibility:** a tick-based simulation environment with synthetic EEG and BCI event generators.
- **Public interface:** `eni_sim_init`, `_step`, `_run`, `_stop`, `_reset`, `_get_tick`; `eni_sim_eeg_init`, `_generate`, `_reset`; `eni_sim_bci_init`, `_add_event`, `_generate`, `_reset` ([`sim.h`](../../sim/include/eni/sim.h)).
- **Internal structure:** standalone CMake project `eni_sim` that links only `m`; the `ENI_SIM_BUILD_TESTS` option names `sim/tests/test_sim_eeg.c` and `test_sim_bci.c`, which are not in the repository ([`sim/CMakeLists.txt`](../../sim/CMakeLists.txt)).
- **Dependencies:** `libm` only; it does not use the provider contract.
- **Tests:** none built; no CI job sets `ENI_BUILD_SIM`.

### 22. eIPC streaming integration

- **Path:** [`integrations/eipc_streaming/`](../../integrations/eipc_streaming/).
- **Responsibility:** send sample packets to a remote endpoint over TCP.
- **Public interface:** `eni_stream_init`, `_connect`, `_send`, `_flush`, `_disconnect`, `_get_stats`, `_deinit`; status `eni_stream_status_t`; compression none, delta, RLE ([`eipc_stream.h`](../../integrations/eipc_streaming/include/eni/eipc_stream.h)).
- **Internal structure:** its own packed wire header over a raw socket; links only `eni_common`, not the eIPC SDK.
- **Dependencies:** sockets.
- **Tests:** [`tests/test_eipc_stream.c`](../../tests/test_eipc_stream.c) (label `integration`, built because `ci.yml` sets `ENI_BUILD_EIPC_STREAM=ON`).

### 23. ONI layer

- **Path:** [`integrations/oni/`](../../integrations/oni/).
- **Responsibility:** wrap eNI providers in Open Neuro Interface style contexts with streams, frames and registers.
- **Public interface:** `eni_oni_init`, `_configure_stream`, `_start`, `_read_frame`, `_reg_read`, `_reg_write`, `_stop`, `_deinit`; status `eni_oni_status_t` ([`oni_compliance.h`](../../integrations/oni/include/eni/oni_compliance.h)).
- **Internal structure:** one source; reports a fixed firmware version constant.
- **Dependencies:** `eni_common`.
- **Tests:** none; no CI job sets `ENI_BUILD_ONI`. The name "compliance" is not backed by a conformance test.

### 24. ROS 2 node

- **Path:** [`integrations/ros2/`](../../integrations/ros2/).
- **Responsibility:** publish intents and signals into a ROS 2 graph and receive feedback strings.
- **Public interface:** `eni_ros2_init` and related functions in [`eni_ros2_node.c`](../../integrations/ros2/src/eni_ros2_node.c); messages [`NeuralIntent.msg`](../../integrations/ros2/msg/NeuralIntent.msg) and [`NeuralSignal.msg`](../../integrations/ros2/msg/NeuralSignal.msg); default topics `/eni/intent`, `/eni/signal`, `/eni/feedback`; launch file [`eni_bci.launch.py`](../../integrations/ros2/launch/eni_bci.launch.py).
- **Internal structure:** rclc node with two publishers and one subscriber; the feedback callback prints the received string. Without `rclc` the library builds stub-only; [`integrations/ros2/CMakeLists.txt`](../../integrations/ros2/CMakeLists.txt) names an `include/` directory that does not exist.
- **Dependencies:** `rclc`, `std_msgs`, `sensor_msgs` ([`package.xml`](../../integrations/ros2/package.xml)), unpinned.
- **Tests:** none.

### 25. C++ bindings

- **Path:** [`bindings/cpp/`](../../bindings/cpp/).
- **Responsibility:** RAII C++17 wrappers.
- **Public interface:** `eni::Pipeline` ([`eni.hpp`](../../bindings/cpp/include/eni/eni.hpp)), `eni::Provider`, `eni::ProviderGuard` ([`provider.hpp`](../../bindings/cpp/include/eni/provider.hpp)), `eni::Error`, `eni::Timestamp`, `eni::Event`, `eni::Config` ([`types.hpp`](../../bindings/cpp/include/eni/types.hpp)); example [`basic_pipeline.cpp`](../../bindings/cpp/examples/basic_pipeline.cpp).
- **Internal structure:** `INTERFACE` library `eni_cpp`; the example builds only with `ENI_BUILD_EXAMPLES`, an option declared nowhere else.
- **Dependencies:** `eni_common`.
- **Tests:** none.

### 26. Java, Python and Rust bindings

- **Path:** [`bindings/java/`](../../bindings/java/), [`bindings/python/`](../../bindings/python/), [`bindings/rust/`](../../bindings/rust/).
- **Responsibility:** language bindings outside the CMake build.
- **Public interface:** Java `EniSession` with `start`, `stop`, `pause`, `resume`, `close`, loading `eni_jni` ([`EniSession.java`](../../bindings/java/EniSession.java), [`eni_jni.c`](../../bindings/java/eni_jni.c)); Python `read_edf`, `write_edf`, `read_xdf` over ctypes ([`data_formats.py`](../../bindings/python/eni/data_formats.py)); Rust `extern "C"` declarations for status, config, event and session functions ([`lib.rs`](../../bindings/rust/src/lib.rs)).
- **Internal structure:** the Rust crate compiles a subset of `common/src` with the `cc` crate ([`build.rs`](../../bindings/rust/build.rs)); the Python binding looks for a shared `libeni`.
- **Dependencies:** JNI; ctypes; Rust `cc` 1 ([`Cargo.toml`](../../bindings/rust/Cargo.toml)).
- **Tests:** none.

### 27. Python SDK

- **Path:** [`sdk/python/`](../../sdk/python/).
- **Responsibility:** Python access to providers, DSP, models, decoding, feedback, streams and plots.
- **Public interface:** `ENIProvider`, `DSPPipeline`, `NNModel`, `Decoder`, `FeedbackController`, `ENIError` ([`core.py`](../../sdk/python/eni/core.py)); `NeuralStream`, `BufferedStream` ([`stream.py`](../../sdk/python/eni/stream.py)); `plot_signal`, `plot_psd`, `plot_spectrogram`, `plot_topographic` ([`visualize.py`](../../sdk/python/eni/visualize.py)); example [`live_eeg.py`](../../sdk/python/examples/live_eeg.py).
- **Internal structure:** `_find_library` loads a shared `libeni_common` (`.so`, `.dylib` or `.dll`) from `build/common`, `/usr/local/lib` or `/usr/lib`; the default build produces static libraries. `NNModel.load` loads `.onnx` files through `onnxruntime`, a third model path besides `ENN1` and `.eni_model`.
- **Dependencies:** `numpy>=1.20`; extras `matplotlib`, `plotly`, `pandas` ([`setup.py`](../../sdk/python/setup.py)); optional `onnxruntime`.
- **Tests:** [`sdk/python/tests/`](../../sdk/python/tests/) (five files), run in `ci.yml` job `test-python`.

### 28. Node.js SDK

- **Path:** [`sdk/nodejs/`](../../sdk/nodejs/).
- **Responsibility:** TypeScript API for providers, DSP and decoding.
- **Public interface:** `ENIProvider` (an `EventEmitter`), `DSPPipeline`, `Decoder` and types ([`index.ts`](../../sdk/nodejs/src/index.ts), [`types.ts`](../../sdk/nodejs/src/types.ts)); example [`basic.ts`](../../sdk/nodejs/examples/basic.ts).
- **Internal structure:** pure TypeScript; `poll` returns random samples. `ffi-napi` and `ref-napi` are declared in [`package.json`](../../sdk/nodejs/package.json) but not imported, so the SDK does not call the C library.
- **Dependencies:** caret-range npm packages.
- **Tests:** a Jest script is declared; no test file exists and no workflow runs it.

### 29. Web GUI

- **Path:** [`gui/`](../../gui/).
- **Responsibility:** a browser dashboard of simulated signals.
- **Public interface:** WebSocket `/ws` and `GET /api/status` on port 8765 ([`server.py`](../../gui/backend/server.py)); React front end [`App.tsx`](../../gui/src/App.tsx).
- **Internal structure:** `ENIBridge.generate_sample` synthesizes sine-based samples in Python at 30 frames per second; it does not call the C library.
- **Dependencies:** `fastapi`, `uvicorn` (optional import); React, Vite, Chart.js ([`package.json`](../../gui/package.json)).
- **Tests:** [`tests/unit/test_gui_ws_sample_count.py`](../../tests/unit/test_gui_ws_sample_count.py).

### 30. Python helper packages

- **Path:** [`eni/`](../../eni/) and [`network/`](../../network/).
- **Responsibility:** a pure-Python stand-in package `eni` with the same class names as the SDK, and two IP-based geolocation clients.
- **Public interface:** `ENIProvider`, `DSPPipeline`, `NNModel`, `Decoder`, `FeedbackController` ([`eni/core.py`](../../eni/core.py)); `IPGeolocator` ([`eni/geolocation/ip_geolocator.py`](../../eni/geolocation/ip_geolocator.py)); `EniIPGeolocator` ([`network/ip_geolocator.py`](../../network/ip_geolocator.py)).
- **Internal structure:** three different packages in this repository share the import name `eni` (`eni/`, `sdk/python/eni/`, `bindings/python/eni/`) with different APIs.
- **Dependencies:** `requests` (network client).
- **Tests:** [`tests/unit/test_eni_core.py`](../../tests/unit/test_eni_core.py), [`tests/unit/test_decoder_intent_wrap.py`](../../tests/unit/test_decoder_intent_wrap.py), [`tests/unit/test_ip_geolocator.py`](../../tests/unit/test_ip_geolocator.py), [`tests/unit/test_network_ip_geolocator.py`](../../tests/unit/test_network_ip_geolocator.py).
- **Design placement:** general networking is outside eNI's scope (architecture.md ownership table); EI33 asks for an owner or "retire".

### 31. Model tooling

- **Path:** [`tools/quantize_model.py`](../../tools/quantize_model.py), [`models/README.md`](../../models/README.md).
- **Responsibility:** read and write `.eni_model` files and quantize float32 (v1) to INT8 (v2).
- **Public interface:** CLI `python tools/quantize_model.py --input ... --output ...` and `--info`; functions `quantize_weights`, `dequantize_weights`, `write_eni_model`, `read_eni_model`, `main`.
- **Internal structure:** magic `0x454E4931`, a different header from the runtime `ENN1` blob; `--calibration-data` is accepted and not used ([`models/README.md`](../../models/README.md)). No model file is shipped.
- **Dependencies:** `numpy`; `onnx` for `--info` on ONNX input.
- **Tests:** [`tests/unit/test_quantize_model.py`](../../tests/unit/test_quantize_model.py), [`tests/unit/test_quantize_validation.py`](../../tests/unit/test_quantize_validation.py).

### 32. Test suites

- **Path:** [`tests/`](../../tests/) (C unit tests, [`tests/integration/`](../../tests/integration/), [`tests/mocks/`](../../tests/mocks/), [`tests/stress/`](../../tests/stress/); Python [`tests/unit/`](../../tests/unit/), [`tests/functional/`](../../tests/functional/), [`tests/performance/`](../../tests/performance/), [`tests/simulation/`](../../tests/simulation/)), [`run_all_tests.py`](../../run_all_tests.py), [`conftest.py`](../../conftest.py), [`.coveragerc`](../../.coveragerc), [`codecov.yml`](../../codecov.yml), [`valgrind.supp`](../../valgrind.supp).
- **Responsibility:** verify the C libraries, the CLI and the Python code.
- **Public interface:** `ctest` labels `unit`, `integration` and `stress`; `pytest tests/`; `run_all_tests.py` runs pytest over `tests/unit`, `functional`, `performance` and `simulation`.
- **Internal structure:** [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt) strips `NDEBUG` from release flags so asserts stay active, adds memcheck targets, and defines `eni_add_cli_test`. Two C files are not registered: [`tests/test_emulation_simulation.c`](../../tests/test_emulation_simulation.c) and [`tests/test_performance_benchmarks.c`](../../tests/test_performance_benchmarks.c). The Python functional, performance and simulation suites and [`tests/unit/test_unit_core.py`](../../tests/unit/test_unit_core.py) each hold one test that asserts constants about network stacks and does not import eNI code.
- **Dependencies:** CMake, CTest, pytest, pytest-cov, pandas (CI).
- **Tests:** not applicable; results are covered in [ERROR-HANDLING.md](ERROR-HANDLING.md#pass-fail-and-not-run).

### 33. Build configuration

- **Path:** [`CMakeLists.txt`](../../CMakeLists.txt), [`CMakePresets.json`](../../CMakePresets.json), [`cmake/`](../../cmake/) (`coverage.cmake`, `memcheck.cmake`, `sanitizers.cmake`, `static-analysis.cmake`, `toolchain-arm-cortex-m4.cmake`, `toolchain-riscv32.cmake`), [`build.yaml`](../../build.yaml), [`Doxyfile`](../../Doxyfile).
- **Responsibility:** options, toolchains, presets, analysis hooks and the ebuild entry file.
- **Public interface:** 23 `ENI_BUILD_*`, `ENI_*_ENABLED` and `ENI_PLATFORM_*` options in the top-level file and five `ENI_PROVIDER_*` options; analysis switches `ENI_ENABLE_ASAN`, `_UBSAN`, `_TSAN`, `_MSAN`, `_CPPCHECK`, `_CLANG_TIDY`, `_SCAN_BUILD`, `_INFER`, `_MEMCHECK`, `_COVERAGE`; presets including `windows-debug`, `windows-release`, `arm-cortex-m4`, `riscv32`.
- **Internal structure:** four options are declared and printed but change nothing: `ENI_BUILD_TFLITE`, `ENI_ONNX_ENABLED`, `ENI_WIRELESS_ENABLED`, `ENI_PLATFORM_CONTAINER`. [`build.yaml`](../../build.yaml) sets `ENI_BUILD_TESTS` and `ENI_EIPC_ENABLED` to `ON` and version `0.1.0`.
- **Dependencies:** CMake 3.16 or newer.
- **Tests:** CI configure and build ([EXECUTION-FLOW](EXECUTION-FLOW.md#build-test-and-release-flow)).

### 34. CI workflows

- **Path:** [`.github/workflows/`](../../.github/workflows/) (fifteen files), [`.github/codeql/codeql-config.yml`](../../.github/codeql/codeql-config.yml), [`.github/PULL_REQUEST_TEMPLATE.md`](../../.github/PULL_REQUEST_TEMPLATE.md).
- **Responsibility:** build, test, analyse, simulate, publish documents and release.
- **Public interface:** jobs listed in [EXECUTION-FLOW.md](EXECUTION-FLOW.md#build-test-and-release-flow).
- **Internal structure:** four allowlisted file names (`ci.yml`, `codeql.yml`, `scorecard.yml`, `release.yml`) and eleven others; one reusable call to the organisation linked-issue policy pinned by commit, one to an ebuild workflow that does not exist.
- **Dependencies:** GitHub-hosted actions, EoSim `v1.5.0`, Pandoc ([DEPENDENCY-GRAPH](DEPENDENCY-GRAPH.md#build-and-runtime-dependencies)).
- **Tests:** not applicable.

### 35. Containers

- **Path:** [`Dockerfile`](../../Dockerfile), [`docker/Dockerfile.build`](../../docker/Dockerfile.build), [`docker/Dockerfile.test`](../../docker/Dockerfile.test), [`docker/docker-compose.yml`](../../docker/docker-compose.yml).
- **Responsibility:** container builds for Python tests, native C build and test, and an ARM cross build.
- **Public interface:** stages `test-runner` and `production` in the root `Dockerfile`; stages `build-native`, `build-arm` and `test` in `docker/Dockerfile.build`; compose services `build`, `test`, `cross-arm`.
- **Internal structure:** the root `production` stage starts `app.main:app`, a module that does not exist in this repository; its install steps end with `|| true`.
- **Dependencies:** `python:3.12-slim`, `ubuntu:22.04` by tag.
- **Tests:** none; `release.yml` passes `build_docker: false`.

### 36. Documentation collections

- **Path:** [`docs/`](../): [`book/`](../book/), [`compliance/`](../compliance/), [`qms/`](../qms/), [`site/`](../site/), [`tutorials/`](../tutorials/), [`wiki/`](../wiki/), [`videos/`](../videos/), [`screenshots/`](../screenshots/), the security-audit planning documents, [`manifest.json`](../manifest.json) and this set.
- **Responsibility:** user guides, book, product page, compliance and QMS material, audit planning.
- **Internal structure:** reconciled document by document in the [README](README.md#in-repository-design-documents-and-local-adrs). [`docs/manifest.json`](../manifest.json) holds organisation metadata (repository list, grant status), not eNI design.
- **Dependencies:** Pandoc and the Eisvogel template for the book (`book-build.yml`).
- **Tests:** `book-build.yml` job `validate` counts images, tables and chapters.

### 37. Agent and process documents

- **Path:** [`.ai/`](../../.ai/) (ten role files), [`AGENTS.md`](../../AGENTS.md), [`CLAUDE.md`](../../CLAUDE.md), [`MODES.md`](../../MODES.md), [`ORCHESTRATION.md`](../../ORCHESTRATION.md), [`HANDOFF.md`](../../HANDOFF.md), [`MEMORY.md`](../../MEMORY.md), [`TASKS.md`](../../TASKS.md), [`QUALITY.md`](../../QUALITY.md), [`TESTING.md`](../../TESTING.md), [`VERIFY.md`](../../VERIFY.md), [`llms.txt`](../../llms.txt), [`llms-full.txt`](../../llms-full.txt), [`CONTRIBUTING.md`](../../CONTRIBUTING.md), [`CODE_OF_CONDUCT.md`](../../CODE_OF_CONDUCT.md).
- **Responsibility:** rules for human and agent contributors: roles, modes, hand-offs, task tracking, verification states.
- **Internal structure:** process text only; [`MEMORY.md`](../../MEMORY.md) holds an empty decisions table.
- **Dependencies:** none.
- **Tests:** none.

### 38. Promotional media

- **Path:** [`promo/generate_audio.py`](../../promo/generate_audio.py), [`promo/promo_scene.py`](../../promo/promo_scene.py).
- **Responsibility:** generate the promotional video rendered by `video-build.yml`.
- **Internal structure:** two Python scripts; the rendered video is committed as [`docs/videos/eni_marketing.mp4`](../videos/eni_marketing.mp4).
- **Dependencies:** rendering packages installed by `video-build.yml`.
- **Tests:** none. The organisation design names no home for promotional media in component repositories.

### 39. Committed CTest output

- **Path:** [`Testing/Temporary/CTestCostData.txt`](../../Testing/Temporary/CTestCostData.txt), [`Testing/Temporary/LastTest.log`](../../Testing/Temporary/LastTest.log).
- **Responsibility:** none; these are files CTest writes into a build directory, committed to the repository.
- **Internal structure:** generated text.
- **Tests:** not applicable. A committed test log is not evidence for any commit (ADR-208).

## Extension points

- New signal source: implement `eni_provider_ops_t`; [`providers/template/`](../../providers/template/) is a starting point (not built).
- New stimulator back end: implement `eni_stimulator_ops_t`; the only built back end is [`providers/stimulator_sim/`](../../providers/stimulator_sim/). The design allows other back ends only after separate approval with an independent protection owner (architecture.md, ownership table).
- New decoder: an `eni_decoder_ops_t` table; the CLI selects `energy` or `nn` by name (`lookup_decoder` in [`cli/main.c`](../../cli/main.c)); the framework ensemble accepts up to four.
- Tools: register entries in the tool-call registry ([`common/src/tool_call.c`](../../common/src/tool_call.c)) and mapper entries ([`min/src/mapper.c`](../../min/src/mapper.c)).
- Framework connectors: `eni_fw_connector_ops_t` with a `send` function receives every processed event ([`framework/src/connectors.c`](../../framework/src/connectors.c)).
- Framework filters: `ENI_FW_FILTER_CUSTOM` in the multi-channel signal processor ([`framework/include/eni_fw/signal_processor.h`](../../framework/include/eni_fw/signal_processor.h)).
- Platform: add a source file under [`platform/`](../../platform/) and a branch in [`platform/CMakeLists.txt`](../../platform/CMakeLists.txt).

## Current state

- Pluggable parts use C operation tables (provider, stimulator, decoder, connector), as the older [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) describes.
- ENI-Framework links ENI-Min ([`framework/CMakeLists.txt`](../../framework/CMakeLists.txt)); [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) shows the same direction.
- In the built sources, threads are created only by the recorder and the player ([`common/src/recorder.c`](../../common/src/recorder.c), [`common/src/player.c`](../../common/src/player.c)).
- Nine source directories and four CMake options are present but not wired into the build (§9 to §14, §18, §33).
- A device manager exists ([`common/src/device_manager.c`](../../common/src/device_manager.c)); eAI `bci/` also has a device manager and device back ends, so the two repositories overlap until EI20 moves the eAI code.
- Three Python packages named `eni` and a Node.js SDK that does not call the C library sit beside the C core (§27, §28, §30).

## Target state (v10.2.1)

- One BCI component set: eAI `bci/` device back ends, decoders, pipeline and outputs either merge into the eNI provider, decoder and stimulator contracts or are retired, with the decision recorded (EI20).
- eAI keeps model admission and the tensor runtime (EI20; ADR-207 clause 4); the design does not yet say whether eNI's NN engine and its unwired ML sources fall under it.
- HAL work lives in `eos/hal` (ADR-206 decision 3); biosignal acquisition drivers are an eos driver class (hardware-engineering-reference §7).
- Stimulator back ends other than `stimulator_sim` are added only after separate approval, with an independent protection owner (architecture.md, ownership table).
- General networking stays out of eNI (architecture.md, ownership table; EI33).
- No scaffold or placeholder returns success without doing the work (EI28).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| eAI `bci/` and eNI have overlapping device managers, decoders and pipelines; no merge or retire decision | [`common/src/device_manager.c`](../../common/src/device_manager.c), [`common/src/decoder.c`](../../common/src/decoder.c); eAI `bci/src/device_manager.c`, `decoder_threshold.c`, `pipeline.c` | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| IP geolocation client is general networking, which the design places outside eNI | [`network/ip_geolocator.py`](../../network/ip_geolocator.py), [`eni/geolocation/ip_geolocator.py`](../../eni/geolocation/ip_geolocator.py); architecture.md ownership table | EI33 ([.github#63](https://github.com/embeddedos-org/.github/issues/63)), [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| Older architecture page describes provider threads, a USB reader and a service locator that the code does not have | [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| Design is silent on whether eNI's own NN engine falls under eAI model admission (EC11) | [`common/src/nn.c`](../../common/src/nn.c); EI20 and EC11 name eAI and eLLM only | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| eNI-local HAL conflicts with ADR-206; no interface from eos acquisition drivers to the eNI provider contract | §12, §18; ADR-206 decision 3 | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) ([README gap 4](README.md#gaps)) |
| Unwired ML sources (ONNX, LSTM, CNN, online learning, TFLite Micro, quantization tool, onnxruntime path) have no placement relative to eAI | §10, §14, §27, §31; EI20, EI33 | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) ([README gap 5](README.md#gaps)) |
| `nn` decoder reports results from a heuristic when no model is loaded, and the CLI cannot load a model | [`common/src/decoder.c`](../../common/src/decoder.c), [`cli/main.c`](../../cli/main.c) | EI28 ([.github#61](https://github.com/embeddedos-org/.github/issues/61)) |
| Node.js SDK, the `eni/` stand-in package and the GUI backend return synthetic data without calling the C library | [`sdk/nodejs/src/index.ts`](../../sdk/nodejs/src/index.ts), [`eni/core.py`](../../eni/core.py), [`gui/backend/server.py`](../../gui/backend/server.py) | EI28 ([.github#61](https://github.com/embeddedos-org/.github/issues/61)) |
| Optional targets declared but not built or not buildable: four no-op options, missing `sim/tests` sources, missing ROS 2 `include/`, an undeclared `ENI_BUILD_EXAMPLES`, two unregistered C test files, a container stage that starts a missing module, and committed CTest output | §21, §24, §25, §32, §33, §35, §39 | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) ([SYSTEM-OVERVIEW gaps](SYSTEM-OVERVIEW.md#gaps)) |
| Three Python packages share the import name `eni` with different APIs | [`eni/__init__.py`](../../eni/__init__.py), [`sdk/python/eni/__init__.py`](../../sdk/python/eni/__init__.py), [`bindings/python/eni/__init__.py`](../../bindings/python/eni/__init__.py) | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) ([DEPENDENCY-GRAPH gaps](DEPENDENCY-GRAPH.md#gaps)) |
| No independent protection owner is named for the stimulation path | [`CODEOWNERS`](../../CODEOWNERS) single wildcard rule; architecture.md ownership table | [eNI#131](https://github.com/embeddedos-org/eNI/issues/131) |
