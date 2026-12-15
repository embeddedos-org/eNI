# eNI: execution flow

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Entry points

| Entry point | Path | What it does |
| --- | --- | --- |
| `eni run-min [TICKS] [--eeg] [--decoder=energy\|nn] [--feedback]` | [`cli/main.c`](../../cli/main.c) | Runs ENI-Min with the simulator provider (30 ticks by default) or, with `--eeg`, the simulated EEG pipeline (1024 ticks at 256 Hz) |
| `eni run-fw [TICKS] [--feedback]` | [`cli/main.c`](../../cli/main.c) | Runs ENI-Framework with the simulator provider |
| `eni info`, `eni version`, `eni help` | [`cli/main.c`](../../cli/main.c) | Platform information, version (`0.3.0`), usage |
| Library: ENI-Min | [`min/include/eni_min/service.h`](../../min/include/eni_min/service.h) | `eni_min_service_init`, `_start`, `_tick`, `_stop`, `_shutdown` |
| Library: ENI-Framework | [`framework/include/eni_fw/service.h`](../../framework/include/eni_fw/service.h) | `eni_fw_service_init`, `_add_provider`, `_start`, `_tick`, `_stop`, `_shutdown` |
| GUI backend | [`gui/backend/server.py`](../../gui/backend/server.py) | FastAPI app with WebSocket `/ws` and `GET /api/status`, serving simulated samples |
| Python tests | [`run_all_tests.py`](../../run_all_tests.py) | Runs pytest over `tests/unit`, `functional`, `performance`, `simulation` |
| Model tool | [`tools/quantize_model.py`](../../tools/quantize_model.py) | Converts a float32 `.eni_model` to INT8 |

`--model=PATH` is rejected: the usage text says "Not supported: the nn decoder has no model-file loader" ([`cli/main.c`](../../cli/main.c)).

## Main sequences

ENI-Min tick ([`min/src/service.c`](../../min/src/service.c), `eni_min_service_tick`):

```mermaid
sequenceDiagram
  participant CLI as eni run-min
  participant SVC as eni_min_service
  participant IN as Input (provider)
  participant DSP as DSP and decoder
  participant FLT as Filter and mapper
  participant BR as Tool bridge and policy
  participant FB as Feedback and stimulation limits
  CLI->>SVC: init, start
  loop each tick
    SVC->>IN: poll
    IN-->>SVC: event or ENI_ERR_TIMEOUT (no event, returns ENI_OK)
    SVC->>DSP: normalize, features, decode
    DSP-->>SVC: intent event
    SVC->>FLT: accept? then resolve to tool call
    alt eIPC bridge set (ENI_EIPC_ENABLED)
      SVC->>SVC: send intent through eIPC
    end
    SVC->>BR: execute tool call (policy verdict first)
    SVC->>FB: evaluate intent against feedback rules
    FB->>FB: eni_stim_safety_check before stimulator
  end
  CLI->>SVC: stats, shutdown
```

ENI-Framework tick ([`framework/src/service.c`](../../framework/src/service.c), `eni_fw_service_tick`):

```mermaid
sequenceDiagram
  participant SVC as eni_fw_service
  participant PM as Provider manager
  participant BUS as Stream bus
  participant RT as Router
  participant OR as Orchestrator and policy
  participant CN as Connectors
  participant OB as Observability
  SVC->>PM: poll_any
  PM-->>SVC: event
  SVC->>BUS: push (drop recorded if full)
  SVC->>BUS: pop one event
  SVC->>RT: classify priority
  alt intent with critical or normal priority
    SVC->>OR: dispatch tool call
    OR-->>SVC: ENI_OK, ENI_ERR_POLICY_DENIED or other
    SVC->>OB: record exec or denied
  end
  SVC->>CN: broadcast event
  SVC->>OB: audit intent with outcome
```

A local run of `eni run-min --eeg` built from `8d4eb23` on 2026-12-15 printed `state=running processed=1024 filtered=3 executed=1` and exited 0. This is a local observation, not a CI record.

## Build, test and release flow

Workflow files at this commit ([`.github/workflows/`](../../.github/workflows/)): `auto-assign.yml`, `book-build.yml`, `ci.yml`, `codeql.yml`, `deploy-pages.yml`, `eosim-sanity.yml`, `linked-issue.yml`, `nightly.yml`, `release.yml`, `scorecard.yml`, `simulation-test.yml`, `simulation.yml`, `sync-release-branch.yml`, `video-build.yml`, `weekly.yml`. Of these, `ci.yml`, `codeql.yml`, `scorecard.yml` and `release.yml` have allowlisted names; the other eleven do not (organisation `governance/workflows.json`).

```mermaid
flowchart LR
  PR["push or pull_request"] --> CI["ci.yml"]
  CI --> TC["test-c: gcc-12 build, CTest --no-tests=error"]
  CI --> TP["test-python: pytest, SDK tests, coverage upload"]
  TC --> ARM["build-arm (wrong toolchain path, failures masked)"]
  TP --> ARM
  TAG["tag v*"] --> REL1["ci.yml release job: source tarball"]
  TAG --> REL2["release.yml: ebuild _reusable-orchestrator.yml@v1 (missing)"]
  TAG --> SYNC["sync-release-branch.yml: force-push release branch"]
  CRON["schedule"] --> SCHED["nightly, weekly, simulation, simulation-test, eosim-sanity, codeql, scorecard"]
  DOCS["docs/book or master push"] --> BOOK["book-build, video-build, deploy-pages"]
```

| Lane | Workflow | Trigger | What runs |
| --- | --- | --- | --- |
| Build and test | [`ci.yml`](../../.github/workflows/ci.yml) | push to `master`, `main`, `develop`, tags `v*`; pull requests to `master`, `main` | `test-c` (CTest, fails on an empty test set), `test-python` (pytest over `tests/` and `sdk/python/tests/`), `build-arm`, tag-only `release` |
| PR policy | [`linked-issue.yml`](../../.github/workflows/linked-issue.yml), [`auto-assign.yml`](../../.github/workflows/auto-assign.yml) | pull requests | Organisation linked-issue policy (pinned by commit); assign author |
| Static analysis | [`codeql.yml`](../../.github/workflows/codeql.yml), [`scorecard.yml`](../../.github/workflows/scorecard.yml), [`nightly.yml`](../../.github/workflows/nightly.yml), [`weekly.yml`](../../.github/workflows/weekly.yml) | push, pull request, schedule | CodeQL `security-and-quality`; OSSF Scorecard; nightly sanitizer, memcheck and analysis jobs |
| Simulation | [`simulation.yml`](../../.github/workflows/simulation.yml), [`simulation-test.yml`](../../.github/workflows/simulation-test.yml), [`eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml) | schedule | ARM static-library cross build and a QEMU step; EoSim `v1.5.0` install and checks |
| Release | [`release.yml`](../../.github/workflows/release.yml), [`ci.yml`](../../.github/workflows/ci.yml) `release`, [`sync-release-branch.yml`](../../.github/workflows/sync-release-branch.yml) | tags | See Current state |
| Docs and media | [`book-build.yml`](../../.github/workflows/book-build.yml), [`video-build.yml`](../../.github/workflows/video-build.yml), [`deploy-pages.yml`](../../.github/workflows/deploy-pages.yml) | push, release | Book PDF, promo video, product page |

## Place in the end-to-end flow

eNI is not named in any stage table of the end-to-end flow. It enters through the following stages:

| Stage | How eNI takes part | Source |
| --- | --- | --- |
| Stage 4, native build (EP4) | ebuild builds eNI from [`build.yaml`](../../build.yaml) with the CMake backend; the eai-edge recipe binds eNI through EC08 | end-to-end-flow.md stage 4 |
| Stage 5, verification (EP5) | eNI's own CTest and pytest suites; no typed receipts (EC06) | end-to-end-flow.md stage 5 |
| Stage 6, composition | embeddedos-stack `eai-edge` profile pins eNI (OD-2) | open-decisions.md OD-2 |
| Stage 10, operate | Optional inference and the stimulation path fall under local control authority and trust zones (ADR-207); the eAI BCI move is EI20 (G5) | end-to-end-flow.md stage 10 |
| Stage 12, feedback and change | Adoption issue and backlog issues | [eNI#131](https://github.com/embeddedos-org/eNI/issues/131) |

Under ADR-204, eNI as an independent component uses stages 1, 2, 4, 5, 7 and 12; as part of an AI profile it is in the integrated runtime stack scope, where EI20 is required "only for an AI profile" (end-to-end-flow.md, minimum path per release scope).

## Current state

- The C suite runs on every push and pull request; the master run of 2026-12-12 at `8d4eb23` reported 61 of 61 CTest tests passing and the Python steps passing (GitHub Actions run log of `ci.yml`).
- `ci.yml` job `build-arm` points at a toolchain file that does not exist and ends its configure and build commands with `|| true`, then writes `ARM build complete` to `dist/build.txt` ([`.github/workflows/ci.yml`](../../.github/workflows/ci.yml)). The master run log shows the command with `-DCMAKE_TOOLCHAIN_FILE=cmake/arm-cortex-m4.cmake`.
- `simulation.yml` cross-compiles the ARM static libraries with the correct toolchain file. Its QEMU step looks for an `.elf`; when none exists it prints a warning and exits 0. The run of 2026-12-15 at `8d4eb23` logged "No .elf produced" and ended in success, so no emulator run took place ([`.github/workflows/simulation.yml`](../../.github/workflows/simulation.yml)).
- Two tag-triggered release paths exist: the `release` job in `ci.yml` publishes a source tarball, and `release.yml` calls an ebuild reusable workflow that does not exist (see [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md#current-state)). The last three `release.yml` runs (2026-05-28 to 2026-05-31) concluded "failure" (`gh run list --workflow release.yml`).
- Pull-request CI runs without an approval gate; consolidation into the allowlisted files and the approval gate is open as [eNI#129](https://github.com/embeddedos-org/eNI/issues/129).
- The eos platform adapter is a placeholder: `eni_platform_sleep_ms` does nothing, `eni_platform_monotonic_ms` returns 0, and thread, mutex and condition-variable calls return `ENI_OK` without calling eos ([`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c)).

## Target state (v10.2.1)

- All lanes live in the allowlisted files (`ci.yml`, `pr-policy.yml`, `codeql.yml`, `scorecard.yml`, `scheduled.yml`, `release.yml`, `docs.yml`) under `reusable-workflow-guard`, with PR CI after an approving review (`reusable-approval-gate`) (architecture.md, CI rules for releases; EI18).
- One tag-triggered `release.yml` with a tag-equals-version check, a dry run, checksums, SBOM, provenance and signature for the independent-component scope (end-to-end-flow.md, minimum path per release scope; EB:B13).
- Required jobs use no `continue-on-error` and no `|| true` (EI18).
- A cross build that is reported as a pass builds the target it names; a QEMU step that runs nothing is reported as not run (ADR-208).
- The eNI BCI code from eAI runs under eNI's runtimes (EI20); intents that request physical effects pass through the eFlow and eSec authorization path and the controller's independent checks (ADR-207 clause 2).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| `ci.yml` ARM job cannot build and always passes | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `build-arm`; [`cmake/`](../../cmake/) has no `arm-cortex-m4.cmake` | EI18 ([.github#58](https://github.com/embeddedos-org/.github/issues/58)) |
| QEMU step in `simulation.yml` reports success when nothing ran | [`.github/workflows/simulation.yml`](../../.github/workflows/simulation.yml); run log of 2026-12-15 | EI18 ([.github#58](https://github.com/embeddedos-org/.github/issues/58)) |
| Eleven workflow files outside the allowlist; no approval gate | [`.github/workflows/`](../../.github/workflows/) | [eNI#129](https://github.com/embeddedos-org/eNI/issues/129) |
| Two tag-triggered release paths; `release.yml` target missing; no SBOM, checksum or signature step that runs | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), [`.github/workflows/release.yml`](../../.github/workflows/release.yml) | [eNI#129](https://github.com/embeddedos-org/eNI/issues/129), EI18 |
| eos platform adapter returns success without calling eos | [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| eNI executes intent-mapped tool calls through its own policy engine; the design does not say whether this is a local pre-filter or must defer to eFlow and eSec authorization | [`min/src/tool_bridge.c`](../../min/src/tool_bridge.c), [`framework/src/orchestrator.c`](../../framework/src/orchestrator.c); ADR-207 clause 2 | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
