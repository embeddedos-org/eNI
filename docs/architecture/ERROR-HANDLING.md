# eNI: error handling

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Error model and codes

Every built C API returns `eni_status_t` ([`common/include/eni/types.h`](../../common/include/eni/types.h)); `eni_status_str` maps each of the 15 values to a string and returns `UNKNOWN` for any other value ([`common/src/types.c`](../../common/src/types.c)).

| Code | Meaning in this repository |
| --- | --- |
| `ENI_OK` | Success |
| `ENI_ERR_NOMEM` | Allocation failed or a fixed table is full at allocation time |
| `ENI_ERR_INVALID` | Bad argument, bad magic or bad header (for example a NULL argument to `eni_native_open`, [`common/src/eni_format.c`](../../common/src/eni_format.c)) |
| `ENI_ERR_NOT_FOUND` | Lookup failed (tool, mapping, device index, feedback rule) |
| `ENI_ERR_IO` | File open, read or write failed |
| `ENI_ERR_TIMEOUT` | No data in time; the `generic` provider returns it when a poll receives nothing ([`providers/generic/generic.c`](../../providers/generic/generic.c)), and ENI-Min treats it as "no event" ([`min/src/service.c`](../../min/src/service.c)) |
| `ENI_ERR_PERMISSION` | Refused; `eni_stim_safety_check` returns it when a request exceeds a stimulation limit ([`common/src/stim_safety.c`](../../common/src/stim_safety.c)) |
| `ENI_ERR_RUNTIME` | Wrong state (for example a tick on a service that is not running) or downstream failure (for example an eIPC send failure) |
| `ENI_ERR_CONNECT` | Connection failed or not connected |
| `ENI_ERR_PROTOCOL` | Malformed protocol data |
| `ENI_ERR_CONFIG` | Configuration content wrong (for example JSON root not an object); `eni_native_open` also returns it for a file that does not start with `ENI1` ([`common/src/eni_format.c`](../../common/src/eni_format.c)) |
| `ENI_ERR_UNSUPPORTED` | Feature not available |
| `ENI_ERR_POLICY_DENIED` | Policy engine refused a tool call ([`min/src/tool_bridge.c`](../../min/src/tool_bridge.c), [`framework/src/orchestrator.c`](../../framework/src/orchestrator.c)) |
| `ENI_ERR_PROVIDER` | Provider failure |
| `ENI_ERR_OVERFLOW` | Capacity exceeded |

Other local code sets and state machines:

| Set | Values | Path |
| --- | --- | --- |
| Stream status (eIPC streaming) | `ENI_STREAM_OK`, `_ERR_INIT`, `_ERR_CONNECT`, `_ERR_SEND`, `_ERR_BACKPRESSURE`, `_ERR_COMPRESS` | [`integrations/eipc_streaming/include/eni/eipc_stream.h`](../../integrations/eipc_streaming/include/eni/eipc_stream.h) |
| ONI status | `ENI_ONI_OK`, `_ERR_INIT`, `_ERR_CONFIG`, `_ERR_STREAM`, `_ERR_REG`, `_ERR_FRAME` | [`integrations/oni/include/eni/oni_compliance.h`](../../integrations/oni/include/eni/oni_compliance.h) |
| HAL status (unwired) | `ENI_HAL_OK`, `_ERR_NULL`, `_ERR_PARAM`, `_ERR_IO`, `_ERR_BUSY`, `_ERR_TIMEOUT`, `_ERR_NOT_INIT`, `_ERR_FULL` | [`common/hal/include/eni/hal.h`](../../common/hal/include/eni/hal.h) |
| ROS 2 node | `int`, `-1` on failure | [`integrations/ros2/src/eni_ros2_node.c`](../../integrations/ros2/src/eni_ros2_node.c) |
| Service states | `INIT`, `RUNNING`, `STOPPED`, `ERROR` | [`min/include/eni_min/service.h`](../../min/include/eni_min/service.h), [`framework/include/eni_fw/service.h`](../../framework/include/eni_fw/service.h) |
| Health states | `UNKNOWN`, `HEALTHY`, `DEGRADED`, `UNHEALTHY` | [`framework/include/eni_fw/health.h`](../../framework/include/eni_fw/health.h) |
| Session states | idle, calibrating, running, paused, stopped, error | [`common/include/eni/session.h`](../../common/include/eni/session.h) |
| Calibration stages | idle, impedance check, baseline, threshold, validation, complete, failed | [`common/include/eni/calibration.h`](../../common/include/eni/calibration.h) |
| Device status | disconnected, connecting, connected, error | [`common/include/eni/device_manager.h`](../../common/include/eni/device_manager.h) |
| Policy verdicts | allow, deny, confirm | [`common/include/eni/policy.h`](../../common/include/eni/policy.h) |
| CLI exit codes | 0 success; 1 unknown command or runtime failure; 2 (`CLI_EXIT_USAGE`) bad or unsupported option | [`cli/main.c`](../../cli/main.c) |
| Python SDK | `ENIError` exception | [`sdk/python/eni/core.py`](../../sdk/python/eni/core.py) |
| Model tool | `_fail` prints and exits non-zero | [`tools/quantize_model.py`](../../tools/quantize_model.py) |

```mermaid
stateDiagram-v2
  [*] --> INIT: eni_min_service_init / eni_fw_service_init
  INIT --> RUNNING: _start
  RUNNING --> RUNNING: _tick (ENI_OK, or error status returned to caller)
  RUNNING --> STOPPED: _stop
  INIT --> ERROR: _start failed (input connect or provider start)
  STOPPED --> [*]: _shutdown
```

## Timeouts and retries

| Mechanism | Path | Behaviour |
| --- | --- | --- |
| Exponential backoff with jitter | [`common/src/recovery.c`](../../common/src/recovery.c) | `eni_recovery_should_retry` doubles the delay up to `max_delay_ms`, applies bounded jitter, and stops after `max_retries`; `eni_recovery_get_delay_ms`, `eni_recovery_reset` |
| Auto-reconnect | [`common/src/recovery.c`](../../common/src/recovery.c) | `eni_auto_reconnect_attempt` calls a caller-supplied connect function under the backoff policy |
| Provider poll timeout | [`providers/generic/generic.c`](../../providers/generic/generic.c) | Configurable `timeout_ms`, 1000 ms by default |
| Stream bus blocking pop | [`framework/src/stream_bus.c`](../../framework/src/stream_bus.c) | `eni_fw_stream_bus_pop_wait` with a timeout on a condition variable (`eni_condvar_timedwait`) |
| Health watchdog | [`framework/src/health.c`](../../framework/src/health.c) | Marks a check unhealthy when no heartbeat arrives within `watchdog_timeout_ms` |
| Stimulation interval and daily count | [`common/src/stim_safety.c`](../../common/src/stim_safety.c) | Minimum interval and maximum daily count between stimulations |
| ENI-Min debounce | [`min/src/filter.c`](../../min/src/filter.c) | `debounce_ms` suppresses repeated intents |
| eIPC acknowledgement | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) | `eni_eipc_bridge_poll_ack` counts acknowledgements; no per-request timeout |
| CI test timeouts | [`docker/Dockerfile.build`](../../docker/Dockerfile.build), [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml) | `ctest --timeout 120` in the container; `eosim run ... --timeout 15` |

## Pass, fail and not run

ADR-208 rule: a timeout or a stub is never a pass, and "not run" is reported as such. [`VERIFY.md`](../../VERIFY.md) states the same rule for contributors.

```mermaid
flowchart TD
  START["Test or CI step"] --> RAN{"Did the named target build and run?"}
  RAN -->|"yes, exit 0"| PASS["PASS"]
  RAN -->|"yes, non-zero exit"| FAIL["FAIL"]
  RAN -->|"no (missing input, stub, empty test set, masked command)"| NOTRUN["NOT RUN (never PASS, ADR-208)"]
  TIMEOUT["Unexpected timeout"] --> FAIL
```

How the repository maps to that rule today:

| Lane | Current behaviour | ADR-208 reading | Path |
| --- | --- | --- | --- |
| C tests | CTest with `--no-tests=error`, so an empty test set fails; no `\|\| true`; `NDEBUG` stripped so asserts stay active in release builds | Consistent | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `test-c`; [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt) |
| CLI checks | Each check requires an exit status, required and forbidden output patterns and a positive counter, so a run that executes nothing fails | Consistent | [`tests/integration/cli_check.cmake`](../../tests/integration/cli_check.cmake) |
| Python tests | pytest failures fail the job; the `requirements.txt` install step ends with `\|\| true` | Install step masked | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `test-python` |
| Python placeholder suites | [`tests/functional/test_functional_e2e.py`](../../tests/functional/test_functional_e2e.py), [`tests/functional/test_gps_client.py`](../../tests/functional/test_gps_client.py), [`tests/performance/test_performance_benchmarks.py`](../../tests/performance/test_performance_benchmarks.py), [`tests/simulation/test_emulation_simulation.py`](../../tests/simulation/test_emulation_simulation.py), [`tests/unit/test_unit_core.py`](../../tests/unit/test_unit_core.py) assert constants and import no eNI code, and count as passes | Should be not run | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| SDK tests | pandas installed so that `importorskip` guards do not turn tests into silent skips (comment in the workflow) | Consistent | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| ARM cross build (per push) | Configure and build end with `\|\| true`; reported as success | Should be not run | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `build-arm` |
| QEMU smoke (nightly) | Exits 0 with a warning when no `.elf` exists | Should be not run | [`.github/workflows/simulation.yml`](../../.github/workflows/simulation.yml) |
| EoSim lanes | Run EoSim's own platforms; no eNI artefact | Not run for eNI | [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml), [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml) |
| Nightly analysis | Several analysis commands end with `\|\| true`; job `infer` has `continue-on-error: true`; `fuzzing-build` builds no fuzz target | Should be not run | [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml) |
| Weekly Valgrind | Each test under Valgrind ends with `\|\| true` | Should be not run on a masked failure | [`.github/workflows/weekly.yml`](../../.github/workflows/weekly.yml) |
| `nn` decoder without a model | Returns `ENI_OK` with heuristic scores; the CLI reports `type=nn` | Stub result reported as a decode | [`common/src/decoder.c`](../../common/src/decoder.c), [`cli/main.c`](../../cli/main.c) |
| Node.js SDK, `eni/` stand-in, GUI backend | Return synthetic data without calling the C library | Stub | [`sdk/nodejs/src/index.ts`](../../sdk/nodejs/src/index.ts), [`eni/core.py`](../../eni/core.py), [`gui/backend/server.py`](../../gui/backend/server.py) |
| eos platform adapter | Thread, mutex and condition-variable calls return `ENI_OK` without calling eos | Stub success | [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) |
| `eeg` provider | Accepts only `sim:<name>` addresses and fails closed otherwise | Consistent | [`providers/eeg/eeg.c`](../../providers/eeg/eeg.c) |
| CLI `--model` | Refused with a usage error rather than silently ignored | Consistent | [`cli/main.c`](../../cli/main.c) |
| Unregistered C tests | [`tests/test_emulation_simulation.c`](../../tests/test_emulation_simulation.c), [`tests/test_performance_benchmarks.c`](../../tests/test_performance_benchmarks.c) are never compiled | Not run | [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt) |

## Recovery and rollback

- Runtime recovery is retry with backoff and reconnect ([`common/src/recovery.c`](../../common/src/recovery.c)). There is no state rollback.
- Stimulation: when `eni_stim_safety_check` refuses a request, the feedback controller does not call the stimulator back end ([`common/src/feedback.c`](../../common/src/feedback.c), [`framework/src/feedback.c`](../../framework/src/feedback.c)). Hard upper limits are compile-time constants (`ENI_STIM_ABSOLUTE_MAX_AMPLITUDE` 2.0 mA, `ENI_STIM_ABSOLUTE_MAX_DURATION_MS` 30 minutes) in [`common/include/eni/stim_safety.h`](../../common/include/eni/stim_safety.h).
- ENI-Framework records dispatch failures and policy denials in observability and logs a warning, and the tick continues ([`framework/src/service.c`](../../framework/src/service.c)).
- ENI-Min returns a non-`ENI_OK` status from a tick to its caller; the CLI loop ignores the per-tick status and prints the counters at the end ([`cli/main.c`](../../cli/main.c)).
- Release rollback: `sync-release-branch.yml` force-pushes the tagged commit to the `release` branch ([`.github/workflows/sync-release-branch.yml`](../../.github/workflows/sync-release-branch.yml)); there is no documented rollback of a published release.

## Logging

- Levels trace, debug, info, warn, error, fatal ([`common/include/eni/types.h`](../../common/include/eni/types.h)); timestamped lines to `stderr` or a configured stream ([`common/src/log.c`](../../common/src/log.c)) through `ENI_LOG_*` macros with a component tag (for example `min.bridge`, `fw.service`).
- ENI-Framework observability counts ingested, routed, executed, denied and dropped events and total latency, and, when audit is enabled in configuration, keeps an in-memory ring of 512 audit entries for intents with their outcome ([`framework/src/observability.c`](../../framework/src/observability.c)).
- No structured log format and no log rate limit are defined.

## Current state

- One local status enum covers all built C components; optional integrations add four more sets, and none is registered in a namespaced organisation code set.
- Retry, reconnect, watchdog and stimulation-limit mechanisms exist and are unit-tested ([`tests/test_recovery.c`](../../tests/test_recovery.c), [`tests/test_stim_safety.c`](../../tests/test_stim_safety.c), [`tests/test_stim_safety_extended.c`](../../tests/test_stim_safety_extended.c), registered in [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt)).
- Some lanes and modules report success for work that did not run (table above).

## Target state (v10.2.1)

- Status and error codes that cross a repository boundary are stable and namespaced, with unknown-code handling, retryability and side effects stated (EC17, EI02).
- Request-bound outcomes (received, authorized, accepted, executing, completed, rejected, expired, outcome unknown) for any request that leaves eNI; no blind retry of a side-effecting command after reboot (end-to-end-flow.md stage 10).
- Typed test receipts that keep PASS, FAIL, not run, blocked and timeout apart (EC06, ADR-208, EI04); placeholder suites and stubs reported as not run (EI28).
- Required jobs without `continue-on-error` or `|| true` (EI18).
- On failure, function-specific local behaviour for the stimulation path, owned by an independent protection owner (architecture.md, ownership table and physical control path; register V1021).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| CI lanes report success for steps that did not run (ARM build, QEMU smoke, masked install, nightly and weekly masked analysis) | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), [`.github/workflows/simulation.yml`](../../.github/workflows/simulation.yml), [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml), [`.github/workflows/weekly.yml`](../../.github/workflows/weekly.yml) | EI18 ([.github#58](https://github.com/embeddedos-org/.github/issues/58)) |
| Placeholder Python suites, stub SDKs and the `nn` heuristic fallback count as passes or results | Table above | EI28 ([.github#61](https://github.com/embeddedos-org/.github/issues/61)) |
| eos platform adapter returns `ENI_OK` for operations it does not perform | [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) | [eNI#135](https://github.com/embeddedos-org/eNI/issues/135) |
| `eni_status_t` and the other local code sets are not namespaced or registered for EC17 | [`common/include/eni/types.h`](../../common/include/eni/types.h); EC17 producer "all runtime components" | EI02 ([embeddedos-stack#67](https://github.com/embeddedos-org/embeddedos-stack/issues/67)) |
| eIPC acknowledgements are counted, not bound to request outcomes as stage 10 requires | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) (`ack_count`); end-to-end-flow.md stage 10 outputs | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| No typed test receipts | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) | EI04 ([EoSim#191](https://github.com/embeddedos-org/EoSim/issues/191)) |
| Two C test files are never compiled, and committed CTest output sits in the tree | [`tests/test_emulation_simulation.c`](../../tests/test_emulation_simulation.c), [`tests/test_performance_benchmarks.c`](../../tests/test_performance_benchmarks.c), [`Testing/Temporary/`](../../Testing/Temporary/) | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) ([SYSTEM-OVERVIEW gaps](SYSTEM-OVERVIEW.md#gaps)) |
