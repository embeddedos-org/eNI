# eNI: error handling

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Error model and codes

Every C API returns `eni_status_t` ([`common/include/eni/types.h`](../../common/include/eni/types.h)); `eni_status_str` maps each value to a string and returns `UNKNOWN` for any other value ([`common/src/types.c`](../../common/src/types.c)).

| Code | Meaning in this repository |
| --- | --- |
| `ENI_OK` | Success |
| `ENI_ERR_NOMEM` | Allocation failed |
| `ENI_ERR_INVALID` | Bad argument, bad magic or bad header |
| `ENI_ERR_NOT_FOUND` | Lookup failed |
| `ENI_ERR_IO` | File open, read or write failed |
| `ENI_ERR_TIMEOUT` | No data in time; a provider poll with no event returns it, and ENI-Min treats it as "no event" |
| `ENI_ERR_PERMISSION` | Refused; `eni_stim_safety_check` returns it when a request exceeds a stimulation limit ([`common/src/stim_safety.c`](../../common/src/stim_safety.c)) |
| `ENI_ERR_RUNTIME` | Wrong state or downstream failure (for example an eIPC send failure) |
| `ENI_ERR_CONNECT` | Connection failed or not connected |
| `ENI_ERR_PROTOCOL` | Malformed protocol data |
| `ENI_ERR_CONFIG` | Configuration content wrong (for example JSON root not an object) |
| `ENI_ERR_UNSUPPORTED` | Feature not available |
| `ENI_ERR_POLICY_DENIED` | Policy engine refused a tool call ([`framework/src/orchestrator.c`](../../framework/src/orchestrator.c)) |
| `ENI_ERR_PROVIDER` | Provider failure |
| `ENI_ERR_OVERFLOW` | Capacity exceeded |

Other local code sets: `eni_stream_status_t` for the streaming integration ([`integrations/eipc_streaming/include/eni/eipc_stream.h`](../../integrations/eipc_streaming/include/eni/eipc_stream.h)); service states `INIT`, `RUNNING`, `STOPPED`, `ERROR` ([`min/include/eni_min/service.h`](../../min/include/eni_min/service.h), [`framework/include/eni_fw/service.h`](../../framework/include/eni_fw/service.h)); health states `UNKNOWN`, `HEALTHY`, `DEGRADED`, `UNHEALTHY` ([`framework/include/eni_fw/health.h`](../../framework/include/eni_fw/health.h)); CLI exit codes 0, 1 and 2 ([`cli/main.c`](../../cli/main.c)).

## Timeouts and retries

| Mechanism | Path | Behaviour |
| --- | --- | --- |
| Exponential backoff with jitter | [`common/src/recovery.c`](../../common/src/recovery.c) | `eni_recovery_should_retry` doubles the delay up to `max_delay_ms`, adds or subtracts bounded jitter, and stops after `max_retries` |
| Auto-reconnect | [`common/src/recovery.c`](../../common/src/recovery.c) | `eni_auto_reconnect_attempt` calls a caller-supplied connect function under the backoff policy |
| Provider poll timeout | [`providers/generic/generic.c`](../../providers/generic/generic.c) | Configurable `timeout_ms`, 1000 ms by default |
| Stream bus blocking pop | [`framework/src/stream_bus.c`](../../framework/src/stream_bus.c) | `eni_fw_stream_bus_pop_wait` with a timeout on a condition variable |
| Health watchdog | [`framework/src/health.c`](../../framework/src/health.c) | Marks a check unhealthy when no heartbeat arrives within `watchdog_timeout_ms` |
| Stimulation interval and daily count | [`common/src/stim_safety.c`](../../common/src/stim_safety.c) | Minimum interval and maximum daily count between stimulations |

## Pass, fail and not run

ADR-208 rule: a timeout or a stub is never a pass, and "not run" is reported as such.

```mermaid
flowchart TD
  START["Test or CI step"] --> RAN{"Did the named target build and run?"}
  RAN -->|"yes, exit 0"| PASS["PASS"]
  RAN -->|"yes, non-zero exit"| FAIL["FAIL"]
  RAN -->|"no (missing input, stub, empty test set, masked command)"| NOTRUN["NOT RUN (never PASS, ADR-208)"]
  TIMEOUT["Unexpected timeout"] --> FAIL
```

How the repository maps to that rule today:

| Lane | Current behaviour | Path |
| --- | --- | --- |
| C tests | CTest with `--no-tests=error`, so an empty test set fails; no `\|\| true` | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `test-c` |
| Python tests | pytest failures fail the job; the `requirements.txt` install step ends with `\|\| true` | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `test-python` |
| SDK tests | pandas installed so that `importorskip` guards do not turn tests into silent skips (comment in the workflow) | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| ARM cross build (per push) | Configure and build end with `\|\| true`; reported as success | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `build-arm` |
| QEMU smoke (nightly) | Exits 0 with a warning when no `.elf` exists | [`.github/workflows/simulation.yml`](../../.github/workflows/simulation.yml) |
| Nightly analysis | Several analysis commands end with `\|\| true`; one job has `continue-on-error: true` | [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml) |
| eos platform adapter | Thread, mutex and condition-variable calls return `ENI_OK` without calling eos | [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) |
| CLI `--model` | Refused with a usage error rather than silently ignored | [`cli/main.c`](../../cli/main.c) |

## Recovery and rollback

- Runtime recovery is retry with backoff and reconnect ([`common/src/recovery.c`](../../common/src/recovery.c)). There is no state rollback.
- Stimulation: when `eni_stim_safety_check` refuses a request, the feedback controller does not call the stimulator back end ([`common/src/feedback.c`](../../common/src/feedback.c), [`framework/src/feedback.c`](../../framework/src/feedback.c)). Hard upper limits are compile-time constants (`ENI_STIM_ABSOLUTE_MAX_AMPLITUDE` 2.0 mA, `ENI_STIM_ABSOLUTE_MAX_DURATION_MS` 30 minutes) in [`common/include/eni/stim_safety.h`](../../common/include/eni/stim_safety.h).
- ENI-Framework records dispatch failures and policy denials in observability and logs a warning, and the tick continues ([`framework/src/service.c`](../../framework/src/service.c)).
- Release rollback: `sync-release-branch.yml` force-pushes the tagged commit to the `release` branch ([`.github/workflows/sync-release-branch.yml`](../../.github/workflows/sync-release-branch.yml)); there is no documented rollback of a published release.

## Logging

- Levels trace, debug, info, warn, error, fatal ([`common/include/eni/types.h`](../../common/include/eni/types.h)); timestamped lines to `stderr` or a configured stream ([`common/src/log.c`](../../common/src/log.c)).
- ENI-Framework observability counts events, drops, executions and denials, and, when audit is enabled in configuration, keeps an in-memory ring of audit entries for intents with their outcome ([`framework/src/observability.c`](../../framework/src/observability.c)).
- No structured log format and no log rate limit are defined.

## Current state

- One local status enum covers all C components; it is not registered in a namespaced organisation code set.
- Retry, reconnect, watchdog and stimulation-limit mechanisms exist and are unit-tested ([`tests/test_recovery.c`](../../tests/test_recovery.c), [`tests/test_stim_safety.c`](../../tests/test_stim_safety.c), [`tests/test_stim_safety_extended.c`](../../tests/test_stim_safety_extended.c), registered in [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt)).
- Some lanes report success for work that did not run (table above).

## Target state (v10.2.1)

- Status and error codes that cross a repository boundary are stable and namespaced, with unknown-code handling, retryability and side effects stated (EC17, EI02).
- Request-bound outcomes (received, authorized, accepted, executing, completed, rejected, expired, outcome unknown) for any request that leaves eNI; no blind retry of a side-effecting command after reboot (end-to-end-flow.md stage 10).
- Typed test receipts that keep PASS, FAIL, not run, blocked and timeout apart (EC06, ADR-208, EI04).
- Required jobs without `continue-on-error` or `|| true` (EI18).
- On failure, function-specific local behaviour for the stimulation path, owned by an independent protection owner (architecture.md, ownership table and physical control path).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| CI lanes report success for steps that did not run (ARM build, QEMU smoke, masked install) | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), [`.github/workflows/simulation.yml`](../../.github/workflows/simulation.yml) | EI18 ([.github#58](https://github.com/embeddedos-org/.github/issues/58)) |
| eos platform adapter returns `ENI_OK` for operations it does not perform | [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| `eni_status_t` is not namespaced or registered for EC17 | [`common/include/eni/types.h`](../../common/include/eni/types.h); EC17 producer "all runtime components" | EI02 ([embeddedos-stack#67](https://github.com/embeddedos-org/embeddedos-stack/issues/67)) |
| eIPC acknowledgements are counted, not bound to request outcomes as stage 10 requires | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) (`ack_count`); end-to-end-flow.md stage 10 outputs | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| No typed test receipts | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) | EI04 ([EoSim#191](https://github.com/embeddedos-org/EoSim/issues/191)) |
