# eNI: execution flow

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Entry points

| Entry point | Path | What it does |
| --- | --- | --- |
| `eni run-min [TICKS] [--eeg] [--decoder=energy\|nn] [--feedback]` | [`cli/main.c`](../../cli/main.c) | Runs ENI-Min with the simulator provider (30 ticks by default) or, with `--eeg`, the simulated EEG pipeline (1024 ticks at 256 Hz, 21 channels, address `sim:EEG-001`) |
| `eni run-fw [TICKS] [--feedback]` | [`cli/main.c`](../../cli/main.c) | Runs ENI-Framework with the simulator provider |
| `eni info`, `eni version`, `eni help` | [`cli/main.c`](../../cli/main.c) | Platform information, version (`0.3.0`), usage |
| Library: ENI-Min | [`min/include/eni_min/service.h`](../../min/include/eni_min/service.h) | `eni_min_service_init`, `_start`, `_tick`, `_stats`, `_stop`, `_shutdown` |
| Library: ENI-Framework | [`framework/include/eni_fw/service.h`](../../framework/include/eni_fw/service.h) | `eni_fw_service_init`, `_add_provider`, `_start`, `_tick`, `_stats`, `_stop`, `_shutdown` |
| Library: recorder and player threads | [`common/src/recorder.c`](../../common/src/recorder.c), [`common/src/player.c`](../../common/src/player.c) | `eni_recorder_start` and `eni_player_play` start a background thread each |
| Optional ROS 2 node | [`integrations/ros2/src/eni_ros2_node.c`](../../integrations/ros2/src/eni_ros2_node.c), [`integrations/ros2/launch/eni_bci.launch.py`](../../integrations/ros2/launch/eni_bci.launch.py) | rclc node with an executor that spins the feedback subscription |
| GUI backend | [`gui/backend/server.py`](../../gui/backend/server.py) | FastAPI app with WebSocket `/ws` and `GET /api/status` on port 8765, serving simulated samples |
| Python tests | [`run_all_tests.py`](../../run_all_tests.py) | Runs pytest over `tests/unit`, `functional`, `performance`, `simulation` |
| Model tool | [`tools/quantize_model.py`](../../tools/quantize_model.py) | Converts a float32 `.eni_model` to INT8; `--info` prints a model summary |

`--model=PATH` is rejected: the usage text says "Not supported: the nn decoder has no model-file loader" ([`cli/main.c`](../../cli/main.c)). Other rejected combinations, each exiting 2 before the runtime starts: `run-min --decoder` without `--eeg`, `run-fw --eeg`, `run-fw --decoder`, and `--feedback` or `--eeg` in a build without the needed modules.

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
  CLI->>SVC: init, register mapper and tools, start
  loop each tick
    SVC->>IN: poll
    IN-->>SVC: event or ENI_ERR_TIMEOUT (no event, returns ENI_OK)
    SVC->>DSP: normalize, features, decode (when built)
    DSP-->>SVC: intent event
    SVC->>FLT: accept? then resolve to tool call
    alt eIPC bridge set (ENI_EIPC_ENABLED)
      SVC->>SVC: send intent through eIPC (forward mode returns here)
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
    SVC->>OR: dispatch tool call (tool name = intent name)
    OR-->>SVC: ENI_OK, ENI_ERR_POLICY_DENIED or other
    SVC->>OB: record exec or denied
  end
  SVC->>CN: broadcast event
  SVC->>OB: audit intent with outcome
```

Feedback path in the CLI (`run-min --feedback` and `run-fw --feedback`, [`cli/main.c`](../../cli/main.c)):

```mermaid
sequenceDiagram
  participant RT as Runtime tick
  participant FC as Feedback controller
  participant LIM as eni_stim_safety_check
  participant SIM as stimulator_sim
  RT->>FC: intent (select or motor_execute, confidence at least 0.80)
  FC->>LIM: haptic pulse 0.5, 100 ms, 50 Hz
  alt within configured and absolute limits
    LIM-->>FC: ENI_OK
    FC->>SIM: stimulate
    SIM-->>FC: ENI_OK
  else outside limits
    LIM-->>FC: ENI_ERR_PERMISSION (no stimulate call)
  end
```

In ENI-Framework the feedback controller is attached as a connector named `stimulator`, which treats "no matching rule" and "blocked by limits" as expected outcomes (`feedback_connector_send` in [`cli/main.c`](../../cli/main.c)).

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

| Workflow | Trigger | Jobs and commands |
| --- | --- | --- |
| [`ci.yml`](../../.github/workflows/ci.yml) | push to `master`, `main`, `develop`, tags `v*`; pull requests to `master`, `main` | `test-c`: `cmake -B build -G Ninja -DCMAKE_C_COMPILER=gcc-12 -DENI_BUILD_TESTS=ON -DENI_BUILD_EIPC_STREAM=ON`, build, `ctest --output-on-failure --no-tests=error`. `test-python`: `python -m pytest tests/ --cov=. --cov-report=xml`, then `python -m pytest sdk/python/tests/`, Codecov upload. `build-arm`: cross configure and build, both ending in `\|\| true`, then writes `dist/build.txt`. `release` (tags): `tar czf eni-<tag>-src.tar.gz`, `softprops/action-gh-release` |
| [`codeql.yml`](../../.github/workflows/codeql.yml) | push, pull request, Monday 05:30 | `analyze`: CodeQL init with [`.github/codeql/codeql-config.yml`](../../.github/codeql/codeql-config.yml), `cmake -B build -DENI_BUILD_TESTS=ON`, build, analyze |
| [`scorecard.yml`](../../.github/workflows/scorecard.yml) | Monday 06:00, push, manual | `analysis`: OSSF Scorecard, SARIF upload |
| [`linked-issue.yml`](../../.github/workflows/linked-issue.yml) | pull requests | `policy`: organisation reusable workflow pinned by commit |
| [`auto-assign.yml`](../../.github/workflows/auto-assign.yml) | pull requests | `assign`: assigns the author |
| [`nightly.yml`](../../.github/workflows/nightly.yml) | 02:00 daily, manual | `sanitizers`, `deep-memcheck`, `helgrind`, `massif`, `infer` (`continue-on-error: true`), `fuzzing-build` (no fuzz target; prints "Fuzzing infrastructure ready for future fuzz targets"), `nightly-summary` |
| [`weekly.yml`](../../.github/workflows/weekly.yml) | Monday 06:00, manual | `comprehensive-build` (cppcheck and clang-tidy enabled, full test suite, dependency audit), `valgrind` |
| [`simulation.yml`](../../.github/workflows/simulation.yml) | 03:00 daily, manual | `qemu-simulation`: ARM static-library cross build with [`cmake/toolchain-arm-cortex-m4.cmake`](../../cmake/toolchain-arm-cortex-m4.cmake) and `-DENI_BUILD_CLI=OFF -DENI_BUILD_FRAMEWORK=OFF`; QEMU step exits 0 when no `.elf` exists |
| [`simulation-test.yml`](../../.github/workflows/simulation-test.yml) | 03:00 daily, manual | `simulate` (matrix of seven EoSim platforms: `eosim run <platform> --headless --timeout 15`), `cross-platform` (`eosim list && eosim doctor`), `sanity-gate`; no eNI build step |
| [`eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml) | 04:00 daily, manual | `eosim-validation`: matrix of three operating systems and Python 3.10 to 3.12, installs EoSim `v1.5.0` and checks `eosim --version`; no eNI build step |
| [`release.yml`](../../.github/workflows/release.yml) | tags `v*.*.*`, manual | `release`: calls `embeddedos-org/ebuild/.github/workflows/_reusable-orchestrator.yml@v1` with `project_type: cmake`, five platforms, `build_book`, `build_video`, `build_docker: false` |
| [`sync-release-branch.yml`](../../.github/workflows/sync-release-branch.yml) | tags | `sync`: force-pushes the tagged commit to the `release` branch |
| [`book-build.yml`](../../.github/workflows/book-build.yml) | push and pull requests touching the book, release, manual | `validate`, `build-pdf` (Pandoc 3.6.1, Eisvogel 2.4.0), `attach-to-release`, `dev-release`, `summary` |
| [`video-build.yml`](../../.github/workflows/video-build.yml) | push touching promo files, release, manual | `render-video` (manim 0.18.1) |
| [`deploy-pages.yml`](../../.github/workflows/deploy-pages.yml) | push to `master` touching `docs/site/**`, manual | `deploy`: GitHub Pages |

## Place in the build DAG (diagram 05)

Diagram `diagrams/05-build-dag.mmd` runs RES, ENV, FW or OS or ML, VERIFY, REL, APPROVE, LOCK. eNI's place in it:

```mermaid
flowchart LR
  RES["RES: resolve project + target + exact lock"] --> ENV["ENV: pinned host, tools and SDK"]
  ENV --> BUILD["eNI CMake build (host libs + CLI; ARM static libs)"]
  BUILD --> VERIFY["VERIFY: CTest, pytest, CLI checks"]
  VERIFY --> REL["REL: release candidate + SBOM + provenance"]
  REL --> APPROVE["APPROVE: independent review and signature"]
  APPROVE --> LOCK["LOCK: published release + compatibility record"]
  classDef missing stroke-dasharray: 5 5
  class RES,REL,APPROVE,LOCK missing
```

Dashed nodes have no eNI implementation today. RES: ebuild reads [`build.yaml`](../../build.yaml), but no project lock pins eNI's inputs, and the eIPC sibling checkout is unpinned ([eNI#136](https://github.com/embeddedos-org/eNI/issues/136)). ENV: toolchains are system packages and Python is pinned by minor version only ([DEPENDENCY-GRAPH](DEPENDENCY-GRAPH.md#build-and-runtime-dependencies)). The build is the diagram's FW node only in the sense of a native build: eNI produces no firmware image and no model build (ML node). VERIFY: `ci.yml` jobs; no artifact manifest. REL, APPROVE, LOCK: not implemented (EI18, EB:B13, EC07).

## Update and feedback loop (diagram 07)

Diagram `diagrams/07-update-feedback.mmd` runs INC, ISSUE, PLAN, TEST, APPROVE, STAGE, COMP, TRIAL, COMMIT or REC. eNI takes part only in INC, ISSUE and TEST: incidents and requirements arrive as GitHub issues ([eNI#131](https://github.com/embeddedos-org/eNI/issues/131), [eNI#137](https://github.com/embeddedos-org/eNI/issues/137)); fixes are built and tested in `ci.yml`. The approval half of TEST (PR CI after an approving review) is open as [eNI#129](https://github.com/embeddedos-org/eNI/issues/129). STAGE to COMMIT do not apply: eNI ships no device image and has no update path. Model updates for the `nn` decoder would fall under the same loop through model admission (register V1020) if EC11 applies to eNI ([README gap 5](README.md#gaps)).

## Qualification lanes (diagram 08)

| Lane node in `diagrams/08-qualification-lanes.mmd` | eNI relation | Status |
| --- | --- | --- |
| E0 "G0: inventory, contracts, ownership, security track EI15, claims EI16" | Contract row (EI29), zone (EI30), owner of policy engine and geolocation client (EI33), claims (EI16), version source (EI35) | In progress through the issues in the [README](README.md#backlog-items-owned) |
| E1 "G1-G2: real device, boot, storage and control" | No real BCI device or stimulator; simulated only | Not applicable until a non-simulated back end is separately approved |
| G5 "G5: real AI, AI profile only" | The `eai-edge` profile includes eNI; EI20 is required for an AI profile | Not started; depends on EI20 |
| G6 "G6: reference product pilot" | The first reference product is EnviroSense (ADR-209); no eNI role | Not applicable |
| B0 to REL ("EB:B01 ... EI06") | eNI built by ebuild from `build.yaml`; `layers/eni` copy (EB:B01) | Partial |

## Place in the end-to-end flow

eNI is not named in any stage table of the end-to-end flow. It enters through the following stages:

| Stage | How eNI takes part | Source |
| --- | --- | --- |
| Stage 2, engineering plan | `build.yaml` is the EC01 native file ebuild reads | end-to-end-flow.md stage 2 |
| Stage 4, native build (EP4) | ebuild builds eNI from [`build.yaml`](../../build.yaml) with the CMake backend; the eai-edge recipe binds eNI through EC08 | end-to-end-flow.md stage 4 |
| Stage 5, verification (EP5) | eNI's own CTest and pytest suites; no typed receipts (EC06); no EoSim lane for eNI | end-to-end-flow.md stage 5 |
| Stage 6, composition | embeddedos-stack `eai-edge` profile pins eNI (OD-2) | open-decisions.md OD-2 |
| Stage 7, release | Two tag paths, neither signed | end-to-end-flow.md stage 7 |
| Stage 10, operate | Optional inference and the stimulation path fall under local control authority and trust zones (ADR-207); the eAI BCI move is EI20 (G5) | end-to-end-flow.md stage 10 |
| Stage 12, feedback and change | Adoption issue and backlog issues | [eNI#131](https://github.com/embeddedos-org/eNI/issues/131) |

Under ADR-204, eNI as an independent component uses stages 1, 2, 4, 5, 7 and 12; as part of an AI profile it is in the integrated runtime stack scope, where EI20 is required "only for an AI profile" (end-to-end-flow.md, minimum path per release scope).

## Current state

- The C suite runs on every push and pull request; the master run of 2026-12-12 at `8d4eb23` reported 61 of 61 CTest tests passing and the Python steps passing (GitHub Actions run log of `ci.yml`).
- `ci.yml` job `build-arm` points at a toolchain file that does not exist and ends its configure and build commands with `|| true`, then writes `ARM build complete` to `dist/build.txt` ([`.github/workflows/ci.yml`](../../.github/workflows/ci.yml)).
- `simulation.yml` cross-compiles the ARM static libraries with the correct toolchain file. Its QEMU step looks for an `.elf`; when none exists it prints a warning and exits 0. The run of 2026-12-15 at `8d4eb23` logged "No .elf produced" and ended in success, so no emulator run took place ([`.github/workflows/simulation.yml`](../../.github/workflows/simulation.yml)).
- `simulation-test.yml` and `eosim-sanity.yml` install EoSim and run EoSim's own platform list; neither builds eNI or passes an eNI artefact to EoSim.
- No CI job builds `sim/`, the ONI layer, the ROS 2 node, the C++ bindings, the eIPC bridge or the Node.js SDK.
- Two tag-triggered release paths exist: the `release` job in `ci.yml` publishes a source tarball, and `release.yml` calls an ebuild reusable workflow that does not exist (see [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md#current-state)). The last three `release.yml` runs (2026-05-28 to 2026-05-31) concluded "failure" (`gh run list --workflow release.yml`).
- Pull-request CI runs without an approval gate; consolidation into the allowlisted files and the approval gate is open as [eNI#129](https://github.com/embeddedos-org/eNI/issues/129).
- The eos platform adapter is a placeholder: `eni_platform_sleep_ms` does nothing, `eni_platform_monotonic_ms` returns 0, and thread, mutex and condition-variable calls return `ENI_OK` without calling eos ([`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c)).

## Target state (v10.2.1)

- All lanes live in the allowlisted files (`ci.yml`, `pr-policy.yml`, `codeql.yml`, `scorecard.yml`, `scheduled.yml`, `release.yml`, `docs.yml`) under `reusable-workflow-guard`, with PR CI after an approving review (`reusable-approval-gate`) (architecture.md, CI rules for releases; EI18).
- One tag-triggered `release.yml` with a tag-equals-version check, a dry run, checksums, SBOM, provenance and signature for the independent-component scope (end-to-end-flow.md, minimum path per release scope; EB:B13).
- Required jobs use no `continue-on-error` and no `|| true` (EI18).
- A cross build that is reported as a pass builds the target it names; a QEMU or EoSim step that runs nothing for eNI is reported as not run (ADR-208).
- Negative tests in `ci.yml` for every forbidden flow F28 to F34 that applies to eNI (end-to-end-flow.md stage 10 evidence lane).
- The eNI BCI code from eAI runs under eNI's runtimes (EI20); intents that request physical effects pass through the eFlow and eSec authorization path and the controller's independent checks (ADR-207 clause 2).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| `ci.yml` ARM job cannot build and always passes | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `build-arm`; [`cmake/`](../../cmake/) has no `arm-cortex-m4.cmake` | EI18 ([.github#58](https://github.com/embeddedos-org/.github/issues/58)) |
| QEMU step in `simulation.yml` reports success when nothing ran; `nightly.yml` `fuzzing-build` reports readiness with no fuzz target | [`.github/workflows/simulation.yml`](../../.github/workflows/simulation.yml), [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml) | EI18 ([.github#58](https://github.com/embeddedos-org/.github/issues/58)), EI28 ([.github#61](https://github.com/embeddedos-org/.github/issues/61)) |
| Eleven workflow files outside the allowlist; no approval gate | [`.github/workflows/`](../../.github/workflows/) | [eNI#129](https://github.com/embeddedos-org/eNI/issues/129) |
| Two tag-triggered release paths; `release.yml` target missing; no SBOM, checksum or signature step that runs | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), [`.github/workflows/release.yml`](../../.github/workflows/release.yml) | [eNI#129](https://github.com/embeddedos-org/eNI/issues/129), EI18 |
| eos platform adapter returns success without calling eos | [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) | [eNI#135](https://github.com/embeddedos-org/eNI/issues/135) |
| eNI executes intent-mapped tool calls through its own policy engine; the design does not say whether this is a local pre-filter or must defer to eFlow and eSec authorization | [`min/src/tool_bridge.c`](../../min/src/tool_bridge.c), [`framework/src/orchestrator.c`](../../framework/src/orchestrator.c); ADR-207 clause 2 | [eNI#134](https://github.com/embeddedos-org/eNI/issues/134) |
| No verification lane exercises an eNI artefact in EoSim; the EoSim BCI harness feeds the eAI `bci/` type | [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml), [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml); EoSim `docs/bci-harness-spec.md` | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) ([README gap 6](README.md#gaps)) |
| eNI has no place in diagram 05's RES, REL, APPROVE and LOCK nodes | Diagram above | EI18, EB:B13 ([ebuild#563](https://github.com/embeddedos-org/ebuild/issues/563)) |
