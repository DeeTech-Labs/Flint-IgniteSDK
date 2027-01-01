<p align="center">
  <img src="../../.github/assets/readme-hero.en.svg" alt="Flint IgniteSDK: JSON and Lua sources become an .ignit package and run in the Runtime" width="960">
</p>

# Flint IgniteSDK

**The SDK for FlinT apps, watchfaces, and background services.** Build an `.ignit` package from a project and Lua code, validate it, and replay a scenario without connecting a watch.

[![IgniteSDK builds and tests on main](https://github.com/DeeTech-Labs/Flint-IgniteSDK/actions/workflows/sdk.yml/badge.svg?branch=main)](https://github.com/DeeTech-Labs/Flint-IgniteSDK/actions/workflows/sdk.yml) [![IgniteSDK guides in English and Russian](../../.github/assets/badge-docs.svg)](INDEX.md) [![Persistent Counter example project](../../.github/assets/badge-counter.svg)](../../examples/counter/) [![IgniteSDK mixed-license terms](../../.github/assets/badge-license.svg)](../../LICENSE)

> **First run:** [Build and run the counter →](#quick-start)

[Documentation](#documentation) · [License](#license) · [Contributors](#contributors)

[Русская версия](../../README.md) · [Ecosystem website](https://flint.deetech.ru/) · [DeeTech Labs](https://github.com/DeeTech-Labs)

## Quick start

Start with [Persistent Counter](../../examples/counter/). It handles button presses, saves the count, and restores it after restart. The commands build and validate the package, then replay the [checked-in scenario](../../examples/counter/scenario.json).

You need **Git, CMake 3.21+, a C/C++ toolchain with C++20 support, and Python 3.11+**. On Linux and macOS run from the SDK checkout with a single-configuration CMake generator. For Visual Studio, Ninja, or MinGW on Windows, follow [your first Ignite application](APP-QUICKSTART.md).

```sh
mkdir -p temp
export TMPDIR="$PWD/temp"
python3 -m venv build/readme-venv
PY="$PWD/build/readme-venv/bin/python"
"$PY" -m pip install Pillow

cmake -S . -B build/readme -DCMAKE_BUILD_TYPE=Release \
  -DPython3_EXECUTABLE="$PY" -DFLINT_PLATFORM_TESTS=OFF
cmake --build build/readme --parallel 2

"$PY" tools/ignite.py build examples/counter/project.json build/readme/counter.ignit \
  --validator build/readme/ignite-check
"$PY" tools/ignite.py run build/readme/counter.ignit \
  --scenario examples/counter/scenario.json --runner build/readme/ignite-run \
  --image build/readme/counter.ppm
```

The validator should report `"runtime_compatible": true`, and the scenario should exit successfully. The package `counter.ignit` and image `counter.ppm` will be in `build/readme/`. The scenario checks that `Count: 2` survives a restart. CMake generates registries, factory packages, and examples inside the build directory without overwriting source files.

## What's inside

| Goal | Where to start |
| --- | --- |
| Create an Ignite | [First application](APP-QUICKSTART.md), [project format and SDK tools](SDK.md) |
| Write app logic | [Lua API](LUA-API.md), [complete counter source](../../examples/counter/main.lua) |
| Add sensors or background collection | [Sensors](SENSORS.md), [background services](BACKGROUND-SERVICES.md) |
| Embed or integrate the SDK | [Architecture, Core, and binary formats](ARCHITECTURE.md), [SDK integration](SDK.md) |
| Compare OS and Flare factory packages | [Generation and byte comparison](SDK.md#factory) |

## Current limits

The SDK provides the **Core, portable Runtime, contracts, and tools** shared by FlinT OS, Flare Preview, and the local simulator. OS and Flare use pinned commits via the `platform/` Git submodule.

The nominal OS API, Face SDK, package format, and Companion versions are **1**. The development contract revision and build identity are checked separately: matching v1 is not enough to establish binary compatibility.

Lua 5.4.9 is bundled and runs under resource limits. Background services run in separate VMs with explicit grants and a shared budget; admission depends on the model. Host tests do not establish device memory headroom, sensor or USB/BLE behavior, or battery life.

Sources use four spaces rather than tabs and follow `.editorconfig` and `.clang-format`. Generated font data is not reformatted by hand.

## Documentation

[Audience index](INDEX.md) · [PC Monitor example](PC-MONITOR.md) · [Standalone SDK installation](SDK.md) · [Contributing](CONTRIBUTING.md)

## License

This is a [mixed-license repository](../../LICENSE). Own Core/Runtime, system packages, and tests use **PolyForm Noncommercial 1.0.0**. Own public headers in `include/`, specifications in `spec/`, examples in `examples/`, and separable tools in `tools/` are **Apache-2.0**. Third-party fonts and libraries retain their original licenses. Linked Runtime binaries do not become Apache-2.0 through the license of their wrapper source.

The [developer permission](SDK-DEVELOPMENT-PERMISSION.md) covers tools for free and paid independent Ignite development. It does not authorize commercial Runtime embedding or resale. The [community exception](COMMUNITY-EXCEPTION.md) covers hobby devices at documented cost without profit. See [all licensing terms](LICENSING.md) and [third-party notices](../../NOTICE).

## Contributors

Thank you to everyone who contributes code, tests, bug reports, documentation, and translations to Flint IgniteSDK. [GitHub contributors](https://github.com/DeeTech-Labs/Flint-IgniteSDK/graphs/contributors) · [How to contribute](CONTRIBUTING.md)
