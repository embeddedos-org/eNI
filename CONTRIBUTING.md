# Contributing to ENI

Thank you for your interest in contributing to the Neural Interface Adapter!

## Getting Started

1. Fork the repository
2. Create a feature branch: `git checkout -b feat/my-feature`
3. Make your changes
4. Run the build and tests locally
5. Submit a pull request

## Prerequisites

- **CMake** ≥ 3.16
- **GCC** ≥ 11, **Clang** ≥ 14, or **MSVC** ≥ 2022
- **Git** for version control
- **Doxygen** (optional, for API docs)

## Development Setup

```bash
git clone https://github.com/embeddedos-org/eni.git
cd eni
cmake -B build -DENI_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

There are no build profiles; components are selected with the `ENI_BUILD_*`
options in `CMakeLists.txt`. For example, ENI-Min without the framework or CLI:
```bash
cmake -B build-min -DENI_BUILD_FRAMEWORK=OFF -DENI_BUILD_CLI=OFF
cmake --build build-min
```

## How to Verify Locally

Before submitting a PR, ensure all checks pass:

```bash
# 1. Full build with tests
cmake -B build -DENI_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build --output-on-failure -C Release

# 2. Reduced build: ENI-Min without the framework or CLI
cmake -B build-min -DENI_BUILD_FRAMEWORK=OFF -DENI_BUILD_CLI=OFF && cmake --build build-min
```

## Adding a Provider

When adding a new input provider (e.g., BCI SDK, sensor adapter):

1. Create `providers/<name>/<name>.c` with a `const eni_provider_ops_t` (declared in
   `common/include/eni/provider_contract.h`), and `providers/<name>/<name>.h` that
   declares it. `providers/simulator/` is a small example.
2. In `providers/CMakeLists.txt`, add an `ENI_PROVIDER_<NAME>` option and, when it is
   on, append the source and the include directory
3. Pass the ops to `eni_provider_init()`, or to `eni_fw_service_add_provider()` when
   using ENI-Framework; there is no central registry
4. Add unit tests in `tests/` and register them in `tests/CMakeLists.txt`
5. Document the provider in `docs/`

## Code Guidelines

### C Style

- **Standard:** C11 (`-std=c11`)
- **Warnings:** `-Wall -Wextra` must compile clean (zero warnings)
- **Platform guards:** All platform-specific code must be guarded:
  - `#ifdef _WIN32` for Windows-specific code
  - `#ifdef __APPLE__` for macOS-specific code
  - `#ifdef _MSC_VER` for MSVC compiler intrinsics
  - `#if defined(__GNUC__) || defined(__clang__)` for GCC/Clang builtins
- **Portability rules:**
  - No `__builtin_*` without MSVC fallback
  - No hardcoded Unix paths (`/tmp/`) — use `getenv("TEMP")` on Windows
  - Always `#include <stddef.h>` when using `size_t`
  - Always `#include <stdlib.h>` when using `getenv()`, `malloc()`, etc.
- **Include guards:** Use `#ifndef HEADER_NAME_H` / `#define` / `#endif`
- **Types:** Use `<stdint.h>` types (`uint32_t`, `int8_t`, etc.)

### Commit Messages

Follow [Conventional Commits](https://www.conventionalcommits.org/):

```
feat: add EEG simulator provider
fix: trim_whitespace off-by-one in config parser
docs: add provider integration guide
ci: add an ENI-Min-only build to the CI matrix
chore: bump version to 0.2.0
```

### Pull Request Checklist

- [ ] Code compiles with zero warnings on GCC, Clang, and MSVC
- [ ] All existing tests pass
- [ ] New features include unit tests in `tests/`
- [ ] Platform-specific code has `#ifdef` guards for all 3 OS targets
- [ ] No hardcoded filesystem paths
- [ ] Commit messages follow conventional commits format

## Reporting Issues

- Use GitHub Issues with the appropriate label (`bug`, `enhancement`, `question`)
- Include: OS, compiler version, profile, and full error output
- For build failures: attach the full CMake configure + build log

## License

By contributing, you agree that your contributions will be licensed under the MIT License.
