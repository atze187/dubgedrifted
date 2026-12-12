# Building Dubgedrifted

JUCE 8.0.15 and Catch2 v3.16.0 are fetched by CMake (`FetchContent`) on the first configure, so the first configure
needs network access. C++20 compiler, CMake 3.25 or newer and Git are required on every platform.

## Prerequisites

| Platform | Needed |
|---|---|
| Windows | Visual Studio 2022 with the "Desktop development with C++" workload (its bundled CMake is found by `build.ps1`), Git |
| macOS | macOS 11 or newer, Xcode (command line tools), CMake, Ninja (`brew install ninja`) |
| Linux | C++20 compiler, CMake, Git and the packages below |

Linux packages (Debian / Ubuntu, the same list the CI installs):

    sudo apt-get install -y ninja-build xvfb libasound2-dev libjack-jackd2-dev \
      libfreetype-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev \
      libxinerama-dev libxrandr-dev libxrender-dev libcurl4-openssl-dev \
      mesa-common-dev libgl1-mesa-dev libgtk-3-dev libgtkmm-3.0-dev

`libgtk-3-dev` and `libgtkmm-3.0-dev` are only needed to build the Steinberg validator. `xvfb` provides a display for
the GUI tests and for pluginval.

## Windows

    powershell -NoProfile -ExecutionPolicy Bypass -File build.ps1 <command> [-Config Debug|Release]

| Command | Does |
|---|---|
| `configure` | `cmake --preset windows-x64` (build directory `build`) |
| `build` | configures if needed, then `cmake --build --preset windows-release` (or `windows-debug`) |
| `test` | build, then `ctest --preset windows-release` with `DD_CPU_BUDGET=1` (see below) |
| `validate` | build, build the Steinberg validator (`tools/vst3validator`), run it on the bundle, then run pluginval at strictness level 5 |
| `all` | configure, build, test (does not run `validate`) |

`-Config` defaults to `Release`. `validate` needs pluginval at `tools/bin/pluginval.exe` (the folder is git-ignored):
download `pluginval_Windows.zip` from <https://github.com/Tracktion/pluginval/releases> (the CI uses v1.0.4) and put
`pluginval.exe` there.

## macOS

    cmake --preset macos-universal
    cmake --build --preset macos-release --parallel
    ctest --preset macos-release

Universal binary (arm64 and x86_64), deployment target 11.0, build directory `build-macos`. Validator:

    (cd tools/vst3validator && cmake --preset validator-macos && cmake --build --preset validator-macos --parallel)

## Linux

    cmake --preset linux-x64
    cmake --build --preset linux-release --parallel
    xvfb-run -a ctest --preset linux-release

Build directory `build-linux`. Validator: `validator-linux` instead of `validator-macos` in the commands above; run
the validator and pluginval under `xvfb-run -a` (see `.github/workflows/release.yml` for the exact steps).

## Where the artefacts land

| Platform | Bundle |
|---|---|
| Windows | `build\plugin\Dubgedrifted_artefacts\Release\VST3\Dubgedrifted.vst3` |
| macOS | `build-macos/plugin/Dubgedrifted_artefacts/Release/VST3/Dubgedrifted.vst3` |
| Linux | `build-linux/plugin/Dubgedrifted_artefacts/Release/VST3/Dubgedrifted.vst3` |

The plugin is not copied to the system VST3 folder after the build; copy the bundle there yourself. The validator
is built into `build/vst3validator` (macOS: `build-macos/vst3validator`, Linux: `build-linux/vst3validator`).

## Tests

There are two test executables, both registered with CTest: `dd_tests` (engine, no JUCE GUI) and `dd_plugin_tests`
(parameters, state, presets, processor, UI). `ctest --preset <name>` runs both. Debug builds are slower; a few
tests (the CPU budget) only run in Release.

### CPU budget test

The test `cpu budget` (in `tests/test_Engine.cpp`) renders 10 seconds of audio through the engine at 48 kHz with a
block size of 256: four oscillators in BOTH mode with four held notes, all effect blocks with shimmer, and all 32
matrix slots filled. It measures the wall-clock time and requires less than 1 second (10 % of a core). It prints the
result as a warning, for example `engine cpu: 0.67 s for 10 s of audio (6.7 % of a core)`.

The test is skipped unless the environment variable `DD_CPU_BUDGET` is `1`, and in Debug builds. `build.ps1 test`
sets the variable locally. On GitHub Actions `build.ps1` does not set it (shared runners are too noisy for a
wall-clock limit); `build.yml` has a separate non-blocking step that runs the test up to three times and prints each
measurement. To run it by hand:

    DD_CPU_BUDGET=1 ctest --preset linux-release -R "cpu budget" -V          # macOS / Linux
    $env:DD_CPU_BUDGET = '1'; ctest --preset windows-release -R "cpu budget" -V   # Windows (PowerShell)

The measurement covers the engine only (no host, no UI). The CPU meter in the plugin header shows the load of the
whole plugin inside a host.

### UI snapshots

Two tests tagged `[.snapshot]` are hidden from normal runs. They render the Performance view, the header with the
preset bar and the Edit view at 1200 x 760 and 900 x 560 into PNG files. Set `DD_SNAPSHOT_DIR` to an existing
directory and select them by tag:

    $env:DD_SNAPSHOT_DIR = 'C:\temp\snap'
    build\tests\dd_plugin_tests_artefacts\Release\dd_plugin_tests.exe "[.snapshot]"

This writes `performance_1200.png`, `performance_900.png`, `header_1200.png`, `header_900.png`, `edit_1200.png` and
`edit_900.png`. (Path for the Visual Studio generator; the Ninja build directories have no `Release` folder.)

## Regenerating the factory bank

The 24 factory presets are defined in code (`tools/make_factory_bank/FactoryPresets.cpp`) and rendered into
`plugin/presets/factory/Factory.bank.json`, which CMake embeds into the plugin as binary data. After changing a
preset, regenerate the file with the tool, which is only built with `-DDD_BUILD_TOOLS=ON`:

    cmake -S . -B build -DDD_BUILD_TOOLS=ON
    cmake --build build --config Release --target dd_make_factory_bank
    build/tools/make_factory_bank/dd_make_factory_bank_artefacts/Release/dd_make_factory_bank.exe plugin/presets/factory/Factory.bank.json

(Windows paths; on other platforms the executable has no `.exe` and the `Release` folder may be absent.) Then rebuild
the plugin and the tests. `dd_make_factory_bank --report` prints the level of each preset instead of writing the
bank. Afterwards run `cmake -S . -B build -DDD_BUILD_TOOLS=OFF` (or use a separate build directory) if you do not
want the tool in your normal build.

## CI

- `.github/workflows/build.yml` runs on every push and pull request on Windows, macOS and Linux: build, test, the
  Steinberg validator and pluginval (level 5) on every platform (on Linux both under `xvfb-run`); it uploads the `.vst3` bundle as an artifact and runs the CPU budget step
  described above (non-blocking).
- `.github/workflows/release.yml` runs on `v*` tags (and manually): build, test, Steinberg validator and pluginval
  (level 5) on every platform, then packaging into `Dubgedrifted-<tag>-{win64,macos,linux}.zip` (bundle, `LICENSE`,
  `README.md`) and publishing a GitHub release. A release is all or nothing: the `publish` job runs only when all
  three platform builds succeeded and fails unless exactly three archives exist. A manual run (`workflow_dispatch`)
  still produces the archives as workflow artifacts.
