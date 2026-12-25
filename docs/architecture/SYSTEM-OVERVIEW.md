# eNI: system overview

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Purpose and scope

eNI is the organisation's neural-interface and biosignal research component and the single owner of brain-computer-interface (BCI) code in the target design (architecture.md, repository ownership table; adoption map; glossary "BCI ... owned by eNI"). Its scope in this repository is:

- a provider contract for signal sources and a set of simulated providers ([`common/include/eni/provider_contract.h`](../../common/include/eni/provider_contract.h), [`providers/`](../../providers/));
- signal processing, intent decoding and a small fixed-size neural-network engine ([`common/src/dsp.c`](../../common/src/dsp.c), [`common/src/decoder.c`](../../common/src/decoder.c), [`common/src/nn.c`](../../common/src/nn.c));
- a feedback controller that checks stimulation limits before it sends a command to a stimulator back end ([`common/src/feedback.c`](../../common/src/feedback.c), [`common/src/stim_safety.c`](../../common/src/stim_safety.c));
- neural data file input and output for EDF+, BDF+, XDF and a native ENI format, with a recorder and a player ([`common/src/edf.c`](../../common/src/edf.c), [`common/src/bdf.c`](../../common/src/bdf.c), [`common/src/xdf.c`](../../common/src/xdf.c), [`common/src/eni_format.c`](../../common/src/eni_format.c));
- sessions, user profiles, calibration and cross-session transfer ([`common/src/session.c`](../../common/src/session.c), [`common/src/calibration.c`](../../common/src/calibration.c));
- intent-to-tool mapping with a local policy engine and tool registry ([`min/src/mapper.c`](../../min/src/mapper.c), [`common/src/policy.c`](../../common/src/policy.c), [`common/src/tool_call.c`](../../common/src/tool_call.c));
- two runtimes, ENI-Min and ENI-Framework ([`min/`](../../min/), [`framework/`](../../framework/)), and the `eni` command-line tool ([`cli/main.c`](../../cli/main.c));
- optional bindings, SDKs, a simulation library, integrations (eIPC streaming, ONI, ROS 2), a web dashboard and model tooling that are off by default or outside the CMake build ([`README.md`](../../README.md), "What it does" and "Not yet wired in");
- unwired sources for extended DSP, extended NN (ONNX, LSTM, CNN, online learning), a TFLite Micro bridge, a HAL and three more providers ([COMPONENT-DESIGN §9 to §14, §18](COMPONENT-DESIGN.md#9-dsp-extensions-unwired)).

The organisation scopes eNI as "neural-interface and biosignal research, separately authorized data and intended use" (architecture.md, ownership table) and, in the baseline specification, as the "neural/biosignal/BCI domain, restricted intended use and safety/privacy".

## Out of scope

- General networking and baseline control (architecture.md, ownership table, "Must not own" column).
- Real stimulation hardware. The README states eNI "is not intended for use with people or with real stimulation hardware" ([`README.md`](../../README.md)). The organisation design keeps stimulation simulated unless separately approved, with an independent protection owner (architecture.md, ownership table; adoption map).
- Clinical or medical use. eNI is "not a medical device" ([`README.md`](../../README.md)).
- Model admission and the tensor runtime, which stay in eAI (EI20; ADR-207 clause 4).
- HAL and drivers, which the design homes in `eos/hal` and `eos/drivers` (ADR-206 decision 3; hardware-engineering-reference §7).

## Context diagram

```mermaid
flowchart TB
  subgraph eco["EoS organisation repositories"]
    EBUILD["ebuild (EP4 native build)"]
    STACK["embeddedos-stack (eai-edge profile)"]
    EIPC["eIPC (host messaging, EC10 interim)"]
    EAI["eAI (model admission, tensor runtime)"]
    EOS["eos (runtime, HAL, drivers)"]
    EOSIM["EoSim (simulation, BCI harness)"]
  end
  subgraph eni["eNI"]
    CORE["eni_common, eni_min, eni_framework, eni_providers, eni_platform"]
    CLI["eni CLI"]
  end
  subgraph ext["Outside the ecosystem"]
    TCP["TCP stream source (host:port)"]
    FILES["EDF+ / BDF+ / XDF / ENI files"]
    ROS["ROS 2 (optional)"]
    BROWSER["Web browser (gui/, optional)"]
  end
  EBUILD -->|"build.yaml"| CORE
  STACK -.->|"pins a tag (OD-2)"| CORE
  CORE -->|"intent, tool request (optional)"| EIPC
  EAI -.->|"bci/ code moves here (EI20)"| CORE
  CORE -.->|"platform adapter (placeholder)"| EOS
  EOSIM -.->|"nightly install check only; harness feeds eAI bci/"| CORE
  TCP --> CORE
  FILES <--> CORE
  CORE -.-> ROS
  BROWSER -.-> CORE
  CLI --> CORE
```

Dashed arrows are optional, off by default or planned. The eos platform adapter exists in [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) but does not call eos services (see [EXECUTION-FLOW.md](EXECUTION-FLOW.md#current-state)). The EoSim workflows install and check EoSim; they do not run eNI (see [EXECUTION-FLOW.md](EXECUTION-FLOW.md#build-test-and-release-flow)).

## Placement in the organisation design

| Design element | Placement of eNI | Source |
| --- | --- | --- |
| Runtime layer | L7 Intelligence, "eNI research" | architecture.md §1.2 |
| Operational domain | I, "eNI for its domain" | architecture.md, domain table |
| Trust zones (ADR-207) | Not assigned | EI30; [eNI#133](https://github.com/embeddedos-org/eNI/issues/133) |
| Component catalog cluster | None names eNI | baseline/component-catalog.md; [README gap 3](README.md#gaps) |
| Capability register | No entry names eNI | baseline/capability-register.md; [README gap 3](README.md#gaps) |
| Flow matrix | No row names eNI or biosignal data | baseline/flow-matrix.csv; [DATA-FLOW](DATA-FLOW.md#flow-matrix-rows-eni-takes-part-in) |
| Ecosystem diagrams | Not a node in `diagrams/00` to `09` or `baseline/diagrams/01` to `08` | [README traceability](README.md#design-flow-traceability) |
| End-to-end stages | Not named in any stage table | [EXECUTION-FLOW](EXECUTION-FLOW.md#place-in-the-end-to-end-flow) |
| Release scope (ADR-204) | Independent component; also in the integrated `eai-edge` stack | end-to-end-flow.md, minimum path per release scope |

## Deployment and build targets

| Target | How it is selected | Evidence of a build |
| --- | --- | --- |
| Linux host (gcc-12) | Default; `ci.yml` job `test-c` | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) builds and runs CTest with `--no-tests=error`; the master run of 2026-12-12 at `8d4eb23` reported "100% tests passed, 0 tests failed out of 61" (with `ENI_BUILD_EIPC_STREAM=ON`) |
| macOS host (Apple clang) | Default on Apple | README reports 60 passing CTest tests; a local run on 2026-12-15 against `8d4eb23` reproduced "100% tests passed, 0 tests failed out of 60" (not a CI record) |
| Windows host | `CMakePresets.json` presets `windows-debug`, `windows-release` | Not verified; no Windows build job in `ci.yml` |
| ARM Cortex-M4 (bare metal) | Preset `arm-cortex-m4`, toolchain [`cmake/toolchain-arm-cortex-m4.cmake`](../../cmake/toolchain-arm-cortex-m4.cmake) | Static libraries only: the scheduled [`.github/workflows/simulation.yml`](../../.github/workflows/simulation.yml) cross-compiles them (run of 2026-12-15 at `8d4eb23` linked `libeni_common.a`, `libeni_platform.a`, `libeni_providers.a`, `libeni_min.a`). No executable image is built and nothing runs on a target or emulator. The per-push `ci.yml` ARM job builds nothing (see Gaps) |
| RISC-V 32 | Preset `riscv32`, toolchain [`cmake/toolchain-riscv32.cmake`](../../cmake/toolchain-riscv32.cmake) | Not verified; no CI job |
| EoS runtime | `ENI_PLATFORM_EOS=ON` ([`platform/CMakeLists.txt`](../../platform/CMakeLists.txt)) | Not verified; adapter is a placeholder |
| Optional C targets (`eni_sim`, `eni_oni`, `eni_ros2`, `eni_cpp`, `eni_tinyml`, `eni_wireless_bci`) | `ENI_BUILD_SIM`, `ENI_BUILD_ONI`, `ENI_BUILD_ROS2`, `ENI_BUILD_BINDINGS_CPP`; the last two have no option that reaches them | Not verified; no CI job builds them |
| Python SDK | `pip install` from [`sdk/python/`](../../sdk/python/) | Its tests run in `ci.yml` job `test-python`; no package is published by a workflow |
| Node.js SDK, Rust crate, Java binding | [`sdk/nodejs/package.json`](../../sdk/nodejs/package.json), [`bindings/rust/Cargo.toml`](../../bindings/rust/Cargo.toml), [`bindings/java/`](../../bindings/java/) | Not verified; no CI job |
| Container | [`Dockerfile`](../../Dockerfile), [`docker/`](../../docker/) | Not verified; `release.yml` passes `build_docker: false` |

Presets are defined in [`CMakePresets.json`](../../CMakePresets.json).

## Current state

- Builds as five static libraries and one executable with CMake 3.16 or newer and a C11 compiler ([`CMakeLists.txt`](../../CMakeLists.txt), [`common/CMakeLists.txt`](../../common/CMakeLists.txt), [`cli/CMakeLists.txt`](../../cli/CMakeLists.txt)).
- Every default signal source is synthetic or a generic TCP stream; there is no driver for real BCI hardware ([`README.md`](../../README.md); [`providers/CMakeLists.txt`](../../providers/CMakeLists.txt), option text "synthetic data; no hardware attached").
- Several directories hold source that no top-level CMake target compiles: `common/nn/`, `common/dsp/`, `common/feedback/`, `common/hal/`, `common/math/`, `common/tinyml/`, `providers/lsl/`, `providers/template/`, `providers/wireless/` ([`README.md`](../../README.md), "Not yet wired in"; [`common/CMakeLists.txt`](../../common/CMakeLists.txt)). Four options (`ENI_BUILD_TFLITE`, `ENI_ONNX_ENABLED`, `ENI_WIRELESS_ENABLED`, `ENI_PLATFORM_CONTAINER`) are declared and printed but change nothing ([`CMakeLists.txt`](../../CMakeLists.txt)).
- Versions disagree across files: 0.3.0 in [`CMakeLists.txt`](../../CMakeLists.txt), 0.1.0 in [`build.yaml`](../../build.yaml), 0.2.0 in [`sdk/python/setup.py`](../../sdk/python/setup.py) and [`gui/backend/server.py`](../../gui/backend/server.py), 3.0.1 in [`gui/package.json`](../../gui/package.json), [`sdk/nodejs/package.json`](../../sdk/nodejs/package.json) and [`bindings/rust/Cargo.toml`](../../bindings/rust/Cargo.toml), 3.0.0 in [`CITATION.cff`](../../CITATION.cff), and 3.0.1 as the newest entry in [`CHANGELOG.md`](../../CHANGELOG.md). The README acknowledges the CMake and changelog split.
- No repository-local ADRs exist.
- Status claims outside the README are not verified. [`CHANGELOG.md`](../../CHANGELOG.md) calls 3.0.0 and 3.0.1 a "Production Release" with "Release artifacts produced for: Linux x64/arm64, macOS x64/arm64, Windows x64, Docker"; the tags `v3.0.0` and `v3.0.1` exist, but `gh release list` on 2026-12-15 showed no GitHub release for them (newest: `v1.9.0`, and `v1.4.0` is titled "Production Ready"). The documents in [`docs/compliance/`](../compliance/) and [`docs/qms/`](../qms/) map eNI to ISO standards, and [`docs/compliance/traceability_matrix.md`](../compliance/traceability_matrix.md) cites source files that do not exist in this repository (for example `kernel/src/task.c`). Source headers such as [`common/include/eni/types.h`](../../common/include/eni/types.h) carry the line "ISO/IEC 25000 \| ISO/IEC/IEEE 15288:2023". None of these claims has cited evidence here.

## Target state (v10.2.1)

- eNI is the single BCI owner: the BCI code now in eAI `bci/` moves to eNI, and eAI keeps model admission and the tensor runtime (EI20; ADR-207 clause 4).
- Stimulation is human-directed actuation: simulated only unless separately approved, with an independent protection owner (architecture.md, ownership table; adoption map).
- eNI follows local control authority: no direct route from an inference result to an actuator; the controller independently checks mode, bounds, epoch and deadline (ADR-207 clause 2).
- eNI components have a recorded zone (EI30), an owner for the local policy engine and the geolocation client (EI33), and contract rows for their interfaces (EI29).
- Every status statement uses the organisation maturity scale and links evidence (EI16); one version source (EI35).
- eNI appears in the `eai-edge` profile through a single pinned version (OD-2, EC08).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| eAI `bci/` code has not moved to eNI, and this repository has no landing plan for it | eAI `bci/src/` holds device, decoder, pipeline and output sources on eAI's default branch; eNI has no corresponding directory or document | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| The ARM Cortex-M4 cross build is not verified by CI | `ci.yml` job `build-arm` passes `cmake/arm-cortex-m4.cmake`, which does not exist (the file is [`cmake/toolchain-arm-cortex-m4.cmake`](../../cmake/toolchain-arm-cortex-m4.cmake)), and ends both build commands with `\|\| true` | EI18 ([.github#58](https://github.com/embeddedos-org/.github/issues/58)) |
| "Production Release" and "Production Ready" wording, and release artefacts that have no GitHub release, conflict with the audited maturity (Experimental) | [`CHANGELOG.md`](../../CHANGELOG.md); GitHub releases list | EI16 ([.github#57](https://github.com/embeddedos-org/.github/issues/57)) |
| Compliance and QMS documents claim ISO alignment without evidence and cite paths that do not exist here | [`docs/compliance/traceability_matrix.md`](../compliance/traceability_matrix.md), [`docs/compliance/ISO_25000_SQuaRE.md`](../compliance/ISO_25000_SQuaRE.md), [`docs/qms/`](../qms/) | EI16 ([.github#57](https://github.com/embeddedos-org/.github/issues/57)) |
| Version numbers disagree across nine files; no single version source (EC07 "single version source") | Files listed under "Current state" | EI35 ([eOffice#142](https://github.com/embeddedos-org/eOffice/issues/142)), [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| No repository document records the approval route for non-simulated stimulation or names the independent protection owner the design requires | No such document under [`docs/`](../); [`CODEOWNERS`](../../CODEOWNERS) assigns all files to the same four maintainers through one wildcard rule | [eNI#131](https://github.com/embeddedos-org/eNI/issues/131) (key adoption action) |
| The design does not assign eNI components to trust zones (Z0 to Z6) | ADR-207 and architecture.md §5.3 list zones and owners without eNI; eNI combines inference (decoder, NN) and an actuation path (stimulation) | [eNI#133](https://github.com/embeddedos-org/eNI/issues/133), EI30 ([.github#62](https://github.com/embeddedos-org/.github/issues/62)) |
| The component catalog, capability register, flow matrix, ecosystem diagrams and end-to-end stage tables do not place eNI | Table "Placement in the organisation design" above | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) ([README gap 3](README.md#gaps)) |
| Optional targets are declared but not built or not buildable: four options with no effect; `sim/CMakeLists.txt` test option names missing `sim/tests/*.c`; [`integrations/ros2/CMakeLists.txt`](../../integrations/ros2/CMakeLists.txt) names a missing `include/`; `ENI_BUILD_EXAMPLES` is declared nowhere; two C test files are not registered; the root `Dockerfile` `production` stage starts `app.main:app`, which does not exist; CTest output is committed under `Testing/Temporary/` | [`CMakeLists.txt`](../../CMakeLists.txt), [`sim/CMakeLists.txt`](../../sim/CMakeLists.txt), [`bindings/cpp/CMakeLists.txt`](../../bindings/cpp/CMakeLists.txt), [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt), [`Dockerfile`](../../Dockerfile), [`Testing/Temporary/LastTest.log`](../../Testing/Temporary/LastTest.log) | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
