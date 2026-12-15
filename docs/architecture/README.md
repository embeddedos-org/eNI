# eNI: architecture document set

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This directory is the eNI architecture set required by the organisation engineering standard and backlog item EI17. It follows the organisation architecture template in the standard set variant: all eight files, written from this repository's code and scaled to its size. Every current-state statement cites a path in this repository at commit `8d4eb23`. Target-state statements cite the organisation ADR, contract (EC), backlog item (EB:Bnn or EInn) or open decision (OD-n) they come from.

The older single-page [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) stays in place. Where it disagrees with the code, the code is authoritative, and the disagreement is listed as a gap in the file that covers it.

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

eNI is a C11 library and command-line tool (CMake project `ENI`, version 0.3.0 in [`CMakeLists.txt`](../../CMakeLists.txt)). It takes simulated brain-computer-interface (BCI) and biosignal input, runs digital signal processing (DSP), decoding and small neural-network inference, and turns the result into intent events and feedback or stimulation commands. All signal sources in the default build are simulated or generic network streams, and the stimulator path drives a simulated stimulator only ([`README.md`](../../README.md); [`providers/CMakeLists.txt`](../../providers/CMakeLists.txt)).

```mermaid
flowchart LR
  SIM["Simulated sources (simulator, eeg, neuralink)"] --> ENI["eNI (L7, BCI owner)"]
  NET["Generic TCP stream (host:port)"] --> ENI
  ENI -->|"intent events (optional eIPC bridge)"| EIPC["eIPC (host messaging)"]
  ENI -->|"stimulation commands"| STIM["stimulator_sim (simulated only)"]
  EBUILD["ebuild (engineering plane)"] -->|"build.yaml"| ENI
  STACK["embeddedos-stack (eai-edge profile)"] -.->|"pins eNI tag (OD-2)"| ENI
  EAI["eAI bci/ (to move, EI20)"] -.->|"target: BCI code moves to eNI"| ENI
```

## Audited maturity

Experimental, per the Phase 1 audit recorded in the adoption map (eNI row). The repository's own [`README.md`](../../README.md) "Status" section says "Experimental / research". No production, medical or safety claim is made by this set; release and compliance wording in other repository files is listed as a gap in [SYSTEM-OVERVIEW.md](SYSTEM-OVERVIEW.md#gaps).

## Document index

| File | Contents |
| --- | --- |
| [SYSTEM-OVERVIEW.md](SYSTEM-OVERVIEW.md) | Purpose, scope, out of scope, context diagram, build targets |
| [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) | Libraries, runtimes, providers, platform layer, CLI, optional parts; public interfaces |
| [DATA-FLOW.md](DATA-FLOW.md) | Events, signal frames, model blobs, neural data files, profiles, configuration |
| [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md) | Toolchains, packages, CI actions, organisation repositories consumed and consuming |
| [EXECUTION-FLOW.md](EXECUTION-FLOW.md) | CLI entry points, Min and Framework tick loops, build, test and release flow |
| [ERROR-HANDLING.md](ERROR-HANDLING.md) | Status codes, retries, stimulation limits, pass and fail semantics, logging |
| [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md) | Assets, trust boundaries, keys, supply chain, controls present and required |

## Organisation ADRs

No ratification or reference record exists in this repository yet; there is no `decisions/` or `docs/adr/` directory at this commit. The adoption issue lists the record as an open step.

| ADR | Kind | Local consequence | Record (to add) | Status |
| --- | --- | --- | --- | --- |
| ADR-207 Keep C/I/O/A domains, seven trust zones and local control authority | Reference | eNI receives the BCI code from eAI (clause 4); no direct path from inference to an actuator (clause 2), which for eNI covers the stimulation path | `decisions/RATIFY-ADR-207.md` | Not recorded; ADR-207 is Proposed in the organisation register |

These ADRs are cited by this set but need no record from eNI: ADR-205 (identities, keys and signing), ADR-208 (typed evidence; a timeout or a stub is never a pass).

## Contracts produced and consumed

No row of the contract index names eNI as producer or consumer. The rows below apply to eNI through a general producer clause, a backlog item it co-owns, or an interface the code already uses.

| ID | Contract | eNI relation | Current binding in this repository |
| --- | --- | --- | --- |
| EC01 | Product intent envelope | Native `build.yaml` that ebuild consumes | [`build.yaml`](../../build.yaml) (backend `cmake`) |
| EC07 | Component release | "Each producer repository" | None; no component manifest |
| EC08 | Stack lock / coherent release | eNI is pinned by the embeddedos-stack `eai-edge` profile (OD-2) | Consumer side only; not in this repository |
| EC10 | Observation / request / result | Intent and tool-request messages through the optional eIPC bridge | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) (built only with `ENI_EIPC_ENABLED`) |
| EC11 | Model bundle and task | EI20 (co-owned); the eNI NN engine loads model blobs | [`common/src/nn.c`](../../common/src/nn.c) (`ENN1` blob); no EC11 binding |
| EC17 | Status/error | "All runtime components" | [`common/include/eni/types.h`](../../common/include/eni/types.h) (`eni_status_t`); not namespaced in the contract index |

## Backlog items owned

| Item | Title | eNI share | GitHub issue |
| --- | --- | --- | --- |
| EI20 | eAI model admission and decomposition | Co-owner: "BCI code to eNI" acceptance criterion | [embeddedos-org/eAI#199](https://github.com/embeddedos-org/eAI/issues/199) |

Items eNI does not own but whose acceptance criteria apply to files in this repository: EI16 claims and evidence cleanup ([embeddedos-org/.github#57](https://github.com/embeddedos-org/.github/issues/57)), EI18 evidence store and CI hygiene ([embeddedos-org/.github#58](https://github.com/embeddedos-org/.github/issues/58)), EI15 private security advisories ([embeddedos-org/.github#56](https://github.com/embeddedos-org/.github/issues/56)) and EI17 architecture doc set ([embeddedos-org/ebuild#571](https://github.com/embeddedos-org/ebuild/issues/571)). Workflow consolidation for this repository is open as [embeddedos-org/eNI#129](https://github.com/embeddedos-org/eNI/issues/129).

## Repository-local ADRs

None at this commit. A search for `decisions/`, `docs/adr/` and `ADR` file names in the repository found none. Adding the ADR directory with `RATIFY-ADR-207.md` is a step of the adoption issue.

## Organisation design

- Package: <https://github.com/embeddedos-org/.github/tree/master/docs/ecosystem>
- End-to-end flow: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md>
- Adoption map: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/adoption-map.md>
- Architecture template: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/architecture-template.md>
- ADR-207: <https://github.com/embeddedos-org/.github/blob/master/decisions/ADR-207-runtime-domains-trust-zones-and-local-control-authority.md>
- Adoption issue: [embeddedos-org/eNI#131](https://github.com/embeddedos-org/eNI/issues/131)
- Backlog issues: [EI20, embeddedos-org/eAI#199](https://github.com/embeddedos-org/eAI/issues/199)

## How to keep the set current

1. When a pull request changes a cited path, update the statement that cites it in the same pull request.
2. After a merge that changes behaviour, update "Last verified against" in each file that was re-checked, with the new short commit SHA.
3. Keep current state and target state apart. Never move a target-state statement into current state without a cited path, test or CI job.
4. When a gap is closed, remove its row from the Gaps table and name the closing pull request in the commit message. When a new gap is found, add a row with its tracking item, or "untracked" and open an issue.
5. Run `npx -y markdownlint-cli2 "docs/architecture/*.md"` with the organisation `.markdownlint.json` before review.

## Gap tracking

The gaps in this set that no existing backlog item covered are tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) (one checklist; P1 gaps have their own linked issues). Organisation-level gaps found in the same pass became backlog items EI27 to EI35 in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No ADR directory and no ADR-207 reference record | No `decisions/` or `docs/adr/` directory at `8d4eb23`; adoption issue step 1 | [eNI#131](https://github.com/embeddedos-org/eNI/issues/131) |
| No contract row covers eNI's own interfaces (intent events, biosignal frames, stimulation commands) | [`common/include/eni/event.h`](../../common/include/eni/event.h), [`common/include/eni/stimulator.h`](../../common/include/eni/stimulator.h); contract index has no eNI row | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
