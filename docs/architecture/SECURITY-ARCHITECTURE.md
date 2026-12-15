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
| Decoder models | `ENN1` blobs ([`common/src/nn.c`](../../common/src/nn.c)); `.eni_model` files ([`tools/quantize_model.py`](../../tools/quantize_model.py)) | Decide which intent is produced |
| Policy rules and configuration | [`common/src/policy.c`](../../common/src/policy.c), [`common/src/config.c`](../../common/src/config.c) | Decide which tool calls run |
| eIPC credentials | HMAC key and service ID passed by the caller to the eIPC bridge ([`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c)) | Peer authentication on the eIPC channel |
| Source, CI and release outputs | This repository; [`.github/workflows/`](../../.github/workflows/) | Integrity of what others build and pin (embeddedos-stack, ebuild) |

## Trust boundaries and zones

ADR-207 defines seven trust zones (Z0 device controller and protection, Z1 identity, policy, keys and audit, Z2 local services, Z3 model workers, apps, agents and parsers, Z4 maintenance, Z5 engineering, CI, simulation and offline signing, Z6 site, fleet and cloud). The organisation design does not yet assign eNI components to zones. The mapping below follows the zone definitions only. It is an assumption for review, not a decision.

| Boundary | Crossing | Assumed zone by definition |
| --- | --- | --- |
| Signal input | Provider poll from simulated sources, a TCP stream (`generic` provider, [`providers/generic/generic.c`](../../providers/generic/generic.c)) or a file reader | Parsers and inference: Z3 |
| Decision | Decoder and NN produce intents; policy engine decides tool calls ([`min/src/tool_bridge.c`](../../min/src/tool_bridge.c), [`framework/src/orchestrator.c`](../../framework/src/orchestrator.c)) | Z3 for inference; authorization belongs to eFlow and eSec (ADR-207 clause 2) |
| Actuation | Feedback controller to stimulator back end, after the limit check | Protection function: Z0 |
| Messaging | eIPC bridge and streaming integration to a remote peer | Z2 or Z3 to the peer's zone |
| Operator UI | Browser to the GUI backend WebSocket ([`gui/backend/server.py`](../../gui/backend/server.py)) | Z3 (apps) |
| Engineering | CI, release and simulation workflows | Z5 |

```mermaid
flowchart LR
  subgraph z3["Assumed Z3: parsers and inference"]
    PROV["Providers and file readers"]
    DEC["DSP, decoder, NN"]
    POL["eNI policy engine"]
  end
  subgraph z0["Assumed Z0: protection"]
    LIM["Stimulation limit check"]
    STIM["stimulator_sim (only built back end)"]
  end
  subgraph ext["Outside eNI"]
    TCP["TCP stream source"]
    PEER["eIPC peer"]
    UI["Browser"]
  end
  subgraph z5["Z5: engineering and CI"]
    CI["GitHub Actions workflows"]
  end
  TCP -->|"boundary: network input"| PROV
  PROV --> DEC --> POL
  DEC -->|"boundary: actuation request"| LIM --> STIM
  POL -->|"boundary: eIPC (HMAC key)"| PEER
  UI -->|"boundary: WebSocket"| PROV
  CI -.->|"builds and publishes"| z3
```

## Identities, keys and signing

- eNI holds no long-term key and no identity store. The eIPC bridge receives an HMAC key and a service ID from its caller and hands them to the eIPC C SDK ([`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c)); key provisioning is outside this repository.
- User profiles carry a user ID for calibration only ([`common/src/profile.c`](../../common/src/profile.c)); they are not an identity authority.
- No release artefact is signed in a workflow that runs today. `release.yml` requests `id-token` and `attestations` permissions for a reusable workflow ([`.github/workflows/release.yml`](../../.github/workflows/release.yml)); see [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md#current-state) for its status.
- Design requirement: signing uses a separate authority under eSec and release policy; a build or engineering agent cannot self-approve (ADR-205; EB:B13). Identity comes from eSec, with no repository-local identity authority in EoS profiles (ADR-207).

## Supply-chain controls

Present:

- CodeQL with the `security-and-quality` query suite on push, pull request and weekly schedule ([`.github/workflows/codeql.yml`](../../.github/workflows/codeql.yml), [`.github/codeql/codeql-config.yml`](../../.github/codeql/codeql-config.yml)).
- OSSF Scorecard weekly ([`.github/workflows/scorecard.yml`](../../.github/workflows/scorecard.yml)).
- The organisation linked-issue policy is called by commit SHA ([`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml)).
- Code-owner review on all files ([`CODEOWNERS`](../../CODEOWNERS)).
- SPDX headers and REUSE metadata ([`.reuse/dep5`](../../.reuse/dep5)).

Required by the design:

- Hashed lockfiles, the shared `reusable-sbom` and `reusable-kev-scan` workflows, and pinned action references (EB:B13).
- All lanes inside the allowlisted workflow files, under `reusable-workflow-guard`, with PR CI after an approving review (EI18; [eNI#129](https://github.com/embeddedos-org/eNI/issues/129)).
- One tag-triggered release with checksums, SBOM, provenance and an independent signature (ADR-205; end-to-end-flow.md, minimum path per release scope).
- Release inputs pinned by commit or digest, never an unpinned sibling checkout (end-to-end-flow.md stage 4).

## Controls present today

| Control | Path |
| --- | --- |
| Stimulation limits (amplitude, duration, minimum interval, daily count) checked before any stimulator call; a refused request does not reach the back end | [`common/src/stim_safety.c`](../../common/src/stim_safety.c), [`common/src/feedback.c`](../../common/src/feedback.c), [`framework/src/feedback.c`](../../framework/src/feedback.c) |
| Compile-time absolute stimulation ceilings (`ENI_STIM_ABSOLUTE_MAX_AMPLITUDE`, `ENI_STIM_ABSOLUTE_MAX_DURATION_MS`) | [`common/include/eni/stim_safety.h`](../../common/include/eni/stim_safety.h) |
| Only a simulated stimulator back end is built | [`providers/CMakeLists.txt`](../../providers/CMakeLists.txt) (`ENI_PROVIDER_STIMULATOR_SIM`) |
| Policy engine with action classes (safe, controlled, restricted), verdicts (allow, deny, confirm) and a default-deny switch, applied before tool execution | [`common/src/policy.c`](../../common/src/policy.c), [`min/src/tool_bridge.c`](../../min/src/tool_bridge.c), [`framework/src/orchestrator.c`](../../framework/src/orchestrator.c) |
| Audit ring of intents and outcomes when audit is enabled | [`framework/src/observability.c`](../../framework/src/observability.c) |
| Native data-file reader checks the file magic number | [`common/src/eni_format.c`](../../common/src/eni_format.c) |
| Sanitizer, static-analysis and memcheck build options and presets | [`cmake/sanitizers.cmake`](../../cmake/sanitizers.cmake), [`cmake/static-analysis.cmake`](../../cmake/static-analysis.cmake), [`cmake/memcheck.cmake`](../../cmake/memcheck.cmake), [`CMakePresets.json`](../../CMakePresets.json) |
| Unit tests for stimulation limits and policy | [`tests/test_stim_safety.c`](../../tests/test_stim_safety.c), [`tests/test_policy.c`](../../tests/test_policy.c), [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt) |
| Engineering security standard and disclosure policy | [`SECURITY-STANDARDS.md`](../../SECURITY-STANDARDS.md), [`SECURITY.md`](../../SECURITY.md) |

## Controls the design requires

- Stimulation is human-directed actuation: simulated only unless separately approved, with an independent protection owner (architecture.md, ownership table; adoption map).
- No direct route from inference, an LLM, an MCP tool, a workflow, an MQTT message, a model update or a cloud service to an actuator; the controller independently checks mode, sensor state, local bounds, epoch and deadline (ADR-207 clause 2). For eNI this covers decoder output reaching a stimulator.
- Requests that leave eNI are authorized by eFlow and eSec, not by transport alone (ADR-207; EC10).
- Biosignal data is handled as separately authorized data with a stated intended use (architecture.md, ownership table).
- If eNI's NN engine falls under model admission, model load verifies digest and signature and rejects missing, corrupt or unsigned bundles (EI20, EC11).
- Components with open private security findings do not enter a profile until those findings are fixed or owner-accepted (adoption map security rule; EI15).

## Current state

- Controls in place are local to this repository: stimulation limits, a simulated-only stimulator build, a policy engine, an optional audit ring, CodeQL, Scorecard and code-owner review (paths above).
- No signing, SBOM or provenance step runs. Zone assignment, data authorization and the protection owner are not recorded.

## Target state (v10.2.1)

- eNI components have recorded trust zones, with the stimulation protection function owned independently of the inference code (ADR-207; architecture.md).
- Releases follow ADR-205 and EB:B13; CI follows EI18.
- Biosignal data carries its authorization and intended use; identity and keys come from eSec (ADR-207).

## Gaps that are not security findings

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No trust-zone assignment for eNI components in the organisation design | ADR-207 and architecture.md §5.3 do not list eNI | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| No approval record or named independent protection owner for non-simulated stimulation | No such document in [`docs/`](../); [`CODEOWNERS`](../../CODEOWNERS) | [eNI#131](https://github.com/embeddedos-org/eNI/issues/131) (key adoption action) |
| No record of data authorization or intended use for biosignal recordings | [`common/src/recorder.c`](../../common/src/recorder.c), [`common/src/session.c`](../../common/src/session.c) | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| No SBOM, lockfiles or signed release in this repository | [`.github/workflows/release.yml`](../../.github/workflows/release.yml), [`requirements.txt`](../../requirements.txt) | EB:B13 ([ebuild#563](https://github.com/embeddedos-org/ebuild/issues/563)) |
