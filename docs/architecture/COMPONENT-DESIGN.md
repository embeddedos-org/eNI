# eNI: component design

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Component table

Owner for every path is the same set of four maintainers, named in the single wildcard rule (`*`) of [`CODEOWNERS`](../../CODEOWNERS); no path has a separate owner.

Built by default:

| Component | Path | Responsibility | CMake target |
| --- | --- | --- | --- |
| Common core | [`common/src/`](../../common/src/), [`common/include/eni/`](../../common/include/eni/) | Types and status codes, events, logging, key/value and JSON configuration, policy engine, tool-call registry, provider contract, recovery, memory pool, device manager | `eni_common` ([`common/CMakeLists.txt`](../../common/CMakeLists.txt)) |
| DSP | [`common/src/dsp.c`](../../common/src/dsp.c) | FFT, power spectral density, epoching, feature extraction | part of `eni_common` (`ENI_BUILD_DSP`) |
| Decoder | [`common/src/decoder.c`](../../common/src/decoder.c) | Energy-based and NN-based intent decoders | part of `eni_common` (`ENI_BUILD_DECODER`) |
| NN engine | [`common/src/nn.c`](../../common/src/nn.c), [`common/include/eni/nn.h`](../../common/include/eni/nn.h) | Fixed-size dense, conv1d and batch-norm inference from an in-memory `ENN1` blob | part of `eni_common` (`ENI_BUILD_NN`) |
| Stimulation limits and feedback | [`common/src/stim_safety.c`](../../common/src/stim_safety.c), [`common/src/feedback.c`](../../common/src/feedback.c) | Amplitude, duration, interval and daily-count limits checked before a stimulation command | part of `eni_common` (`ENI_BUILD_STIMULATOR`) |
| Data formats | [`common/src/data_format.c`](../../common/src/data_format.c), `edf.c`, `bdf.c`, `xdf.c`, `eni_format.c`, `annotation.c`, `recorder.c`, `player.c` in [`common/src/`](../../common/src/) | Read and write EDF+, BDF+, XDF and native ENI files; annotations; background recorder and player | part of `eni_common` (`ENI_BUILD_DATA_FORMATS`) |
| Sessions and calibration | `session.c`, `profile.c`, `calibration.c`, `transfer.c` in [`common/src/`](../../common/src/) | Session state machine, user profiles with per-channel calibration, calibration and transfer | part of `eni_common` (`ENI_BUILD_SESSION`) |
| ENI-Min runtime | [`min/src/`](../../min/src/) | Single-pipeline tick loop: input, normalizer, DSP, decoder, filter, mapper, tool bridge, feedback | `eni_min` ([`min/CMakeLists.txt`](../../min/CMakeLists.txt)) |
| ENI-Framework runtime | [`framework/src/`](../../framework/src/) | Provider manager, stream bus, router, orchestrator, connectors, health monitor, observability | `eni_framework` ([`framework/CMakeLists.txt`](../../framework/CMakeLists.txt)) |
| Providers | [`providers/`](../../providers/) | `simulator`, `eeg` (synthetic), `neuralink` (synthetic), `generic` (TCP client, not on bare metal), `stimulator_sim` | `eni_providers` ([`providers/CMakeLists.txt`](../../providers/CMakeLists.txt)) |
| Platform layer | [`platform/`](../../platform/) | Threads, mutexes, condition variables, atomics, time; one of `linux`, `macos`, `windows`, `posix`, `eos` | `eni_platform` ([`platform/CMakeLists.txt`](../../platform/CMakeLists.txt)) |
| CLI | [`cli/main.c`](../../cli/main.c) | `run-min`, `run-fw`, `info`, `version`, `help` | `eni` ([`cli/CMakeLists.txt`](../../cli/CMakeLists.txt)) |

Optional or outside the CMake build:

| Component | Path | State |
| --- | --- | --- |
| eIPC bridge | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) | Compiled only with `ENI_EIPC_ENABLED`, which adds `../eipc/sdk/c` ([`CMakeLists.txt`](../../CMakeLists.txt)) |
| eIPC streaming | [`integrations/eipc_streaming/`](../../integrations/eipc_streaming/) | `ENI_BUILD_EIPC_STREAM`; its own TCP packet framing with delta and RLE compression; links only `eni_common` ([`integrations/eipc_streaming/CMakeLists.txt`](../../integrations/eipc_streaming/CMakeLists.txt)) |
| ROS 2 node | [`integrations/ros2/`](../../integrations/ros2/) | `ENI_BUILD_ROS2`, off |
| ONI layer | [`integrations/oni/`](../../integrations/oni/) | `ENI_BUILD_ONI`, off |
| Simulation library | [`sim/`](../../sim/) | `ENI_BUILD_SIM`, off; synthetic EEG and BCI generators |
| C++ bindings | [`bindings/cpp/`](../../bindings/cpp/) | `ENI_BUILD_BINDINGS_CPP`, off |
| Java, Python, Rust bindings | [`bindings/java/`](../../bindings/java/), [`bindings/python/`](../../bindings/python/), [`bindings/rust/`](../../bindings/rust/) | Not built by CMake |
| Python SDK | [`sdk/python/`](../../sdk/python/) | ctypes wrapper that expects a shared `libeni_common`; the default build produces static libraries ([`README.md`](../../README.md)) |
| Node.js SDK | [`sdk/nodejs/`](../../sdk/nodejs/) | TypeScript, `ffi-napi` |
| Web front end | [`gui/`](../../gui/) | React and Vite front end; FastAPI WebSocket backend that serves simulated data ([`gui/backend/server.py`](../../gui/backend/server.py)) |
| Python helpers | [`eni/`](../../eni/), [`network/`](../../network/) | Helper package and an IP-based geolocation client |
| Model tool | [`tools/quantize_model.py`](../../tools/quantize_model.py) | float32 to INT8 conversion for the `.eni_model` format |
| Unwired sources | `common/nn/`, `common/dsp/`, `common/feedback/`, `common/hal/`, `common/math/`, `common/tinyml/`, `providers/lsl/`, `providers/template/`, `providers/wireless/` | No top-level CMake target ([`README.md`](../../README.md), "Not yet wired in") |

## Public interfaces

| Interface | Header | Shape |
| --- | --- | --- |
| Status codes | [`common/include/eni/types.h`](../../common/include/eni/types.h) | `eni_status_t`, 15 values from `ENI_OK` to `ENI_ERR_OVERFLOW` |
| Events | [`common/include/eni/event.h`](../../common/include/eni/event.h) | `eni_event_t` with type (intent, features, raw, control, feedback), timestamp, source and a payload union |
| Provider contract | [`common/include/eni/provider_contract.h`](../../common/include/eni/provider_contract.h) | `eni_provider_ops_t`: `init`, `poll`, `start`, `stop`, `shutdown` |
| Stimulator contract | [`common/include/eni/stimulator.h`](../../common/include/eni/stimulator.h) | `eni_stimulator_ops_t`: `init`, `stimulate`, `stop`, `get_status`, `shutdown` |
| Stimulation limits | [`common/include/eni/stim_safety.h`](../../common/include/eni/stim_safety.h) | `eni_stim_safety_init`, `eni_stim_safety_check`, `eni_stim_safety_record` |
| Policy | [`common/include/eni/policy.h`](../../common/include/eni/policy.h) | Rules with action classes safe, controlled, restricted; verdicts allow, deny, confirm; `eni_policy_set_default_deny` |
| Tool calls | [`common/include/eni/tool_call.h`](../../common/include/eni/tool_call.h) | Registry, `eni_tool_exec` |
| Platform | [`platform/include/eni_platform/`](../../platform/include/eni_platform/) | Threads, mutexes, condition variables, atomics, monotonic time |
| Min runtime | [`min/include/eni_min/`](../../min/include/eni_min/) | `eni_min_service_init`, `_start`, `_tick`, `_stop`, `_shutdown` |
| Framework runtime | [`framework/include/eni_fw/`](../../framework/include/eni_fw/) | `eni_fw_service_init`, `_add_provider`, `_start`, `_tick`, `_stop`, `_shutdown` |
| CLI | [`cli/main.c`](../../cli/main.c) | Exit 0 on success, 1 for an unknown command, 2 (`CLI_EXIT_USAGE`) for bad options |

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
  COMMON -.->|"ENI_EIPC_ENABLED"| EIPCSDK
```

Edges follow `target_link_libraries` in [`cli/CMakeLists.txt`](../../cli/CMakeLists.txt), [`framework/CMakeLists.txt`](../../framework/CMakeLists.txt), [`min/CMakeLists.txt`](../../min/CMakeLists.txt), [`providers/CMakeLists.txt`](../../providers/CMakeLists.txt), [`platform/CMakeLists.txt`](../../platform/CMakeLists.txt) and [`common/CMakeLists.txt`](../../common/CMakeLists.txt).

## Extension points

- New signal source: implement `eni_provider_ops_t`; [`providers/template/`](../../providers/template/) is a starting point (not built).
- New stimulator back end: implement `eni_stimulator_ops_t`; the only built back end is [`providers/stimulator_sim/`](../../providers/stimulator_sim/).
- New decoder: decoder ops selected by name in the CLI (`energy`, `nn`; [`cli/main.c`](../../cli/main.c)).
- Tools: register entries in the tool-call registry ([`common/src/tool_call.c`](../../common/src/tool_call.c)).
- Framework connectors: [`framework/src/connectors.c`](../../framework/src/connectors.c) broadcasts each processed event to registered connectors.
- Platform: add a source file under [`platform/`](../../platform/) and a branch in [`platform/CMakeLists.txt`](../../platform/CMakeLists.txt).

## Current state

- Pluggable parts use C operation tables (provider, stimulator, decoder), as the older [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) describes.
- ENI-Framework links ENI-Min ([`framework/CMakeLists.txt`](../../framework/CMakeLists.txt)); [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) shows the same direction.
- [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) "Threading Model" describes "Provider threads: one per data source (e.g., USB reader)". In the built sources, threads are created only by the recorder and the player ([`common/src/recorder.c`](../../common/src/recorder.c), [`common/src/player.c`](../../common/src/player.c)); no provider creates a thread and no USB provider exists. That statement is not verified.
- A device manager exists ([`common/src/device_manager.c`](../../common/src/device_manager.c)); eAI `bci/` also has a device manager and device back ends, so the two repositories overlap until EI20 moves the eAI code.
- The IP geolocation client ([`network/ip_geolocator.py`](../../network/ip_geolocator.py), [`eni/geolocation/ip_geolocator.py`](../../eni/geolocation/ip_geolocator.py)) is two different files with the same name.

## Target state (v10.2.1)

- One BCI component set: eAI `bci/` device back ends, decoders, pipeline and outputs either merge into the eNI provider, decoder and stimulator contracts or are retired, with the decision recorded (EI20).
- eAI keeps model admission and the tensor runtime; whether the eNI NN engine is in scope of eAI model admission is not stated by the design (EI20, EC11).
- Stimulator back ends other than `stimulator_sim` are added only after separate approval, with an independent protection owner (architecture.md, ownership table).
- General networking stays out of eNI (architecture.md, ownership table).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| eAI `bci/` and eNI have overlapping device managers, decoders and pipelines; no merge or retire decision | [`common/src/device_manager.c`](../../common/src/device_manager.c), [`common/src/decoder.c`](../../common/src/decoder.c); eAI `bci/src/device_manager.c`, `decoder_threshold.c`, `pipeline.c` | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| IP geolocation client is general networking, which the design places outside eNI | [`network/ip_geolocator.py`](../../network/ip_geolocator.py), [`eni/geolocation/ip_geolocator.py`](../../eni/geolocation/ip_geolocator.py); architecture.md ownership table "Must not own: general networking" | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| Older architecture page describes provider threads and a USB reader that the code does not have | [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) "Threading Model" | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| Design is silent on whether eNI's own NN engine falls under eAI model admission (EC11) | [`common/src/nn.c`](../../common/src/nn.c); EI20 and EC11 name eAI and eLLM only | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
