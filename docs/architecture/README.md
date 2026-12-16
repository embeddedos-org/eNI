# eNI: architecture document set

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This directory is the eNI architecture set required by the organisation engineering standard and backlog item EI17. It follows the organisation architecture template in the standard set variant: all eight files, written from this repository's code and scaled to its size. Every current-state statement cites a path in this repository at commit `8d4eb23`. Target-state statements cite the organisation ADR, contract (EC), backlog item (EB:Bnn or EInn) or open decision (OD-n) they come from.

The older single-page [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) stays in place. Where it disagrees with the code, the code is authoritative, and the disagreement is listed in [In-repository design documents](#in-repository-design-documents-and-local-adrs) below.

## Role in the ecosystem

| Field | Value | Source |
| --- | --- | --- |
| Runtime layer | L7 Intelligence ("eNI research") | architecture.md §1.2 |
| Operational domain | I (intelligence), for its own domain ("eNI for its domain") | architecture.md, domain ownership table |
| Role | Neural interface and BCI owner | Adoption map row for eNI |
| Audited maturity | Experimental (Phase 1 audit, 2026-12-15) | Adoption map |
| Self-declared status | "Experimental / research"; "not a medical device and is not intended for use with people or with real stimulation hardware" | [`README.md`](../../README.md), "Status" section |
| Architecture variant | Standard set | Adoption map |
| Key adoption action | Stimulation stays simulated unless separately approved; single BCI owner, receiving the eAI `bci/` code (EI20) | Adoption map |
| Baseline specification row | "neural/biosignal/BCI domain, restricted intended use and safety/privacy" | baseline/EoS_v10_Engineering_Specification.md, repository role table |

eNI is a C11 library and command-line tool (CMake project `ENI`, version 0.3.0 in [`CMakeLists.txt`](../../CMakeLists.txt)). It takes simulated brain-computer-interface (BCI) and biosignal input, runs digital signal processing (DSP), decoding and small neural-network inference, and turns the result into intent events, local tool calls and feedback or stimulation commands. All signal sources in the default build are simulated or generic network streams, and the stimulator path drives a simulated stimulator only ([`README.md`](../../README.md); [`providers/CMakeLists.txt`](../../providers/CMakeLists.txt)). Around the C core the repository also holds optional integrations, bindings, SDKs, a web dashboard, model tooling, a test tree and fifteen workflow files; each has its own subsection in [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md).

```mermaid
flowchart LR
  SIM["Simulated sources (simulator, eeg, neuralink)"] --> ENI["eNI (L7, BCI owner)"]
  NET["Generic TCP stream (host:port)"] --> ENI
  ENI -->|"intent events (optional eIPC bridge)"| EIPC["eIPC (host messaging)"]
  ENI -->|"stimulation commands"| STIM["stimulator_sim (simulated only)"]
  EBUILD["ebuild (engineering plane)"] -->|"build.yaml (EC01)"| ENI
  STACK["embeddedos-stack (eai-edge profile)"] -.->|"pins eNI tag (OD-2)"| ENI
  EAI["eAI bci/ (to move, EI20)"] -.->|"target: BCI code moves to eNI"| ENI
  EOSIM["EoSim BCI harness (feeds eAI bci/ today)"] -.->|"no eNI binding yet"| ENI
```

## Audited maturity

Experimental, per the Phase 1 audit recorded in the adoption map (eNI row). The repository's own [`README.md`](../../README.md) "Status" section says "Experimental / research". No production, medical or safety claim is made by this set; release and compliance wording in other repository files is listed as a gap in [SYSTEM-OVERVIEW.md](SYSTEM-OVERVIEW.md#gaps).

## Document index

| File | Contents |
| --- | --- |
| [SYSTEM-OVERVIEW.md](SYSTEM-OVERVIEW.md) | Purpose, scope, out of scope, context diagram, build targets, placement in the ecosystem design |
| [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) | One subsection per subsystem (39), with path, responsibility, public interface, internal structure, dependencies and tests; diagrams for the large subsystems |
| [DATA-FLOW.md](DATA-FLOW.md) | Events, signal frames, model formats, neural data files, profiles, configuration, wire formats; flow-matrix rows with required authority and negative acceptance |
| [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md) | Toolchains, packages, CI actions with pins and where pinned, internal link graph, organisation repositories consumed and consuming |
| [EXECUTION-FLOW.md](EXECUTION-FLOW.md) | CLI entry points, Min and Framework tick loops, feedback path, workflow jobs, place in the build DAG (diagram 05), update loop (07), qualification lanes (08) and end-to-end stages |
| [ERROR-HANDLING.md](ERROR-HANDLING.md) | All local status-code sets, retries, stimulation limits, pass, fail and not-run mapping for every lane, logging |
| [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md) | Assets, assumed zones, forbidden flows F28 to F34 as required controls, keys, supply chain, controls present and required |

### Subsystem coverage

Status: "described" means the subsystem has its own subsection in [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) with path, responsibility, interface, structure, dependencies and tests. "Not placed" means the organisation design names no home for it (see [Design-flow traceability](#design-flow-traceability)).

| # | Subsystem | Path | Where described | Status |
| --- | --- | --- | --- | --- |
| 1 | Common core | [`common/src/`](../../common/src/), [`common/include/eni/`](../../common/include/eni/) | [COMPONENT-DESIGN §1](COMPONENT-DESIGN.md#1-common-core) | Described |
| 2 | DSP | [`common/src/dsp.c`](../../common/src/dsp.c) | [COMPONENT-DESIGN §2](COMPONENT-DESIGN.md#2-dsp) | Described |
| 3 | Decoders | [`common/src/decoder.c`](../../common/src/decoder.c) | [COMPONENT-DESIGN §3](COMPONENT-DESIGN.md#3-decoders) | Described |
| 4 | NN engine | [`common/src/nn.c`](../../common/src/nn.c) | [COMPONENT-DESIGN §4](COMPONENT-DESIGN.md#4-nn-engine) | Described; EC11 scope undecided |
| 5 | Stimulation limits and feedback | [`common/src/stim_safety.c`](../../common/src/stim_safety.c), [`common/src/feedback.c`](../../common/src/feedback.c) | [COMPONENT-DESIGN §5](COMPONENT-DESIGN.md#5-stimulation-limits-and-feedback) | Described; zone not placed (EI30) |
| 6 | Data formats, recorder, player | [`common/src/`](../../common/src/) (`data_format.c`, `edf.c`, `bdf.c`, `xdf.c`, `eni_format.c`, `annotation.c`, `recorder.c`, `player.c`) | [COMPONENT-DESIGN §6](COMPONENT-DESIGN.md#6-data-formats-recorder-and-player) | Described |
| 7 | Sessions, profiles, calibration, transfer | [`common/src/`](../../common/src/) (`session.c`, `profile.c`, `calibration.c`, `transfer.c`) | [COMPONENT-DESIGN §7](COMPONENT-DESIGN.md#7-sessions-profiles-calibration-and-transfer) | Described |
| 8 | eIPC bridge | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) | [COMPONENT-DESIGN §8](COMPONENT-DESIGN.md#8-eipc-bridge) | Described |
| 9 | DSP extensions (unwired) | [`common/dsp/`](../../common/dsp/) | [COMPONENT-DESIGN §9](COMPONENT-DESIGN.md#9-dsp-extensions-unwired) | Described; not built |
| 10 | NN extensions (unwired) | [`common/nn/`](../../common/nn/) | [COMPONENT-DESIGN §10](COMPONENT-DESIGN.md#10-nn-extensions-unwired) | Described; not built; not placed |
| 11 | Feedback loop (unwired) | [`common/feedback/`](../../common/feedback/) | [COMPONENT-DESIGN §11](COMPONENT-DESIGN.md#11-feedback-loop-unwired) | Described; not built |
| 12 | HAL (unwired) | [`common/hal/`](../../common/hal/) | [COMPONENT-DESIGN §12](COMPONENT-DESIGN.md#12-hal-unwired) | Described; conflicts with ADR-206 |
| 13 | Math headers | [`common/math/`](../../common/math/) | [COMPONENT-DESIGN §13](COMPONENT-DESIGN.md#13-math-headers) | Described; not built |
| 14 | TinyML bridge (unwired) | [`common/tinyml/`](../../common/tinyml/) | [COMPONENT-DESIGN §14](COMPONENT-DESIGN.md#14-tinyml-bridge-unwired) | Described; not built; not placed |
| 15 | ENI-Min runtime | [`min/`](../../min/) | [COMPONENT-DESIGN §15](COMPONENT-DESIGN.md#15-eni-min-runtime) | Described |
| 16 | ENI-Framework runtime | [`framework/`](../../framework/) | [COMPONENT-DESIGN §16](COMPONENT-DESIGN.md#16-eni-framework-runtime) | Described |
| 17 | Built providers | [`providers/`](../../providers/) (`simulator`, `eeg`, `neuralink`, `generic`, `stimulator_sim`) | [COMPONENT-DESIGN §17](COMPONENT-DESIGN.md#17-built-providers) | Described |
| 18 | Unwired providers | [`providers/lsl/`](../../providers/lsl/), [`providers/template/`](../../providers/template/), [`providers/wireless/`](../../providers/wireless/) | [COMPONENT-DESIGN §18](COMPONENT-DESIGN.md#18-unwired-providers) | Described; not built |
| 19 | Platform layer | [`platform/`](../../platform/) | [COMPONENT-DESIGN §19](COMPONENT-DESIGN.md#19-platform-layer) | Described |
| 20 | CLI | [`cli/`](../../cli/) | [COMPONENT-DESIGN §20](COMPONENT-DESIGN.md#20-cli) | Described |
| 21 | Simulation library | [`sim/`](../../sim/) | [COMPONENT-DESIGN §21](COMPONENT-DESIGN.md#21-simulation-library) | Described; not built in CI |
| 22 | eIPC streaming | [`integrations/eipc_streaming/`](../../integrations/eipc_streaming/) | [COMPONENT-DESIGN §22](COMPONENT-DESIGN.md#22-eipc-streaming-integration) | Described |
| 23 | ONI layer | [`integrations/oni/`](../../integrations/oni/) | [COMPONENT-DESIGN §23](COMPONENT-DESIGN.md#23-oni-layer) | Described; not built in CI |
| 24 | ROS 2 node | [`integrations/ros2/`](../../integrations/ros2/) | [COMPONENT-DESIGN §24](COMPONENT-DESIGN.md#24-ros-2-node) | Described; not built in CI |
| 25 | C++ bindings | [`bindings/cpp/`](../../bindings/cpp/) | [COMPONENT-DESIGN §25](COMPONENT-DESIGN.md#25-c-bindings) | Described; not built in CI |
| 26 | Java, Python and Rust bindings | [`bindings/java/`](../../bindings/java/), [`bindings/python/`](../../bindings/python/), [`bindings/rust/`](../../bindings/rust/) | [COMPONENT-DESIGN §26](COMPONENT-DESIGN.md#26-java-python-and-rust-bindings) | Described; not built in CI |
| 27 | Python SDK | [`sdk/python/`](../../sdk/python/) | [COMPONENT-DESIGN §27](COMPONENT-DESIGN.md#27-python-sdk) | Described |
| 28 | Node.js SDK | [`sdk/nodejs/`](../../sdk/nodejs/) | [COMPONENT-DESIGN §28](COMPONENT-DESIGN.md#28-nodejs-sdk) | Described; not built in CI |
| 29 | Web GUI | [`gui/`](../../gui/) | [COMPONENT-DESIGN §29](COMPONENT-DESIGN.md#29-web-gui) | Described |
| 30 | Python helper packages | [`eni/`](../../eni/), [`network/`](../../network/) | [COMPONENT-DESIGN §30](COMPONENT-DESIGN.md#30-python-helper-packages) | Described; general networking outside eNI scope (EI33) |
| 31 | Model tooling | [`tools/`](../../tools/), [`models/`](../../models/) | [COMPONENT-DESIGN §31](COMPONENT-DESIGN.md#31-model-tooling) | Described |
| 32 | Test suites | [`tests/`](../../tests/), [`run_all_tests.py`](../../run_all_tests.py), [`conftest.py`](../../conftest.py) | [COMPONENT-DESIGN §32](COMPONENT-DESIGN.md#32-test-suites) | Described |
| 33 | Build configuration | [`CMakeLists.txt`](../../CMakeLists.txt), [`CMakePresets.json`](../../CMakePresets.json), [`cmake/`](../../cmake/), [`build.yaml`](../../build.yaml), [`Doxyfile`](../../Doxyfile) | [COMPONENT-DESIGN §33](COMPONENT-DESIGN.md#33-build-configuration) | Described |
| 34 | CI workflows | [`.github/workflows/`](../../.github/workflows/), [`.github/codeql/`](../../.github/codeql/) | [COMPONENT-DESIGN §34](COMPONENT-DESIGN.md#34-ci-workflows), [EXECUTION-FLOW](EXECUTION-FLOW.md#build-test-and-release-flow) | Described |
| 35 | Containers | [`Dockerfile`](../../Dockerfile), [`docker/`](../../docker/) | [COMPONENT-DESIGN §35](COMPONENT-DESIGN.md#35-containers) | Described; not verified |
| 36 | Documentation collections | [`docs/`](../) | [COMPONENT-DESIGN §36](COMPONENT-DESIGN.md#36-documentation-collections), [reconciliation](#in-repository-design-documents-and-local-adrs) | Described |
| 37 | Agent and process documents | [`.ai/`](../../.ai/), [`AGENTS.md`](../../AGENTS.md), [`CLAUDE.md`](../../CLAUDE.md) and others | [COMPONENT-DESIGN §37](COMPONENT-DESIGN.md#37-agent-and-process-documents) | Described |
| 38 | Promotional media | [`promo/`](../../promo/) | [COMPONENT-DESIGN §38](COMPONENT-DESIGN.md#38-promotional-media) | Described; not placed |
| 39 | Committed CTest output | [`Testing/Temporary/`](../../Testing/Temporary/) | [COMPONENT-DESIGN §39](COMPONENT-DESIGN.md#39-committed-ctest-output) | Described; generated output under version control |

## Design-flow traceability

This table traces eNI to the organisation design flow material: the [component catalog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/component-catalog.md) clusters, the [capability register](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/capability-register.md) entries, the baseline [flow matrix](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/flow-matrix.csv) flows (written "flow Fnn"), the ecosystem diagrams, the [end-to-end flow](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md) stages and the contracts.

Summary finding: the design names eNI only in the architecture ownership table, the adoption map, the baseline repository-role table, ADR-207 (reference ratifier; clause 4 "BCI to eNI"), the glossary ("BCI ... owned by eNI") and backlog items EI20, EI28, EI29, EI30, EI33 and EI35. No catalog cluster, no capability-register owner column, no flow-matrix row, no ecosystem diagram node and no end-to-end stage table names eNI or biosignal/BCI work. Every row below that relates eNI to a cluster, entry, flow or node is therefore this set's mapping from the code to the nearest design element, not a placement the design makes. That absence is tracked as a gap ([Gaps](#gaps), row 3).

| Kind | Design item | eNI relation | Status | Evidence or reason |
| --- | --- | --- | --- | --- |
| Catalog cluster | Protection/control (eos and independent hardware) | Stimulation limit check before any stimulator call | Partial | [`common/src/stim_safety.c`](../../common/src/stim_safety.c), [`common/src/feedback.c`](../../common/src/feedback.c); output is simulated only; the cluster requires an independent veto, which is not implemented and is a precondition for non-simulated output ([eNI#131](https://github.com/embeddedos-org/eNI/issues/131)) |
| Catalog cluster | Drivers (eos/upstream) | Biosignal acquisition is a driver class homed in eos (hardware-engineering-reference §7, "Sensor / acquisition ... biosignal") | Not implemented | No driver in eNI; providers are synthetic ([`providers/CMakeLists.txt`](../../providers/CMakeLists.txt)); no interface from an eos driver to the eNI provider contract is defined (gap row 4) |
| Catalog cluster | BSP/HAL (eos) | eNI carries its own HAL in [`common/hal/`](../../common/hal/) (not built) | Not implemented (conflicts with ADR-206 decision 3) | ADR-206 decision 3 ("Extend `eos/hal` and `eos/drivers`"; no separate HAL homes); gap row 4 |
| Catalog cluster | eIPC and broker (eIPC/upstream Mosquitto) | Consumer of the eIPC C SDK | Partial | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c), built only with `ENI_EIPC_ENABLED`; EC10 fields missing ([eNI#137](https://github.com/embeddedos-org/eNI/issues/137)) |
| Catalog cluster | Model management (eAI/eFirmware) | eNI loads in-memory `ENN1` blobs; tools write `.eni_model`; unwired ONNX and TFLite loaders | Not implemented (not placed by the design) | [`common/src/nn.c`](../../common/src/nn.c), [`tools/quantize_model.py`](../../tools/quantize_model.py), [`common/nn/src/onnx_loader.c`](../../common/nn/src/onnx_loader.c); EI20 names only eAI and eLLM (gap row 5; [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) for the formats) |
| Catalog cluster | Accelerator worker (eAI delegates) | Unwired TFLite Micro bridge | Not implemented (not placed by the design) | [`common/tinyml/src/tflite_micro_bridge.c`](../../common/tinyml/src/tflite_micro_bridge.c); gap row 5 |
| Catalog cluster | Observability (eos/eObserve/eSec) | In-process counters, audit ring, health monitor | Partial | [`framework/src/observability.c`](../../framework/src/observability.c), [`framework/src/health.c`](../../framework/src/health.c); no export to an organisation sink |
| Catalog cluster | Trust/key/identity/policy (eSec) | Local policy engine with allow, deny, confirm and default-deny | Not implemented (not placed by the design) | [`common/src/policy.c`](../../common/src/policy.c); relation to eFlow and eSec authorization undecided ([eNI#134](https://github.com/embeddedos-org/eNI/issues/134), EI33) |
| Catalog cluster | Durable workflow (eFlow) | Intent-to-tool mapping and local tool execution | Not implemented (not placed by the design) | [`min/src/mapper.c`](../../min/src/mapper.c), [`min/src/tool_bridge.c`](../../min/src/tool_bridge.c), [`framework/src/orchestrator.c`](../../framework/src/orchestrator.c); [eNI#134](https://github.com/embeddedos-org/eNI/issues/134) |
| Catalog cluster | Simulation/HIL (EoSim/ePhysicalAI-PCB-Hardware-Designs) | eNI is the target consumer of simulated biosignals | Not implemented | No workflow passes an eNI artefact to EoSim ([`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml), [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml)); the EoSim BCI harness feeds the eAI `bci/` type (EoSim `docs/bci-harness-spec.md`); gap row 6 |
| Catalog cluster | Build/SDK/CI (ebuild/.github/EoStudio) | Native CMake build consumed by ebuild; organisation linked-issue policy | Partial | [`build.yaml`](../../build.yaml), [`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml); release call target missing (EI18) |
| Catalog cluster | Domain packages (eos-health/eos-aero/later domain) | Restricted intended use matches this cluster's "specific intended use" shape | Not implemented (not placed by the design) | The cluster names eos-health and eos-aero only; gap row 3 |
| Catalog cluster | Operator UX (gateway UI/eApps) | [`gui/`](../../gui/) is a local dashboard of simulated samples | Not applicable | Not an operator console; no authorized intent or approval path ([`gui/backend/server.py`](../../gui/backend/server.py)) |
| Register entry | Owner column naming eNI | None of the 292 entries names eNI or BCI/biosignal work as owner or scope | Not implemented (not placed by the design) | capability-register.md and .json; gap row 3 |
| Register entry | G10 ePermissions (eSec) | Keyword match on "permission" only; eNI's policy engine is not an application sandbox | Not applicable | Owner is eSec and the OS-native sandbox |
| Register entry | CP04 Unified error codes | `eni_status_t`, 15 values | Partial | [`common/include/eni/types.h`](../../common/include/eni/types.h); not namespaced (EI02, EC17) |
| Register entry | CP05 Common event model | `eni_event_t` carries version, type, timestamp and source | Partial | [`common/include/eni/event.h`](../../common/include/eni/event.h); no units, validity or origin identity ([eNI#132](https://github.com/embeddedos-org/eNI/issues/132)) |
| Register entry | CP03 Common configuration format | Key/value and JSON configuration | Partial | [`common/src/config.c`](../../common/src/config.c); no schema version or migration |
| Register entry | J04 eModelOpt (eAI engineering tools) | float32 to INT8 quantization of `.eni_model` | Not implemented (not placed by the design) | [`tools/quantize_model.py`](../../tools/quantize_model.py); gap row 5 |
| Register entry | J08 eFederation (eAI research lane) and V1020 model and weight update continuity | Unwired online-learning module with checkpoint save and load | Not implemented (not placed by the design) | [`common/nn/src/online_learning.c`](../../common/nn/src/online_learning.c); gap row 5 |
| Register entry | V1015 Model bundle real execution, "no silent mock fallback" (eAI) | The `nn` decoder uses a heuristic when no model is loaded; the CLI cannot load one | Partial | [`common/src/decoder.c`](../../common/src/decoder.c) (`nn_decode`), [`cli/main.c`](../../cli/main.c); applies only if eNI's engine is in EC11 scope ([eNI#137](https://github.com/embeddedos-org/eNI/issues/137)); reporting tracked by EI28 |
| Register entry | V1021 Independent protection and common-cause analysis; HW22 Independent control/protection | Stimulation path | Not implemented | Simulated output only; required before any non-simulated back end ([eNI#131](https://github.com/embeddedos-org/eNI/issues/131)) |
| Register entry | V1029 Clinical and domain separation (HC0 to HC4) | eNI biosignal research and stimulation | Not implemented (not placed by the design) | README says "not a medical device"; the design does not say which HC gate applies to eNI; gap row 3 |
| Register entry | V1003 Default-deny flow matrix | eNI must deny flows F28 to F34 | Partial | Local default-deny switch `eni_policy_set_default_deny` ([`common/src/policy.c`](../../common/src/policy.c)); no negative test per forbidden flow ([SECURITY-ARCHITECTURE](SECURITY-ARCHITECTURE.md#forbidden-flows-f28-to-f34-required-controls)) |
| Register entry | V1032 Public claims and repository maturity truth | Status and compliance wording in this repository | Not implemented | [`CHANGELOG.md`](../../CHANGELOG.md), [`docs/compliance/`](../compliance/) (EI16) |
| Register entry | V1023 Secure supply-chain evidence | Release inputs, SBOM, signature | Not implemented | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) (EB:B13) |
| Flow | flow F01 Z0 capture to Z0 control | Provider samples, normalizer and per-channel calibration | Partial | [`min/src/normalizer.c`](../../min/src/normalizer.c), [`common/src/calibration.c`](../../common/src/calibration.c); synthetic input; zone not placed ([eNI#133](https://github.com/embeddedos-org/eNI/issues/133)) |
| Flow | flow F02 Z0 control to Z0 output driver | Feedback controller to stimulator back end | Partial | [`common/src/feedback.c`](../../common/src/feedback.c), [`providers/stimulator_sim/stimulator_sim.c`](../../providers/stimulator_sim/stimulator_sim.c); single simulated output |
| Flow | flow F03 Z0 protection to Z0 output stage | Independent protection | Not implemented | See V1021 row; [eNI#131](https://github.com/embeddedos-org/eNI/issues/131) |
| Flow | flow F04 Z0 capture to Z3 inference worker | Provider events to DSP and decoder | Partial | [`min/src/service.c`](../../min/src/service.c) (`eni_min_service_tick`); in-process, zone not placed ([eNI#133](https://github.com/embeddedos-org/eNI/issues/133)) |
| Flow | flow F05 Z0 device publisher to Z2 broker/eventd | Intent publication over eIPC; stream packets over TCP | Partial | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c), [`integrations/eipc_streaming/src/eipc_stream.c`](../../integrations/eipc_streaming/src/eipc_stream.c); no epoch or freshness ([eNI#137](https://github.com/embeddedos-org/eNI/issues/137)) |
| Flow | flow F07 and flow F08 workflow authorization and scoped request | eNI decides and executes tool calls locally | Not implemented (not placed by the design) | [`min/src/tool_bridge.c`](../../min/src/tool_bridge.c), [`framework/src/orchestrator.c`](../../framework/src/orchestrator.c); [eNI#134](https://github.com/embeddedos-org/eNI/issues/134) |
| Flow | flow F15 Z3 model worker to Z2 aid/eventd | Decoded intent with confidence | Partial | [`common/include/eni/event.h`](../../common/include/eni/event.h); no model, version or quality field (EC11, [eNI#132](https://github.com/embeddedos-org/eNI/issues/132)) |
| Flow | flow F17 authorized producer to Z1 auditd | In-memory audit ring | Partial | [`framework/src/observability.c`](../../framework/src/observability.c); no append to an organisation audit sink (Z1 has no implementation, EI19) |
| Flow | flow F24 and flow F25 CI to independent signer to artifact service | Release candidates from this repository | Not implemented | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) calls a missing workflow (EI18); `ci.yml` job `release` publishes an unsigned source tarball |
| Flow | flow F28 to flow F34 (forbidden) | Must deny | Not implemented (required control; no negative test) | Listed one by one in [SECURITY-ARCHITECTURE](SECURITY-ARCHITECTURE.md#forbidden-flows-f28-to-f34-required-controls) and [DATA-FLOW](DATA-FLOW.md#flow-matrix-rows-eni-takes-part-in) |
| Diagram | `diagrams/00-end-to-end-flow.mmd`, nodes S4, S5, S7, S12 | Native build, verification, release, feedback | Partial | eNI not named; see [EXECUTION-FLOW](EXECUTION-FLOW.md#place-in-the-end-to-end-flow) |
| Diagram | `diagrams/02-ownership-and-dependencies.mmd`, node AI ("eAI, eLLM, eDB, eFlow, eVera") | eNI is an L7 repository but is not in the node | Not implemented (not placed by the design) | Gap row 3 |
| Diagram | `diagrams/05-build-dag.mmd`, nodes ENV, FW, VERIFY, REL | Host and cross builds; declared test suites; release candidate | Partial | [EXECUTION-FLOW](EXECUTION-FLOW.md#place-in-the-build-dag-diagram-05) |
| Diagram | `diagrams/06-runtime.mmd`, nodes S, INF, C, LIM, ACT | Acquisition, inference, controller, protection, actuator all exist inside one eNI process | Not implemented (not placed by the design) | INF names "eAI or eLLM" only; [eNI#133](https://github.com/embeddedos-org/eNI/issues/133) |
| Diagram | `diagrams/07-update-feedback.mmd`, nodes INC, ISSUE, TEST | Issues and CI only; eNI has no device update path | Partial | [EXECUTION-FLOW](EXECUTION-FLOW.md#update-and-feedback-loop-diagram-07) |
| Diagram | `diagrams/08-qualification-lanes.mmd`, nodes E0, G5 | G0 claims (EI16); G5 for the eai-edge AI profile | Partial | [EXECUTION-FLOW](EXECUTION-FLOW.md#qualification-lanes-diagram-08) |
| Diagram | `baseline/diagrams/01-system.mmd`, nodes S, I, C, P, D | Same mapping as diagram 06 | Not implemented (not placed by the design) | [eNI#133](https://github.com/embeddedos-org/eNI/issues/133) |
| Diagram | `baseline/diagrams/06-control-authority.mmd` | Controller states BOOT to PROTECTIVE | Not implemented | Stimulation path has no controller state machine; service states are INIT, RUNNING, STOPPED, ERROR ([`min/include/eni_min/service.h`](../../min/include/eni_min/service.h)) |
| Diagram | `diagrams/04`, `diagrams/09`, `baseline/diagrams/02` to `05` | Hardware authorization, storage, silicon, daemons, update | Not applicable | eNI builds no hardware, image, storage or gateway daemon |
| Stage | 1 Intent and discovery | eNI as a native CMake project | Not applicable | No eNI-specific responsibility |
| Stage | 2 Engineering plan | `build.yaml` read by ebuild | Partial | [`build.yaml`](../../build.yaml); version disagrees with CMake |
| Stage | 4 Native build | CMake host and cross builds | Partial | [`CMakeLists.txt`](../../CMakeLists.txt), [`cmake/toolchain-arm-cortex-m4.cmake`](../../cmake/toolchain-arm-cortex-m4.cmake) |
| Stage | 5 Verification | CTest and pytest; no receipts; no EoSim lane | Partial | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml); gap row 6 |
| Stage | 6 Composition | Pinned by embeddedos-stack `eai-edge` | Partial | OD-2 |
| Stage | 7 Release | Two tag paths, neither signed | Not implemented | [`.github/workflows/release.yml`](../../.github/workflows/release.yml), [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| Stage | 8, 9, 11 Factory, deploy, update | No device image | Not applicable | eNI ships libraries and a host CLI only |
| Stage | 10 Operate | Local runtimes, policy, audit ring, stimulation limit check | Partial | [`min/src/service.c`](../../min/src/service.c), [`framework/src/service.c`](../../framework/src/service.c); stage 10 table does not name eNI |
| Stage | 12 Feedback and change | Issues, adoption issue, gap checklist | Implemented | [eNI#131](https://github.com/embeddedos-org/eNI/issues/131), [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| Contract | EC01 Product intent envelope (producer of a native file) | `build.yaml` | Partial | [`build.yaml`](../../build.yaml) |
| Contract | EC03 Hardware validation and authorization | Keyword match only | Not applicable | eNI produces and consumes no hardware receipt |
| Contract | EC06 Test receipt (consumer of the format, producer of evidence) | None | Not implemented | EI04, EI28 |
| Contract | EC07 Component release (each producer repository) | None | Not implemented | No component manifest; version strings disagree across nine files |
| Contract | EC08 Stack lock | Pinned by embeddedos-stack | Partial | OD-2 |
| Contract | EC10 Observation / request / result | Intent and tool request over eIPC | Partial | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) |
| Contract | EC11 Model bundle and task | `ENN1` engine; scope undecided | Not implemented (not placed by the design) | [`common/src/nn.c`](../../common/src/nn.c); [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| Contract | EC17 Status/error | `eni_status_t` and five other local code sets | Partial | [ERROR-HANDLING](ERROR-HANDLING.md#error-model-and-codes) |
| Contract | EC18 Time/counter | `eni_timestamp_t` (seconds, nanoseconds) on every event | Partial | [`common/include/eni/types.h`](../../common/include/eni/types.h); no epoch, clock source or counter |
| Contract | eNI biosignal frames, intent events, stimulation commands | No row in the index | Not implemented (not placed by the design) | [eNI#132](https://github.com/embeddedos-org/eNI/issues/132), EI29 |

## Organisation ADRs

No ratification or reference record exists in this repository yet; there is no `decisions/` or `docs/adr/` directory at this commit. The adoption issue lists the record as an open step.

| ADR | Kind | Local consequence | Record (to add) | Status |
| --- | --- | --- | --- | --- |
| ADR-207 Keep C/I/O/A domains, seven trust zones and local control authority | Reference | eNI receives the BCI code from eAI (clause 4); no direct path from inference to an actuator (clause 2), which for eNI covers the stimulation path; record current home versus target owner for each role (consequences table) | `decisions/RATIFY-ADR-207.md` | Not recorded; ADR-207 is Proposed in the organisation register |

These ADRs are cited by this set but need no record from eNI: ADR-205 (identities, keys and signing), ADR-206 (HAL work belongs in `eos/hal`; see [COMPONENT-DESIGN §12](COMPONENT-DESIGN.md#12-hal-unwired)), ADR-208 (typed evidence; a timeout or a stub is never a pass).

## Contracts produced and consumed

No row of the contract index names eNI as producer or consumer. The rows below apply to eNI through a general producer clause, a backlog item it co-owns, or an interface the code already uses. The full status per contract is in the traceability table above.

| ID | Contract | eNI relation | Current binding in this repository |
| --- | --- | --- | --- |
| EC01 | Product intent envelope | Native `build.yaml` that ebuild consumes | [`build.yaml`](../../build.yaml) (backend `cmake`) |
| EC06 | Test receipt | Evidence for eNI's own suites | None |
| EC07 | Component release | "Each producer repository" | None; no component manifest |
| EC08 | Stack lock / coherent release | eNI is pinned by the embeddedos-stack `eai-edge` profile (OD-2) | Consumer side only; not in this repository |
| EC10 | Observation / request / result | Intent and tool-request messages through the optional eIPC bridge | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) (built only with `ENI_EIPC_ENABLED`) |
| EC11 | Model bundle and task | EI20 (co-owned); the eNI NN engine loads model blobs | [`common/src/nn.c`](../../common/src/nn.c) (`ENN1` blob); no EC11 binding |
| EC17 | Status/error | "All runtime components" | [`common/include/eni/types.h`](../../common/include/eni/types.h) (`eni_status_t`); not namespaced in the contract index |
| EC18 | Time/counter | Timestamps on every event | [`common/include/eni/types.h`](../../common/include/eni/types.h) (`eni_timestamp_t`) |

## Backlog items owned

eNI appears in the `owner_repo` list of five backlog items in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml).

| Item | Title | eNI share | GitHub issue |
| --- | --- | --- | --- |
| EI20 | eAI model admission and decomposition | Co-owner: "BCI code to eNI" acceptance criterion | [embeddedos-org/eAI#199](https://github.com/embeddedos-org/eAI/issues/199) |
| EI28 | Typed results and not-run reporting in component repositories | Owner repository: no scaffold or placeholder test counted as a pass | [embeddedos-org/.github#61](https://github.com/embeddedos-org/.github/issues/61) |
| EI30 | Trust-zone and plane placement for unplaced components | Owner repository: "eNI inference code and its stimulation path" | [embeddedos-org/.github#62](https://github.com/embeddedos-org/.github/issues/62) |
| EI33 | Owners for unassigned components and tracks | Owner repository: "the eNI local policy engine and IP geolocation client" | [embeddedos-org/.github#63](https://github.com/embeddedos-org/.github/issues/63) |
| EI35 | Licence and version metadata consistency | Owner repository: one version source | [embeddedos-org/eOffice#142](https://github.com/embeddedos-org/eOffice/issues/142) |

Items eNI does not own but whose acceptance criteria name eNI or apply to files in this repository: EI29 contract index coverage ("eNI biosignal frames, intent events and stimulation commands", [embeddedos-org/embeddedos-stack#71](https://github.com/embeddedos-org/embeddedos-stack/issues/71)), EI16 claims and evidence cleanup ([embeddedos-org/.github#57](https://github.com/embeddedos-org/.github/issues/57)), EI18 evidence store and CI hygiene ([embeddedos-org/.github#58](https://github.com/embeddedos-org/.github/issues/58)), EI15 private security advisories ([embeddedos-org/.github#56](https://github.com/embeddedos-org/.github/issues/56)) and EI17 architecture doc set ([embeddedos-org/ebuild#571](https://github.com/embeddedos-org/ebuild/issues/571)). Workflow consolidation for this repository is open as [embeddedos-org/eNI#129](https://github.com/embeddedos-org/eNI/issues/129).

## In-repository design documents and local ADRs

No repository-local ADR exists at this commit: there is no `decisions/`, `docs/adr/` or `adr/` directory, and [`MEMORY.md`](../../MEMORY.md) "Decisions" records "None recorded yet". Adding the ADR directory with `RATIFY-ADR-207.md` is a step of the adoption issue.

| Document | What it is | Reconciliation |
| --- | --- | --- |
| [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) | Single-page layer view, design patterns, data flow, dependency graph, threading model, configuration example | Superseded by this set, with conflicts: the threading model names provider threads and a USB reader that do not exist (tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137)); it names a "Service Locator" in the framework layer, but no registry or locator exists in [`framework/src/`](../../framework/src/); its dependency graph shows `eni_platform ← eni_common`, while CMake links `eni_platform` to `eni_common` and common sources call platform functions, a two-way dependency ([COMPONENT-DESIGN §19](COMPONENT-DESIGN.md#19-platform-layer)). The layer table and vtable pattern agree with the code |
| [`docs/PRODUCT_OVERVIEW.md`](../PRODUCT_OVERVIEW.md), [`docs/COMPETITIVE_ANALYSIS.md`](../COMPETITIVE_ANALYSIS.md) | Product and comparison pages | Not design documents; maturity wording is in scope of EI16 |
| [`docs/BUILDING.md`](../BUILDING.md), [`docs/GETTING_STARTED.md`](../GETTING_STARTED.md), [`docs/tutorials/`](../tutorials/), [`docs/wiki/`](../wiki/) | Build and usage guides | Agree: every `eni_*` function they name is declared in a header (checked with `rg` on 2026-12-16); platform status claims are covered by [SYSTEM-OVERVIEW](SYSTEM-OVERVIEW.md#deployment-and-build-targets) |
| [`docs/book/book.md`](../book/book.md) | Book manuscript built by `book-build.yml` | Conflict with the code: it names 52 of its 67 distinct `eni_*` functions that no header declares (for example `eni_init`, `eni_min_init`, `eni_nn_load_onnx`, `eni_welch_psd`); gap row 7 |
| [`models/README.md`](../../models/README.md) | Model format notes | Agrees with this set ([DATA-FLOW](DATA-FLOW.md#data-objects-and-formats)) |
| [`docs/on-device-inference-reference.md`](../on-device-inference-reference.md) | Reference evidence pack on external on-device inference designs | Agrees; reference material, no eNI design decision |
| [`docs/audit-scope.md`](../audit-scope.md), [`docs/security-audit-proposal.md`](../security-audit-proposal.md), [`docs/security-audit-model-loading.md`](../security-audit-model-loading.md), [`docs/security-audit-tensor-transport.md`](../security-audit-tensor-transport.md), [`docs/security-audit-stimulation-output.md`](../security-audit-stimulation-output.md) | Planning and threat-model documents for a proposed eNI and eIPC security audit ([eNI#38](https://github.com/embeddedos-org/eNI/issues/38)) | Agree in scope with [SECURITY-ARCHITECTURE](SECURITY-ARCHITECTURE.md); this set does not restate their content, and findings follow EI15 |
| [`docs/compliance/`](../compliance/), [`docs/qms/`](../qms/) | ISO mapping, risk register, traceability matrix, QMS | Conflict with the audited maturity and with the code (cited paths missing); EI16 |
| [`.ai/architect.md`](../../.ai/architect.md) and the other [`.ai/`](../../.ai/) role files, [`AGENTS.md`](../../AGENTS.md), [`CLAUDE.md`](../../CLAUDE.md), [`MODES.md`](../../MODES.md), [`ORCHESTRATION.md`](../../ORCHESTRATION.md), [`HANDOFF.md`](../../HANDOFF.md), [`VERIFY.md`](../../VERIFY.md), [`QUALITY.md`](../../QUALITY.md), [`TESTING.md`](../../TESTING.md) | Contributor and agent process rules | Agree; process documents, no architecture decision. [`VERIFY.md`](../../VERIFY.md) states the same pass, fail and not-run separation as ADR-208 |
| [`SECURITY.md`](../../SECURITY.md), [`SECURITY-STANDARDS.md`](../../SECURITY-STANDARDS.md) | Disclosure policy and coding standard | Agree; `SECURITY.md` lists supported version 0.1.x, part of the version gap ([eNI#137](https://github.com/embeddedos-org/eNI/issues/137)) |

## Organisation design

- Package: <https://github.com/embeddedos-org/.github/tree/master/docs/ecosystem>
- End-to-end flow: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md>
- Adoption map: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/adoption-map.md>
- Architecture template: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/architecture-template.md>
- ADR-207: <https://github.com/embeddedos-org/.github/blob/master/decisions/ADR-207-runtime-domains-trust-zones-and-local-control-authority.md>
- Adoption issue: [embeddedos-org/eNI#131](https://github.com/embeddedos-org/eNI/issues/131)
- Backlog issues: [EI20, eAI#199](https://github.com/embeddedos-org/eAI/issues/199), [EI28, .github#61](https://github.com/embeddedos-org/.github/issues/61), [EI30, .github#62](https://github.com/embeddedos-org/.github/issues/62), [EI33, .github#63](https://github.com/embeddedos-org/.github/issues/63), [EI35, eOffice#142](https://github.com/embeddedos-org/eOffice/issues/142)

## How to keep the set current

1. When a pull request changes a cited path, update the statement that cites it in the same pull request.
2. When a pull request adds a top-level directory, a CMake target or a workflow file, add a row to the subsystem coverage table and a subsection to [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md).
3. After a merge that changes behaviour, update "Last verified against" in each file that was re-checked, with the new short commit SHA.
4. Keep current state and target state apart. Never move a target-state statement into current state without a cited path, test or CI job.
5. When the organisation design places eNI (catalog, register, flow matrix, diagrams, EI30 zones), replace the "not placed by the design" rows of the traceability table with the design's placement.
6. When a gap is closed, remove its row from the Gaps table and name the closing pull request in the commit message. When a new gap is found, add a row with its tracking item, or "untracked" and open an issue.
7. Run `npx -y markdownlint-cli2 "docs/architecture/*.md"` with the organisation `.markdownlint.json` before review.

## Gap tracking

The gaps in this set that no existing backlog item covered are tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) (one checklist; P1 gaps have their own linked issues). Organisation-level gaps found in the same pass became backlog items EI27 to EI35 in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml). Gaps found in the second pass (2026-12-16, design-flow traceability) are in the "Second pass" section of [eNI#137](https://github.com/embeddedos-org/eNI/issues/137); those whose fix belongs in the organisation design are tracked there by EI36 to EI40 in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml) or by open decisions OD-13 to OD-16 ([open decisions](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/open-decisions.md)).

## Gaps

| # | Gap | Evidence | Tracked by |
| --- | --- | --- | --- |
| 1 | No ADR directory and no ADR-207 reference record | No `decisions/` or `docs/adr/` directory at `8d4eb23`; adoption issue step 1 | [eNI#131](https://github.com/embeddedos-org/eNI/issues/131) |
| 2 | No contract row covers eNI's own interfaces (intent events, biosignal frames, stimulation commands) | [`common/include/eni/event.h`](../../common/include/eni/event.h), [`common/include/eni/stimulator.h`](../../common/include/eni/stimulator.h); contract index has no eNI row | [eNI#132](https://github.com/embeddedos-org/eNI/issues/132) |
| 3 | The design flow material does not place eNI: no component-catalog cluster, no capability-register entry, no flow-matrix row, no ecosystem-diagram node and no end-to-end stage table names eNI or BCI/biosignal acquisition, decoding or stimulation, and the design does not say which health intended-use gate (HC0 to HC4, register V1029) applies to eNI's research use | component-catalog.md, capability-register.md/.json, flow-matrix.csv, `diagrams/02` node AI, `diagrams/06` node INF, end-to-end-flow.md stage tables; eNI code in [`common/src/`](../../common/src/), [`providers/`](../../providers/) | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| 4 | eNI carries its own HAL (SPI, I2C, GPIO, UART, ADC) and an unwired wireless provider built on it, while ADR-206 decision 3 puts HAL work in `eos/hal`; the design homes biosignal acquisition drivers in eos (hardware-engineering-reference §7) but defines no interface from an eos driver to the eNI provider contract | [`common/hal/include/eni/hal.h`](../../common/hal/include/eni/hal.h), [`providers/wireless/CMakeLists.txt`](../../providers/wireless/CMakeLists.txt), [`common/include/eni/provider_contract.h`](../../common/include/eni/provider_contract.h); ADR-206 decision 3 | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| 5 | Unwired machine-learning sources in eNI (ONNX loader, LSTM, CNN decoder, online learning with checkpoints, TFLite Micro bridge, INT8 quantization tool, Python `NNModel` on onnxruntime) have no placement relative to eAI's tensor runtime and model admission; EI20 places only "BCI code" and EI33 lists only the policy engine and IP geolocation client | [`common/nn/`](../../common/nn/), [`common/tinyml/`](../../common/tinyml/), [`tools/quantize_model.py`](../../tools/quantize_model.py), [`sdk/python/eni/core.py`](../../sdk/python/eni/core.py) (`NNModel.load`); EI20, EI33 acceptance criteria; register J04, J08, V1020 | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| 6 | No verification lane exercises an eNI artefact in EoSim, and the EoSim BCI harness feeds the eAI `bci/` signal type that EI20 moves to eNI; no plan binds the harness to the eNI provider contract | [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml) and [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml) run EoSim's own platforms only; EoSim `docs/bci-harness-spec.md` ("feeding the eAI `bci/` intent decoder") | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| 7 | The book manuscript documents 52 functions that no header declares (of 67 distinct `eni_*` names it uses) | [`docs/book/book.md`](../book/book.md); headers in [`common/include/eni/`](../../common/include/eni/), [`min/include/eni_min/`](../../min/include/eni_min/), [`framework/include/eni_fw/`](../../framework/include/eni_fw/) | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
