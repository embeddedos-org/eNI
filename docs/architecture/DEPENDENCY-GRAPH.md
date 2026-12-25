# eNI: dependency graph

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Build and runtime dependencies

C core (default build):

| Dependency | Version or constraint | Where it is pinned |
| --- | --- | --- |
| CMake | 3.16 or newer (3.14 in the standalone `sim/` and `providers/wireless/` projects, 3.20 for ROS 2) | [`CMakeLists.txt`](../../CMakeLists.txt) `cmake_minimum_required`; [`sim/CMakeLists.txt`](../../sim/CMakeLists.txt), [`providers/wireless/CMakeLists.txt`](../../providers/wireless/CMakeLists.txt), [`integrations/ros2/CMakeLists.txt`](../../integrations/ros2/CMakeLists.txt) |
| C compiler | C11 (`CMAKE_C_STANDARD 11`) | [`CMakeLists.txt`](../../CMakeLists.txt) |
| C++ compiler (optional bindings) | C++17 (`cxx_std_17`) | [`bindings/cpp/CMakeLists.txt`](../../bindings/cpp/CMakeLists.txt) |
| gcc-12, Ninja (CI) | Ubuntu 22.04 packages | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `test-c` |
| Threads (POSIX) | System | [`platform/CMakeLists.txt`](../../platform/CMakeLists.txt) `find_package(Threads REQUIRED)` |
| libm | System | [`common/CMakeLists.txt`](../../common/CMakeLists.txt), [`providers/CMakeLists.txt`](../../providers/CMakeLists.txt) |
| arm-none-eabi toolchain | System package `gcc-arm-none-eabi` | [`cmake/toolchain-arm-cortex-m4.cmake`](../../cmake/toolchain-arm-cortex-m4.cmake); installed in [`.github/workflows/simulation.yml`](../../.github/workflows/simulation.yml) |
| RISC-V toolchain | System | [`cmake/toolchain-riscv32.cmake`](../../cmake/toolchain-riscv32.cmake) |
| Analysis tools (cppcheck, clang-tidy, scan-build, Valgrind) | System, unpinned | [`cmake/static-analysis.cmake`](../../cmake/static-analysis.cmake), [`cmake/memcheck.cmake`](../../cmake/memcheck.cmake), [`valgrind.supp`](../../valgrind.supp) |

Optional:

| Dependency | Version or constraint | Where it is pinned |
| --- | --- | --- |
| eIPC C SDK (`eipc_c`) | Not pinned; a sibling checkout at `../eipc/sdk/c` | [`CMakeLists.txt`](../../CMakeLists.txt) (`ENI_EIPC_ENABLED`) |
| ROS 2 (`ament_cmake`, `rclc`, `std_msgs`, `sensor_msgs`) | Not pinned | [`integrations/ros2/package.xml`](../../integrations/ros2/package.xml) |
| TensorFlow Lite Micro | Not pinned; not referenced by any build file | [`common/tinyml/src/tflite_micro_bridge.c`](../../common/tinyml/src/tflite_micro_bridge.c) (`ENI_HAS_TFLITE_MICRO`) |
| Python `numpy` | `>=1.20` | [`requirements.txt`](../../requirements.txt), [`sdk/python/setup.py`](../../sdk/python/setup.py) |
| Python `matplotlib`, `plotly`, `pandas` (SDK extras) | `>=3.5`, `>=5.0`, `>=1.4` | [`sdk/python/setup.py`](../../sdk/python/setup.py) `extras_require` |
| Python `onnxruntime` | Not pinned; imported on demand | [`sdk/python/eni/core.py`](../../sdk/python/eni/core.py) (`NNModel.load`) |
| Python `onnx` | Not pinned; imported for `--info` | [`tools/quantize_model.py`](../../tools/quantize_model.py) |
| Python `pytest`, `pytest-cov`, `pandas` (CI) | Not pinned | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| Python `fastapi`, `uvicorn` | Not pinned; optional import | [`gui/backend/server.py`](../../gui/backend/server.py) |
| Python `requests` | Not pinned | [`network/ip_geolocator.py`](../../network/ip_geolocator.py) |
| React, React DOM, Chart.js, react-chartjs-2, TypeScript, Vite | Caret ranges (`^18.2.0`, `^18.2.0`, `^4.4.0`, `^5.2.0`, `^5.3.0`, `^5.0.0`) | [`gui/package.json`](../../gui/package.json) |
| `ffi-napi`, `ref-napi`, Jest, TypeScript | Caret ranges (`^4.0.0`, `^3.0.0`, `^29.0.0`, `^5.3.0`); the FFI packages are declared but not imported | [`sdk/nodejs/package.json`](../../sdk/nodejs/package.json) |
| Rust `cc` | `1` | [`bindings/rust/Cargo.toml`](../../bindings/rust/Cargo.toml) |
| JNI | System JDK | [`bindings/java/eni_jni.c`](../../bindings/java/eni_jni.c) |
| Container base images | `python:3.12-slim`, `ubuntu:22.04` (tags, no digest) | [`Dockerfile`](../../Dockerfile), [`docker/Dockerfile.build`](../../docker/Dockerfile.build), [`docker/Dockerfile.test`](../../docker/Dockerfile.test) |

No lockfile exists for Python, Node.js or Rust at this commit.

CI and release:

| Dependency | Reference | Where |
| --- | --- | --- |
| `actions/checkout` | `@v4` (22 uses), `@v6` (1 use) | [`.github/workflows/`](../../.github/workflows/); `@v6` in [`weekly.yml`](../../.github/workflows/weekly.yml) |
| `actions/setup-python` | `@v5`; Python `3.11` in `ci.yml`, `3.12` in `simulation-test.yml`, matrix `3.10` to `3.12` in `eosim-sanity.yml` | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml), [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml) |
| `actions/upload-artifact`, `download-artifact` | `@v4` (7 and 2 uses), `@v7` (1 use) | [`.github/workflows/`](../../.github/workflows/) |
| `actions/github-script`; Pages actions | `@v7`; `configure-pages@v4`, `deploy-pages@v4`, `upload-pages-artifact@v3` | [`.github/workflows/auto-assign.yml`](../../.github/workflows/auto-assign.yml), [`.github/workflows/deploy-pages.yml`](../../.github/workflows/deploy-pages.yml) |
| `softprops/action-gh-release` | `@v2` (4 uses) | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), [`.github/workflows/book-build.yml`](../../.github/workflows/book-build.yml) |
| `codecov/codecov-action` | `@v4` | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| CodeQL actions | `@v3` | [`.github/workflows/codeql.yml`](../../.github/workflows/codeql.yml) |
| OSSF Scorecard action | `@v2.4.4` | [`.github/workflows/scorecard.yml`](../../.github/workflows/scorecard.yml) |
| Organisation linked-issue policy | Commit `9c70a2440f2cfca5551523fc0a18d7e77bf31ab3` | [`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml) |
| ebuild release orchestrator | `_reusable-orchestrator.yml@v1` | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) |
| EoSim | Tag `v1.5.0` (`EOSIM_VERSION`, cloned from source) | [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml), [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml) |
| Pandoc; Eisvogel template | `3.6.1` (`PANDOC_VERSION`); `v2.4.0` | [`.github/workflows/book-build.yml`](../../.github/workflows/book-build.yml) |
| Infer | `v1.1.0` | [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml) job `infer` |
| manim; edge-tts, mutagen | `0.18.1`; unpinned | [`.github/workflows/video-build.yml`](../../.github/workflows/video-build.yml) |
| Runners | `ubuntu-22.04`, `ubuntu-latest`, `windows-2022`, `macos-latest` | [`.github/workflows/`](../../.github/workflows/) |

Every action reference except the organisation linked-issue policy is a tag, not a commit SHA.

## Internal link graph

```mermaid
flowchart BT
  COMMON["eni_common"]
  PLAT["eni_platform"]
  PROV["eni_providers"]
  MIN["eni_min"]
  FW["eni_framework"]
  CLI["eni (executable)"]
  TESTS["eni_test_* (47 CTest registrations)"]
  MOCKS["eni_test_mocks"]
  PLAT --> COMMON
  PROV --> COMMON
  MIN --> COMMON
  FW --> COMMON
  FW --> MIN
  FW --> PLAT
  CLI --> COMMON
  CLI --> MIN
  CLI --> FW
  CLI --> PROV
  CLI --> PLAT
  MOCKS --> COMMON
  TESTS --> MOCKS
  TESTS --> FW
  TESTS --> PROV
  COMMON -.->|"symbol use, no link edge"| PLAT
```

Edges follow `target_link_libraries` in the CMake files cited in [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#component-diagram). The test count is the number of `add_test` lines in [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt), one of which sits inside the `eni_add_cli_test` function that registers the CLI checks.

## Organisation repositories consumed and consuming

| Repository | Direction | Relation | Evidence |
| --- | --- | --- | --- |
| eIPC | Consumed (optional) | C SDK for the eIPC bridge | [`CMakeLists.txt`](../../CMakeLists.txt), [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c) |
| ebuild | Consumed (CI) and consuming | eNI's `release.yml` calls an ebuild reusable workflow; ebuild reads [`build.yaml`](../../build.yaml) (EC01); ebuild carries a `layers/eni` copy without a provenance pin (architecture.md, vendored sources; EB:B01) | [`.github/workflows/release.yml`](../../.github/workflows/release.yml), [`build.yaml`](../../build.yaml) |
| EoSim | Consumed (CI) | Scheduled install and version checks of EoSim `v1.5.0`; EoSim platforms run, no eNI artefact is passed in. EoSim's BCI harness targets the eAI `bci/` signal type, not eNI | [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml), [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml); EoSim `docs/bci-harness-spec.md` |
| `.github` | Consumed (CI) | Linked-issue policy workflow | [`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml) |
| eos | Target only | `ENI_PLATFORM_EOS` adapter exists but includes no eos header; HAL and biosignal acquisition drivers are eos responsibilities (ADR-206, hardware-engineering-reference §7) | [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) |
| embeddedos-stack | Consuming | `manifests/eai-edge.yml` pins eNI with eIPC and eAI; pin authority v0.1.0 or v3.0.0 is OD-2 (EC08) | Not in this repository; tags `v0.1.0` and `v3.0.0` both exist in eNI |
| eAI | Target: provider | EI20 moves eAI `bci/` code to eNI | Not in this repository |

## Dependency diagram

```mermaid
flowchart LR
  subgraph eniRepo["eNI"]
    CORE["C core (eni_common, eni_min, eni_framework, eni_providers, eni_platform)"]
    OPT["Optional C (eni_eipc_stream, eni_oni, eni_ros2, eni_sim, eni_cpp)"]
    PY["Python (sdk/python, eni/, network/, tools/, gui/backend)"]
    JS["Node.js and web (sdk/nodejs, gui)"]
    CI["CI workflows"]
  end
  CORE -->|"system"| THR["Threads, libm"]
  CORE -.->|"ENI_EIPC_ENABLED, unpinned ../eipc"| EIPC["eIPC C SDK"]
  OPT -.->|"unpinned"| ROS["ROS 2 rclc"]
  PY --> NUMPY["numpy >=1.20"]
  PY -.-> ORT["onnxruntime (optional)"]
  JS --> NPM["npm packages (caret ranges)"]
  CI -->|"@v1"| EBUILD["ebuild _reusable-orchestrator.yml"]
  CI -->|"v1.5.0"| EOSIM["EoSim"]
  CI -->|"commit 9c70a24"| ORG[".github linked-issue policy"]
  STACK["embeddedos-stack eai-edge"] -.->|"pins tag (OD-2)"| CORE
  EBL["ebuild layers/eni (copy)"] -.-> CORE
  EAIBCI["eAI bci/ (EI20)"] -.->|"moves to"| CORE
```

## Licence notes

- eNI is MIT licensed ([`LICENSE`](../../LICENSE), [`NOTICE`](../../NOTICE)); REUSE metadata in [`.reuse/dep5`](../../.reuse/dep5) declares MIT for all files; the Rust crate declares `MIT` ([`bindings/rust/Cargo.toml`](../../bindings/rust/Cargo.toml)) and the Python SDK the MIT classifier ([`sdk/python/setup.py`](../../sdk/python/setup.py)).
- [`NOTICE`](../../NOTICE) names the ebuild monorepo and [`.reuse/dep5`](../../.reuse/dep5) names `https://github.com/embeddedos-org/eni` as upstream source.
- No SBOM is produced in this repository; [`SECURITY.md`](../../SECURITY.md) says a CycloneDX SBOM is available in the ebuild monorepo. Not verified.
- Third-party licences of optional dependencies (ROS 2, TFLite Micro, onnxruntime, npm packages, Python packages) are not recorded.
- The book build downloads the Eisvogel template at build time ([`.github/workflows/book-build.yml`](../../.github/workflows/book-build.yml)); its licence is not recorded here.

## Current state

- The default C build has no third-party library dependency beyond the system threads and maths libraries.
- [`build.yaml`](../../build.yaml), the native file ebuild consumes, turns on `ENI_EIPC_ENABLED`, which needs the unpinned sibling `../eipc` checkout ([`CMakeLists.txt`](../../CMakeLists.txt)).
- `release.yml` calls `embeddedos-org/ebuild/.github/workflows/_reusable-orchestrator.yml@v1`. A read-only GitHub API check on 2026-12-15 found no `v1` ref in ebuild ("No commit found for the ref v1") and no `_reusable-orchestrator.yml` in ebuild's `.github/workflows/` on its default branch. The organisation allowlist (`governance/workflows.json` in `.github`) still lists that file as an exception.
- Three Python packages in this repository use the import name `eni` with different APIs: [`eni/`](../../eni/) (pure-Python stand-in), [`sdk/python/eni/`](../../sdk/python/eni/) (ctypes SDK, the one `setup.py` installs) and [`bindings/python/eni/`](../../bindings/python/eni/) (data-format binding). Which one a test imports depends on `sys.path` ([`tests/unit/conftest.py`](../../tests/unit/conftest.py) puts the repository root first).

## Target state (v10.2.1)

- Build inputs that become release inputs are pinned by commit or digest; a binary built from an unpinned or vendored copy is not a release input (end-to-end flow, stage 4 "Do not").
- One pin source for eNI in the `eai-edge` profile, with the other value generated and checked in CI (OD-2).
- Hashed lockfiles, action references pinned by SHA, and the shared `reusable-sbom` and `reusable-kev-scan` workflows (EB:B13).
- Reusable workflow calls point at workflows that exist (EI18).
- ebuild `layers/*` copies get provenance pins and the drift guard (EB:B01).
- One version source for the repository (EI35, EC07).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| `release.yml` calls an ebuild reusable workflow and ref that do not exist | [`.github/workflows/release.yml`](../../.github/workflows/release.yml); ebuild has no `v1` ref and no `_reusable-orchestrator.yml` | EI18 ([.github#58](https://github.com/embeddedos-org/.github/issues/58)) |
| `build.yaml` enables a build option whose dependency (`../eipc`) is not pinned | [`build.yaml`](../../build.yaml), [`CMakeLists.txt`](../../CMakeLists.txt) | [eNI#136](https://github.com/embeddedos-org/eNI/issues/136) |
| No lockfiles, no SBOM and tag-only action references in this repository | [`requirements.txt`](../../requirements.txt), [`gui/package.json`](../../gui/package.json), [`sdk/nodejs/package.json`](../../sdk/nodejs/package.json), [`.github/workflows/`](../../.github/workflows/) | EB:B13 ([ebuild#563](https://github.com/embeddedos-org/ebuild/issues/563)) |
| ebuild `layers/eni` copy has no provenance pin | architecture.md, vendored sources | EB:B01 ([ebuild#556](https://github.com/embeddedos-org/ebuild/issues/556)) |
| eai-edge pin authority for eNI undecided | Tags `v0.1.0` and `v3.0.0` both exist in eNI; open-decisions.md OD-2 | OD-2 (blocks EI01, [embeddedos-stack#66](https://github.com/embeddedos-org/embeddedos-stack/issues/66)) |
| eos platform adapter does not depend on any eos interface | [`platform/eos/platform_eos.c`](../../platform/eos/platform_eos.c) includes only `eni_platform/platform.h` | [eNI#135](https://github.com/embeddedos-org/eNI/issues/135) |
| Version numbers disagree across files; no single version source | [`CMakeLists.txt`](../../CMakeLists.txt), [`build.yaml`](../../build.yaml), [`sdk/python/setup.py`](../../sdk/python/setup.py), [`gui/package.json`](../../gui/package.json), [`gui/backend/server.py`](../../gui/backend/server.py) | EI35 ([eOffice#142](https://github.com/embeddedos-org/eOffice/issues/142)), [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| Three Python packages share the import name `eni` with different APIs, so the package a consumer gets depends on install method and `sys.path` | [`eni/__init__.py`](../../eni/__init__.py), [`sdk/python/eni/__init__.py`](../../sdk/python/eni/__init__.py), [`bindings/python/eni/__init__.py`](../../bindings/python/eni/__init__.py), [`tests/unit/conftest.py`](../../tests/unit/conftest.py) | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
