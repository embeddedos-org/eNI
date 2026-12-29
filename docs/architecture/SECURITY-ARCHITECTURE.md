# eNI: security architecture

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This file describes assets, trust boundaries, controls that exist and controls the design requires. Open security findings are tracked through private security advisories (backlog item EI15); this document does not describe them. Vulnerabilities are reported as described in [`SECURITY.md`](../../SECURITY.md).

## Assets

| Asset | Where it lives | Why it matters |
| --- | --- | --- |
| Biosignal recordings | EDF+, BDF+, XDF and ENI files written by the recorder and writers ([`common/src/recorder.c`](../../common/src/recorder.c), [`common/src/eni_format.c`](../../common/src/eni_format.c)) | Neural data about a person; the design treats it as separately authorized data with an intended use |
| Subject and user profiles | Session subject ID and metadata ([`common/src/session.c`](../../common/src/session.c)); profile JSON with user ID, device ID and calibration ([`common/src/profile.c`](../../common/src/profile.c)) | Links recordings and calibration to a person |
| Stimulation commands and limits | `eni_stim_params_t` ([`common/include/eni/stimulator.h`](../../common/include/eni/stimulator.h)); limits ([`common/include/eni/stim_safety.h`](../../common/include/eni/stim_safety.h)) | Human-directed actuation path |
| Decoder models | `ENN1` blobs ([`common/src/nn.c`](../../common/src/nn.c)); `.eni_model` files ([`tools/quantize_model.py`](../../tools/quantize_model.py)); ONNX files loaded by the Python SDK ([`sdk/python/eni/core.py`](../../sdk/python/eni/core.py)) | Decide which intent is produced |
| Policy rules and configuration | [`common/src/policy.c`](../../common/src/policy.c), [`common/src/config.c`](../../common/src/config.c) | Decide which tool calls run |
| eIPC credentials | HMAC key and service ID passed by the caller to the eIPC bridge ([`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c)) | Peer authentication on the eIPC channel |
| Audit ring | In-memory intent audit entries ([`framework/src/observability.c`](../../framework/src/observability.c)) | Record of which intents led to which outcome |
| Source, CI and release outputs | This repository; [`.github/workflows/`](../../.github/workflows/) | Integrity of what others build and pin (embeddedos-stack, ebuild) |

## Trust boundaries and zones

ADR-207 defines seven trust zones: Z0 device controller and protection; Z1 identity, policy, keys and audit; Z2 local services; Z3 model workers, apps, agents and parsers; Z4 maintenance; Z5 engineering, CI, simulation and offline signing; Z6 site, fleet and cloud. Diagram `diagrams/06-runtime.mmd` draws them for a gateway and a device, and `baseline/diagrams/01-system.mmd` gives the same chain for the system. The organisation design does not assign eNI components to zones; EI30 asks for "eNI inference code and its stimulation path" to be placed ([eNI#133](https://github.com/embeddedos-org/eNI/issues/133), [.github#62](https://github.com/embeddedos-org/.github/issues/62)). The mapping below follows the zone definitions and the nodes of diagram 06 only. It is an assumption for review, not a decision.

| Boundary | Crossing | Diagram 06 node | Assumed zone by definition |
| --- | --- | --- | --- |
| Signal input | Provider poll from simulated sources, a TCP stream (`generic` provider, [`providers/generic/generic.c`](../../providers/generic/generic.c)) or a file reader | S "Sensor + HAL and driver" for acquisition; parsers belong to Z3 | Acquisition Z0; network and file parsers Z3 |
| Decision | Decoder and NN produce intents; the policy engine decides tool calls ([`min/src/tool_bridge.c`](../../min/src/tool_bridge.c), [`framework/src/orchestrator.c`](../../framework/src/orchestrator.c)) | INF "optional bounded inference Z3"; POL "eSec trust policy Z1" | Z3 for inference; authorization belongs to eFlow and eSec (ADR-207 clause 2) |
| Actuation | Feedback controller to stimulator back end, after the limit check | C "Deterministic controller Z0", LIM "Function-specific protection", ACT "Actuator" | Z0 |
| Messaging | eIPC bridge, streaming integration and ROS 2 topics to remote peers | BRK "MQTT broker Z2" (nearest node) | Z2 or Z3 to the peer's zone |
| Operator UI | Browser to the GUI backend WebSocket ([`gui/backend/server.py`](../../gui/backend/server.py)) | API "operator API Z2" (nearest node) | Z3 (apps) |
| Engineering | CI, release and simulation workflows | Not in diagram 06; Z5 in `diagrams/00-end-to-end-flow.mmd` | Z5 |

Diagram `diagrams/04-hardware-authorization.mmd` (HardwareGenerationGate) does not apply: eNI produces no hardware artefact and calls no protected generator.

```mermaid
flowchart LR
  subgraph z3["Assumed Z3: parsers and inference"]
    PROV["Network and file input (generic, player)"]
    DEC["DSP, decoder, NN"]
    POL["eNI policy engine (placement: EI33)"]
  end
  subgraph z0["Assumed Z0: acquisition, control and protection"]
    ACQ["Acquisition (simulated providers today)"]
    LIM["Stimulation limit check"]
    STIM["stimulator_sim (only built back end)"]
  end
  subgraph ext["Outside eNI"]
    TCP["TCP stream source"]
    PEER["eIPC peer or ROS 2 graph"]
    UI["Browser"]
  end
  subgraph z5["Z5: engineering and CI"]
    CI["GitHub Actions workflows"]
  end
  TCP -->|"boundary: network input"| PROV
  ACQ --> DEC
  PROV --> DEC --> POL
  DEC -->|"boundary: actuation request (flow F28 must be denied as a direct path)"| LIM --> STIM
  POL -->|"boundary: eIPC (HMAC key)"| PEER
  UI -->|"boundary: WebSocket"| z3
  CI -.->|"builds and publishes"| z3
```

## Forbidden flows F28 to F34: required controls

The baseline flow matrix lists seven forbidden flows. Each is a control the design requires of every component that can take part in it; the evidence the design asks for is a negative test in the owning repository's `ci.yml` (end-to-end-flow.md stage 10, evidence lane). The "eNI scope" column says which eNI parts the control applies to; it does not state that a flow is possible today.

| Flow | Matrix row | eNI scope | Required control | Existing local mechanism that the control builds on | Negative test in this repository |
| --- | --- | --- | --- | --- | --- |
| flow F28 | Z3 any to Z0 output or driver: DENY | Decoder and NN output; the stimulation path | Inference reaches the stimulator only as a request that the Z0 controller checks independently for mode, sensor state, bounds, epoch and deadline (ADR-207 clause 2); the protection function has an independent owner (architecture.md ownership table; register V1021) | Feedback controller with `eni_stim_safety_check` between the intent and the stimulator ops ([`common/src/feedback.c`](../../common/src/feedback.c), [`framework/src/feedback.c`](../../framework/src/feedback.c)); only `stimulator_sim` is built ([`providers/CMakeLists.txt`](../../providers/CMakeLists.txt)) | None for the flow itself; limit tests exist ([`tests/test_stim_safety.c`](../../tests/test_stim_safety.c)) |
| flow F29 | Z3 any to Z1 key export or audit delete: DENY | eIPC credentials handed to the bridge; the audit ring | No eNI path exports a key or deletes an audit record; audit goes to an append-only Z1 sink when one exists (EI19) | eNI holds no long-term key; the HMAC key is passed through to the eIPC SDK ([`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c)) | None |
| flow F30 | Z2 ordinary or Z3 any to Z4 activation or slot write: DENY | None today | eNI never gains a maintenance or update path | eNI has no update or slot-write code | Not applicable |
| flow F31 | Z5 coding agent or CI identity to Z5 production signing key: DENY | eNI workflows and contributor agents | No workflow or agent identity in this repository signs or approves a release (ADR-205; EB:B13) | No signing step exists in eNI's workflows; contributor rules say the implementer does not approve their own work ([`CLAUDE.md`](../../CLAUDE.md) rule 4, [`.ai/release.md`](../../.ai/release.md)) | None |
| flow F32 | Z6 cloud or fleet to Z0 actuator: DENY | Network inputs (`generic` provider, eIPC, streaming, ROS 2) | No remote input becomes a stimulation command without the local controller's checks | Feedback fires only from local feedback rules on intents ([`common/src/feedback.c`](../../common/src/feedback.c)); the ROS 2 feedback subscriber only prints the received string ([`integrations/ros2/src/eni_ros2_node.c`](../../integrations/ros2/src/eni_ros2_node.c)) | None |
| flow F33 | Z3 model worker to arbitrary network or device node: DENY unless a separate provider or accelerator contract allows it | Decoder and NN code; the network clients held in the same repository (`generic` provider, streaming integration, geolocation clients) | Inference runs without network or device access; network clients sit in a separately placed component (EI30, EI33) | None specific | None |
| flow F34 | MQTT any topic to Z0 raw actuation: DENY without authenticated ingress checks | Any message-bus input (`ENI_TRANSPORT_MQTT` is declared in [`common/include/eni/types.h`](../../common/include/eni/types.h); no MQTT client exists in eNI) | A broker message or acknowledgement is never permission to stimulate | No MQTT client in eNI | None |

## Identities, keys and signing

- eNI holds no long-term key and no identity store. The eIPC bridge receives an HMAC key and a service ID from its caller and hands them to the eIPC C SDK ([`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c)); key provisioning is outside this repository.
- User profiles carry a user ID for calibration only ([`common/src/profile.c`](../../common/src/profile.c)); they are not an identity authority.
- [`common/include/eni/safe_string.h`](../../common/include/eni/safe_string.h) provides `eni_secure_zero` for clearing buffers.
- No release artefact is signed in a workflow that runs today. `release.yml` requests `id-token` and `attestations` permissions for a reusable workflow ([`.github/workflows/release.yml`](../../.github/workflows/release.yml)); see [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md#current-state) for its status.
- Design requirement: signing uses a separate authority under eSec and release policy; a build or engineering agent cannot self-approve (ADR-205; EB:B13; flow F31). Identity comes from eSec, with no repository-local identity authority in EoS profiles (ADR-207 clause 8).

## Supply-chain controls

Present:

- CodeQL with the `security-and-quality` query suite on push, pull request and weekly schedule ([`.github/workflows/codeql.yml`](../../.github/workflows/codeql.yml), [`.github/codeql/codeql-config.yml`](../../.github/codeql/codeql-config.yml)).
- OSSF Scorecard weekly ([`.github/workflows/scorecard.yml`](../../.github/workflows/scorecard.yml)).
- The organisation linked-issue policy is called by commit SHA ([`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml)).
- Code-owner review on all files ([`CODEOWNERS`](../../CODEOWNERS)).
- SPDX headers and REUSE metadata ([`.reuse/dep5`](../../.reuse/dep5)).
- Nightly sanitizer and memcheck jobs and a weekly cppcheck and clang-tidy build ([`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml), [`.github/workflows/weekly.yml`](../../.github/workflows/weekly.yml)).

Required by the design:

- Hashed lockfiles, the shared `reusable-sbom` and `reusable-kev-scan` workflows, and action references pinned by SHA (EB:B13).
- All lanes inside the allowlisted workflow files, under `reusable-workflow-guard`, with PR CI after an approving review (EI18; [eNI#129](https://github.com/embeddedos-org/eNI/issues/129)).
- One tag-triggered release with checksums, SBOM, provenance and an independent signature (ADR-205; end-to-end-flow.md, minimum path per release scope; flows F24 and F25).
- Release inputs pinned by commit or digest, never an unpinned sibling checkout (end-to-end-flow.md stage 4; [eNI#136](https://github.com/embeddedos-org/eNI/issues/136)).

## Controls present today

| Control | Path |
| --- | --- |
| Stimulation limits (amplitude, duration, minimum interval, daily count) checked before any stimulator call; a refused request does not reach the back end | [`common/src/stim_safety.c`](../../common/src/stim_safety.c), [`common/src/feedback.c`](../../common/src/feedback.c), [`framework/src/feedback.c`](../../framework/src/feedback.c) |
| Compile-time absolute stimulation ceilings (`ENI_STIM_ABSOLUTE_MAX_AMPLITUDE`, `ENI_STIM_ABSOLUTE_MAX_DURATION_MS`) | [`common/include/eni/stim_safety.h`](../../common/include/eni/stim_safety.h) |
| Only a simulated stimulator back end is built | [`providers/CMakeLists.txt`](../../providers/CMakeLists.txt) (`ENI_PROVIDER_STIMULATOR_SIM`) |
| The simulated EEG provider accepts only `sim:<name>` addresses | [`providers/eeg/eeg.c`](../../providers/eeg/eeg.c) |
| Policy engine with action classes (safe, controlled, restricted), verdicts (allow, deny, confirm) and a default-deny switch, applied before tool execution | [`common/src/policy.c`](../../common/src/policy.c), [`min/src/tool_bridge.c`](../../min/src/tool_bridge.c), [`framework/src/orchestrator.c`](../../framework/src/orchestrator.c) |
| Audit ring of intents and outcomes when audit is enabled | [`framework/src/observability.c`](../../framework/src/observability.c) |
| Native data-file reader checks the file magic number | [`common/src/eni_format.c`](../../common/src/eni_format.c) |
| Bounded string and memory helpers | [`common/include/eni/safe_string.h`](../../common/include/eni/safe_string.h) |
| Sanitizer, static-analysis and memcheck build options and presets | [`cmake/sanitizers.cmake`](../../cmake/sanitizers.cmake), [`cmake/static-analysis.cmake`](../../cmake/static-analysis.cmake), [`cmake/memcheck.cmake`](../../cmake/memcheck.cmake), [`CMakePresets.json`](../../CMakePresets.json) |
| Unit tests for stimulation limits and policy | [`tests/test_stim_safety.c`](../../tests/test_stim_safety.c), [`tests/test_policy.c`](../../tests/test_policy.c), [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt) |
| Engineering security standard, disclosure policy and audit planning documents | [`SECURITY-STANDARDS.md`](../../SECURITY-STANDARDS.md), [`SECURITY.md`](../../SECURITY.md), [`docs/audit-scope.md`](../audit-scope.md) |

## Controls the design requires

- Stimulation is human-directed actuation: simulated only unless separately approved, with an independent protection owner (architecture.md, ownership table; adoption map; register V1021 and HW22).
- No direct route from inference, an LLM, an MCP tool, a workflow, an MQTT message, a model update or a cloud service to an actuator; the controller independently checks mode, sensor state, local bounds, epoch and deadline (ADR-207 clause 2; flows F28, F32, F34). For eNI this covers decoder output reaching a stimulator.
- Requests that leave eNI are authorized by eFlow and eSec, not by transport alone (ADR-207; EC10; flows F07 and F08).
- Model workers have no network or device access outside an explicit contract (flow F33).
- Biosignal data is handled as separately authorized data with a stated intended use (architecture.md, ownership table); the applicable health intended-use gate (HC0 to HC4, register V1029) is not yet stated for eNI.
- If eNI's NN engine falls under model admission, model load verifies digest and signature and rejects missing, corrupt or unsigned bundles (EI20, EC11).
- Isolation claims need enforcement plus tests; names and process boundaries alone are not isolation evidence (ADR-207 clause 10).
- Every component enters a profile under the same profile and security admission rules (ADR-207 clause 9).

## Current state

- Controls in place are local to this repository: stimulation limits, a simulated-only stimulator build, a policy engine, an optional audit ring, CodeQL, Scorecard, sanitizer jobs and code-owner review (paths above).
- No signing, SBOM or provenance step runs. Zone assignment, data authorization and the protection owner are not recorded. No negative test exists for any of flows F28 to F34.

## Target state (v10.2.1)

- eNI components have recorded trust zones, with the stimulation protection function owned independently of the inference code (ADR-207; EI30; architecture.md).
- Each forbidden flow that applies to eNI has a negative test in `ci.yml` (end-to-end-flow.md stage 10; V1003).
- Releases follow ADR-205 and EB:B13; CI follows EI18.
- Biosignal data carries its authorization and intended use; identity and keys come from eSec (ADR-207).

## Gaps that are not security findings

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No trust-zone assignment for eNI components in the organisation design | ADR-207 and architecture.md §5.3 do not list eNI | [eNI#133](https://github.com/embeddedos-org/eNI/issues/133), EI30 ([.github#62](https://github.com/embeddedos-org/.github/issues/62)) |
| No approval record or named independent protection owner for non-simulated stimulation | No such document in [`docs/`](../); [`CODEOWNERS`](../../CODEOWNERS) | [eNI#131](https://github.com/embeddedos-org/eNI/issues/131) (key adoption action) |
| No record of data authorization or intended use for biosignal recordings | [`common/src/recorder.c`](../../common/src/recorder.c), [`common/src/session.c`](../../common/src/session.c) | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| No SBOM, lockfiles or signed release in this repository | [`.github/workflows/release.yml`](../../.github/workflows/release.yml), [`requirements.txt`](../../requirements.txt) | EB:B13 ([ebuild#563](https://github.com/embeddedos-org/ebuild/issues/563)) |
| No negative test for the forbidden flows F28 to F34 that apply to eNI | Table above; [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt) | Depends on zone placement, [eNI#133](https://github.com/embeddedos-org/eNI/issues/133) |
| The design does not state which health intended-use gate (HC0 to HC4) applies to eNI's biosignal research and stimulation work | Register V1029; README "not a medical device" ([`README.md`](../../README.md)) | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) ([README gap 3](README.md#gaps)) |
