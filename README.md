# eNI — Neural Interface Adapter

[![CI](https://github.com/embeddedos-org/eNI/actions/workflows/ci.yml/badge.svg)](https://github.com/embeddedos-org/eNI/actions/workflows/ci.yml)
[![CodeQL](https://github.com/embeddedos-org/eNI/actions/workflows/codeql.yml/badge.svg)](https://github.com/embeddedos-org/eNI/actions/workflows/codeql.yml)
[![Scorecard](https://github.com/embeddedos-org/eNI/actions/workflows/scorecard.yml/badge.svg)](https://github.com/embeddedos-org/eNI/actions/workflows/scorecard.yml)
[![Release](https://github.com/embeddedos-org/eNI/actions/workflows/release.yml/badge.svg)](https://github.com/embeddedos-org/eNI/actions/workflows/release.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

eNI is a C11 library and command-line tool that takes brain-computer-interface
(BCI) and biosignal input, processes it (DSP, decoding, small neural-network
inference), and turns it into intents and feedback/stimulation commands for the
EmbeddedOS (EoS) stack.

## Status

**Experimental / research.** eNI is not a medical device and is not intended
for use with people or with real stimulation hardware.

- The C core builds with CMake and its CTest suite passes on a host machine
  (see [Build and test](#build-and-test)).
- All signal sources in the default build are **simulated** or generic network
  streams. The `neuralink` and `eeg` providers generate synthetic data; there is
  no driver for real BCI hardware. The stimulator path drives a simulated
  stimulator only.
- Several directories contain source that is **not yet wired into the
  top-level build** (listed under [Not yet wired in](#not-yet-wired-in)).
- Versions: the CMake project and CLI report `0.3.0`; `CHANGELOG.md` and
  `CITATION.cff` use the org-wide `3.0.x` release numbering.

## What it does

Built by default (`common/`, `min/`, `framework/`, `providers/`, `platform/`, `cli/`):

- **Provider model** — a common provider contract with these built-in providers:
  `simulator` (emits intents), `eeg` (simulated non-invasive EEG), `neuralink`
  (simulated spike-style data), `generic` (TCP client reading a `host:port`
  stream; excluded on bare-metal targets) and `stimulator_sim` (simulated
  stimulator).
- **DSP** — FFT, power spectral density, epoching and feature extraction
  (`ENI_BUILD_DSP`).
- **Decoder** — energy-based and NN-based intent decoders (`ENI_BUILD_DECODER`).
- **NN inference** — a small fixed-size engine with dense, conv1d and batch-norm
  layers, loaded from an in-memory `ENN1` blob (`ENI_BUILD_NN`). There is no
  model-file loader in the CLI.
- **Stimulation safety and feedback** — amplitude, duration, interval and daily
  count limits that the feedback controller checks before it sends a stimulation
  command (`ENI_BUILD_STIMULATOR`).
- **Neural data formats** — read/write for EDF+, BDF+, XDF and a native ENI
  format, plus annotations, a recorder and a player (`ENI_BUILD_DATA_FORMATS`).
- **Sessions and calibration** — sessions, user profiles, calibration and
  transfer (`ENI_BUILD_SESSION`).
- **Runtime support** — event types, policy engine, tool-call bridge, JSON and
  key/value config, logging, memory pool, recovery and a device manager.
- **Two runtimes** — `eni_min` (ENI-Min, lightweight pipeline) and
  `eni_framework` (ENI-Framework: stream bus, router, orchestrator, health and
  observability).
- **Platform layer** — threads, mutexes, condition variables and atomics for
  Linux, macOS, Windows, POSIX and an EoS adapter (`ENI_PLATFORM_EOS`).

Optional, off by default: the simulation environment (`ENI_BUILD_SIM`), C++
bindings (`ENI_BUILD_BINDINGS_CPP`), ROS 2 node (`ENI_BUILD_ROS2`), ONI layer
(`ENI_BUILD_ONI`), EIPC streaming (`ENI_BUILD_EIPC_STREAM`) and EIPC bridge
(`ENI_EIPC_ENABLED`, which expects a sibling `../eipc` checkout). These are not
covered by the default test run.

### Not yet wired in

These have source in the repo but no top-level CMake target (some are compiled
directly into individual tests):

- `common/nn/` (CNN decoder, LSTM, online learning, ONNX loader, INT8
  quantized ops — `quantized.c` is used by one test), `common/dsp/` (adaptive
  filter, artifact removal — used by one test — and feature fusion),
  `common/feedback/`, `common/hal/`, `common/math/`, `common/tinyml/`.
- `providers/lsl/` (Lab Streaming Layer; socket code is stubbed),
  `providers/template/` and `providers/wireless/` (BlueZ-based; the
  `ENI_WIRELESS_ENABLED` option does not add it to the build yet).
- The `ENI_ONNX_ENABLED` and `ENI_BUILD_TFLITE` options are declared but do not
  change the build yet.

## Where it fits in EoS

eNI is a domain package in the EoS repository architecture: the neural
interface adapter that provides biosignal acquisition and a
stimulation/feedback path. It feeds the Intelligence layer (alongside
[eAI](https://github.com/embeddedos-org/eAI)) and sits outside the core
OS/boot critical path ([EoS](https://github.com/embeddedos-org/eos),
[eBoot](https://github.com/embeddedos-org/eBoot)).

## Build and test

Requirements: CMake 3.16 or newer and a C11 compiler. `CMakePresets.json`
defines presets for Linux, macOS, Windows, sanitizer builds and the
`arm-cortex-m4` / `riscv32` cross toolchains.

```bash
cmake -B build -DENI_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

On macOS (Apple clang) this configures, builds and passes all 60 CTest tests
(41 unit, 18 integration including CLI checks, 1 stress).

Try the CLI:

```bash
./build/cli/eni help
./build/cli/eni run-min --eeg            # simulated EEG -> DSP -> energy decoder -> intents
./build/cli/eni run-min --eeg --decoder=nn
./build/cli/eni run-fw                   # ENI-Framework with the simulator provider
```

Python tests (need `pytest`; some need `numpy` from `requirements.txt`):

```bash
python run_all_tests.py      # runs pytest on tests/unit, functional, performance, simulation
```

### Selected build options

| Option | Default | Meaning |
|--------|---------|---------|
| `ENI_BUILD_MIN` | `ON` | ENI-Min runtime |
| `ENI_BUILD_FRAMEWORK` | `ON` | ENI-Framework runtime |
| `ENI_BUILD_CLI` | `ON` | `eni` CLI |
| `ENI_BUILD_DSP` | `ON` | DSP module |
| `ENI_BUILD_DECODER` | `ON` | Neural decoder |
| `ENI_BUILD_NN` | `ON` | NN inference engine |
| `ENI_BUILD_STIMULATOR` | `ON` | Stimulation safety and feedback |
| `ENI_BUILD_DATA_FORMATS` | `ON` | EDF+/BDF+/XDF/ENI I/O |
| `ENI_BUILD_SESSION` | `ON` | Sessions and calibration |
| `ENI_PROVIDER_*` | `ON` | `SIMULATOR`, `GENERIC`, `NEURALINK`, `EEG`, `STIMULATOR_SIM` |
| `ENI_BUILD_TESTS` | `OFF` | C unit and integration tests |
| `ENI_BUILD_SIM`, `ENI_BUILD_BINDINGS_CPP` | `OFF` | Simulation library, C++ bindings |
| `ENI_BUILD_SHARED` | `OFF` | Shared `libeni_common`, which `bindings/python` loads from `build/common` |
| `ENI_BUILD_ROS2`, `ENI_BUILD_ONI`, `ENI_BUILD_EIPC_STREAM` | `OFF` | Integrations |

Sanitizer, coverage, static-analysis and memcheck helpers live in `cmake/`.
See [docs/BUILDING.md](docs/BUILDING.md) and [TESTING.md](TESTING.md) for details.

## Repository layout

| Path | Contents |
|------|----------|
| `common/` | Core library `eni_common` (types, events, config, DSP, decoder, NN, data formats, sessions, stim safety) |
| `min/`, `framework/` | ENI-Min and ENI-Framework runtimes |
| `providers/` | Signal providers (see above) |
| `platform/` | OS adapters: `linux`, `macos`, `windows`, `posix`, `eos` |
| `cli/` | `eni` command-line tool |
| `sim/` | Synthetic EEG/BCI signal generators (optional) |
| `integrations/` | Optional `ros2`, `oni`, `eipc_streaming` |
| `bindings/` | C++ headers and example, Java JNI, Python (ctypes data-format helpers), Rust |
| `sdk/` | Python SDK (pure Python; `ENIProvider` generates synthetic data and does not call the C library) and Node.js SDK (TypeScript) |
| `gui/` | React/Vite front end and a FastAPI WebSocket backend that serves simulated data |
| `eni/`, `network/` | Pure-Python helper package and an IP-based geolocation client (`ip_geolocator.py`) |
| `tools/` | `quantize_model.py` (model quantization script) |
| `models/` | Model format notes |
| `tests/` | C unit/integration/stress tests and Python unit/functional/performance/simulation tests |
| `docs/` | Architecture, build, getting-started, tutorials, wiki and book sources |

## Documentation

- [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md)
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- [docs/BUILDING.md](docs/BUILDING.md)
- [docs/PRODUCT_OVERVIEW.md](docs/PRODUCT_OVERVIEW.md)
- Tutorials: [calibration](docs/tutorials/calibration.md), [recording data](docs/tutorials/recording_data.md)
- [docs/wiki/Home.md](docs/wiki/Home.md)
- [CHANGELOG.md](CHANGELOG.md)

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) and [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).
Report security issues as described in [SECURITY.md](SECURITY.md).

## License

MIT — see [LICENSE](LICENSE). Copyright (c) 2024-2026 EmbeddedOS (EoS) Research Foundation.
