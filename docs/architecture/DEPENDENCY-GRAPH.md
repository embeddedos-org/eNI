# eNI: dependency graph

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Build and runtime dependencies

C core (default build):

| Dependency | Version or constraint | Where it is pinned |
| --- | --- | --- |
| CMake | 3.16 or newer | [`CMakeLists.txt`](../../CMakeLists.txt) `cmake_minimum_required` |
| C compiler | C11 (`CMAKE_C_STANDARD 11`) | [`CMakeLists.txt`](../../CMakeLists.txt) |
| gcc-12 (CI) | Ubuntu 22.04 package | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `test-c` |
| Threads (POSIX) | System | [`platform/CMakeLists.txt`](../../platform/CMakeLists.txt) `find_package(Threads REQUIRED)` |
| libm | System | [`common/CMakeLists.txt`](../../common/CMakeLists.txt), [`providers/CMakeLists.txt`](../../providers/CMakeLists.txt) |
| arm-none-eabi toolchain | System package | [`cmake/toolchain-arm-cortex-m4.cmake`](../../cmake/toolchain-arm-cortex-m4.cmake) |
| RISC-V toolchain | System | [`cmake/toolchain-riscv32.cmake`](../../cmake/toolchain-riscv32.cmake) |

Optional:

| Dependency | Version or constraint | Where it is pinned |
| --- | --- | --- |
| eIPC C SDK (`eipc_c`) | Not pinned; a sibling checkout at `../eipc/sdk/c` | [`CMakeLists.txt`](../../CMakeLists.txt) (`ENI_EIPC_ENABLED`) |
| ROS 2 (`ament_cmake`, `rclc`, `std_msgs`, `sensor_msgs`) | Not pinned | [`integrations/ros2/package.xml`](../../integrations/ros2/package.xml) |
| Python `numpy` | `>=1.20` | [`requirements.txt`](../../requirements.txt), [`sdk/python/setup.py`](../../sdk/python/setup.py) |
| Python `pytest`, `pytest-cov`, `pandas` | Not pinned | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| Python `fastapi`, `uvicorn` | Not pinned; optional import | [`gui/backend/server.py`](../../gui/backend/server.py) |
| Python `requests` | Not pinned | [`network/ip_geolocator.py`](../../network/ip_geolocator.py) |
| React, Vite, Chart.js, TypeScript | Caret ranges (`^18.2.0`, `^5.0.0`, `^4.4.0`, `^5.3.0`) | [`gui/package.json`](../../gui/package.json) |
| `ffi-napi`, `ref-napi`, Jest | Caret ranges | [`sdk/nodejs/package.json`](../../sdk/nodejs/package.json) |
| Rust `cc` | `1` | [`bindings/rust/Cargo.toml`](../../bindings/rust/Cargo.toml) |
| Container base images | `python:3.12-slim`, `ubuntu:22.04` (tags) | [`Dockerfile`](../../Dockerfile), [`docker/Dockerfile.build`](../../docker/Dockerfile.build), [`docker/Dockerfile.test`](../../docker/Dockerfile.test) |

No lockfile exists for Python, Node.js or Rust at this commit.

CI and release:

| Dependency | Reference | Where |
| --- | --- | --- |
| GitHub-hosted actions (`checkout`, `setup-python`, `upload-artifact`, `github-script`, Pages actions) | Major-version tags (`@v4`, `@v5`, `@v7`, `@v3`) | [`.github/workflows/`](../../.github/workflows/) |
| `softprops/action-gh-release` | `@v2` | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), [`.github/workflows/book-build.yml`](../../.github/workflows/book-build.yml) |
| `codecov/codecov-action` | `@v4` | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| CodeQL actions | `@v3` | [`.github/workflows/codeql.yml`](../../.github/workflows/codeql.yml) |
| OSSF Scorecard action | `@v2.4.4` | [`.github/workflows/scorecard.yml`](../../.github/workflows/scorecard.yml) |
| Organisation linked-issue policy | Commit `9c70a24` | [`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml) |
| ebuild release orchestrator | `_reusable-orchestrator.yml@v1` | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) |
| EoSim | Tag `v1.5.0` (cloned from source) | [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml), [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml) |
| Pandoc | `3.6.1` | [`.github/workflows/book-build.yml`](../../.github/workflows/book-build.yml) |

## Organisation repositories consumed and consuming

| Repository | Direction | Relation | Evidence |
| --- | --- | --- | --- |
| eIPC | Consumed (optional) | C SDK for the eIPC bridge | [`CMakeLists.txt`](../../CMakeLists.txt), [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) |
| ebuild | Consumed (CI) and consuming | eNI's `release.yml` calls an ebuild reusable workflow; ebuild reads [`build.yaml`](../../build.yaml) (EC01); ebuild carries a `layers/eni` copy without a provenance pin (architecture.md, vendored sources; EB:B01) | [`.github/workflows/release.yml`](../../.github/workflows/release.yml), [`build.yaml`](../../build.yaml) |
| EoSim | Consumed (CI) | Scheduled install and version checks of EoSim `v1.5.0` | [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml) |
| `.github` | Consumed (CI) | Linked-issue policy workflow | [`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml) |
| eos | Target only | `ENI_PLATFORM_EOS` adapter exists but includes no eos header | [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) |
| embeddedos-stack | Consuming | `manifests/eai-edge.yml` pins eNI with eIPC and eAI; pin authority v0.1.0 or v3.0.0 is OD-2 (EC08) | Not in this repository; tags `v0.1.0` and `v3.0.0` both exist in eNI |
| eAI | Target: provider | EI20 moves eAI `bci/` code to eNI | Not in this repository |

## Dependency diagram

```mermaid
flowchart LR
  subgraph eniRepo["eNI"]
    CORE["C core (eni_common, eni_min, eni_framework, eni_providers, eni_platform)"]
    PY["Python (sdk/python, eni/, gui/backend)"]
    JS["Node.js (sdk/nodejs, gui)"]
    CI["CI workflows"]
  end
  CORE -->|"system"| THR["Threads, libm"]
  CORE -.->|"ENI_EIPC_ENABLED, unpinned ../eipc"| EIPC["eIPC C SDK"]
  PY --> NUMPY["numpy >=1.20"]
  JS --> NPM["npm packages (caret ranges)"]
  CI -->|"@v1"| EBUILD["ebuild _reusable-orchestrator.yml"]
  CI -->|"v1.5.0"| EOSIM["EoSim"]
  CI -->|"commit 9c70a24"| ORG[".github linked-issue policy"]
  STACK["embeddedos-stack eai-edge"] -.->|"pins tag (OD-2)"| CORE
  EBL["ebuild layers/eni (copy)"] -.-> CORE
  EAIBCI["eAI bci/ (EI20)"] -.->|"moves to"| CORE
```

## Licence notes

- eNI is MIT licensed ([`LICENSE`](../../LICENSE), [`NOTICE`](../../NOTICE)); REUSE metadata in [`.reuse/dep5`](../../.reuse/dep5) declares MIT for all files.
- [`NOTICE`](../../NOTICE) names the ebuild monorepo and [`.reuse/dep5`](../../.reuse/dep5) names `https://github.com/embeddedos-org/eni` as upstream source.
- No SBOM is produced in this repository; [`SECURITY.md`](../../SECURITY.md) says a CycloneDX SBOM is available in the ebuild monorepo. Not verified.
- Third-party licences of optional dependencies (ROS 2, npm packages, Python packages) are not recorded.

## Current state

- The default C build has no third-party library dependency beyond the system threads and maths libraries.
- [`build.yaml`](../../build.yaml), the native file ebuild consumes, turns on `ENI_EIPC_ENABLED`, which needs the unpinned sibling `../eipc` checkout ([`CMakeLists.txt`](../../CMakeLists.txt)).
- `release.yml` calls `embeddedos-org/ebuild/.github/workflows/_reusable-orchestrator.yml@v1`. A read-only GitHub API check on 2026-12-15 found no `v1` ref in ebuild ("No commit found for the ref v1") and no `_reusable-orchestrator.yml` in ebuild's `.github/workflows/` on its default branch. The organisation allowlist (`governance/workflows.json` in `.github`) still lists that file as an exception.

## Target state (v10.2.1)

- Build inputs that become release inputs are pinned by commit or digest; a binary built from an unpinned or vendored copy is not a release input (end-to-end flow, stage 4 "Do not").
- One pin source for eNI in the `eai-edge` profile, with the other value generated and checked in CI (OD-2).
- Hashed lockfiles and the shared `reusable-sbom` and `reusable-kev-scan` workflows (EB:B13).
- Reusable workflow calls point at workflows that exist (EI18).
- ebuild `layers/*` copies get provenance pins and the drift guard (EB:B01).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| `release.yml` calls an ebuild reusable workflow and ref that do not exist | [`.github/workflows/release.yml`](../../.github/workflows/release.yml); ebuild has no `v1` ref and no `_reusable-orchestrator.yml` | EI18 ([.github#58](https://github.com/embeddedos-org/.github/issues/58)) |
| `build.yaml` enables a build option whose dependency (`../eipc`) is not pinned | [`build.yaml`](../../build.yaml), [`CMakeLists.txt`](../../CMakeLists.txt) | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| No lockfiles and no SBOM in this repository | [`requirements.txt`](../../requirements.txt), [`gui/package.json`](../../gui/package.json), [`sdk/nodejs/package.json`](../../sdk/nodejs/package.json) | EB:B13 ([ebuild#563](https://github.com/embeddedos-org/ebuild/issues/563)) |
| ebuild `layers/eni` copy has no provenance pin | architecture.md, vendored sources | EB:B01 ([ebuild#556](https://github.com/embeddedos-org/ebuild/issues/556)) |
| eai-edge pin authority for eNI undecided | Tags `v0.1.0` and `v3.0.0` both exist in eNI; open-decisions.md OD-2 | OD-2 (blocks EI01, [embeddedos-stack#66](https://github.com/embeddedos-org/embeddedos-stack/issues/66)) |
| eos platform adapter does not depend on any eos interface | [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) includes only `eni_platform/platform.h` | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
