# Building Nabbit

## Build configurations

Use a separate Ninja build directory for each configuration. Run commands
from the root of the checkout. Keep local inputs, generated files and
downloads out of version control. See [building the game](#building-the-game)
for the optional target that uses an imported directory.

| Directory | Purpose |
| --- | --- |
| `build/tools` | Debug build and basic ROM-free tests |
| `build/game` | Static game executable and generated images |

## Prerequisites

Install Git, CMake 3.24 or later, Ninja, Python 3.10 or later and a toolchain
with C++20 support.

### Windows

The Windows x64 host archive `llvm-mingw-20261117-ucrt-x86_64.zip` is available
from the [official release](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261117).
Its verified SHA-256 is
`4d002e330a0f703625aa5ccbc37e96f8f824413e163bfc7336774aabd2c3a412`.

Extract the UCRT x64 archive and adjust the first line to match its
location. Run these commands once in PowerShell and keep the same session
for the following examples.

```powershell
$env:LLVM_MINGW_ROOT = "E:/tools/llvm-mingw-20261117-ucrt-x86_64"
python -m venv .venv
$env:PATH = "$PWD\.venv\Scripts;$env:PATH"
python -m pip install lz4==4.4.5 `
  cryptography==46.0.5
```

Quote each complete `-DNAME=value` argument in PowerShell. The project
toolchain file selects the Windows compiler and resource compiler from
`LLVM_MINGW_ROOT`. Pass the environment value to CMake as shown below.

### Linux

Use Ubuntu 26.04 x86-64. These Bash commands set up the tool tests and select Clang 21 for new build trees.
Keep this shell open while following the examples.

```sh
sudo apt-get update
sudo apt-get install --no-install-recommends \
  ca-certificates git build-essential clang-21 libstdc++-15-dev \
  cmake ninja-build python3-venv llvm-21

python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install cryptography==46.0.5
export CC=clang-21 CXX=clang++-21
```

## Source style checks

The [Linux CI job](../.github/workflows/build.yml) checks tracked C and
C++ files under `src/` and `tests/`, and Python files under `tools/` and
`tests/`. It leaves vendored code, generated files and local build trees
alone. The formatters are development tools. Building and running Nabbit
does not require them.

Use four spaces and aim for 100 columns. Keep the existing include order.
For example, Windows declares types in `windows.h` that `shellapi.h` needs.
Keep any `clang-format off` and `clang-format on` pair local to a data
table whose rows have a specific meaning. Ruff targets Python 3.10.

Install the [pinned versions](../requirements-style.txt) in your development
environment. Run the following in Bash on Linux or Git Bash on Windows
with that environment active.

```sh
python -m pip install -r requirements-style.txt
git ls-files -z -- 'src/*.c' 'src/*.cpp' 'src/*.h' 'tests/*.c' 'tests/*.cpp' 'tests/*.h' |
  xargs -0 -r clang-format --dry-run --Werror
git ls-files -z -- 'tests/*.py' 'tools/*.py' | xargs -0 -r ruff format --check
git ls-files -z -- 'tests/*.py' 'tools/*.py' | xargs -0 -r ruff check
```

To format individual files, run `clang-format -i path/to/file.c` or
`ruff format path/to/file.py`. Review lint diagnostics separately and
keep standalone scripts able to load their local modules in isolation.

## ROM-free builds

### Format and import checks

These commands use synthetic packages. The optional integration tests
require Python `cryptography` and NSTool. Follow the [upstream download
instructions](importing.md#upstream-binary-for-integration-tests) first. To omit the integration tests, leave out the
`NABBIT_NSTOOL_EXECUTABLE` argument in a fresh build directory.

#### Windows

```powershell
cmake -S . -B build/tools -G Ninja `
  "-DCMAKE_BUILD_TYPE=Debug" `
  "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/llvm-mingw.cmake" `
  "-DLLVM_MINGW_ROOT=$env:LLVM_MINGW_ROOT" `
  "-DPython3_EXECUTABLE=$PWD/.venv/Scripts/python.exe" `
  "-DNABBIT_NSTOOL_EXECUTABLE=$PWD/build/nstool/nstool.exe"
cmake --build build/tools --parallel 4
ctest --test-dir build/tools --no-tests=error --output-on-failure --parallel 4
```

#### Linux

```sh
cmake -S . -B build/tools -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  "-DPython3_EXECUTABLE=$PWD/.venv/bin/python" \
  "-DNABBIT_NSTOOL_EXECUTABLE=$PWD/build/nstool/nstool"
cmake --build build/tools --parallel 4
ctest --test-dir build/tools --no-tests=error --output-on-failure --parallel 4
```

See [testing](testing.md) for coverage and additional checks.

## Building the game

Use the [import commands](importing.md#usage) to populate `build/import`
or substitute an existing import in `NABBIT_GAME_DIR`.

### Windows

```powershell
cmake -S . -B build/game -G Ninja `
  "-DCMAKE_BUILD_TYPE=Release" `
  "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/llvm-mingw.cmake" `
  "-DLLVM_MINGW_ROOT=$env:LLVM_MINGW_ROOT" `
  "-DPython3_EXECUTABLE=$PWD/.venv/Scripts/python.exe" `
  "-DNABBIT_GAME_DIR=$PWD/build/import"
cmake --build build/game --target nabbit-game --parallel 8
```

See [module startup](recompiler.md#module-startup) for how the runner uses these files.

## Running the game

```powershell
.\build\game\nabbit-game.exe "$PWD/build/game/generated"
```

## Cross-compiling for Windows

On Linux, set `LLVM_MINGW_ROOT` to the absolute path of a Linux-hosted
LLVM-MinGW toolchain. The toolchain file uses extensionless compiler
names on Linux and `.exe` names on Windows. For example, use a separate
build tree for a Windows target.

```sh
cmake -S . -B build/windows-cross -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
  "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/llvm-mingw.cmake" \
  "-DLLVM_MINGW_ROOT=$LLVM_MINGW_ROOT"
cmake --build build/windows-cross --parallel 4
```

Run Windows binaries and their native tests on Windows. Python format
and import tests run on either host.
