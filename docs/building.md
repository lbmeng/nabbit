# Building Nabbit

## Build configurations

Use a separate Ninja build directory for each configuration. Run commands
from the root of the checkout. Keep local inputs, generated files and
downloads out of version control. The [game build](#building-the-game)
uses an imported directory and does not require a launcher build.
The [preparation worker](preparing.md) can also build and publish a local
installation directly from your checkout.
A downloaded [launcher](launcher.md) builds from the source snapshot it
embeds. To test local edits, use CMake or the worker in this checkout.

| Directory | Purpose |
| --- | --- |
| `build/tools` | Debug build and basic ROM-free tests |
| `build/nstool` | Import backend and its dependencies |
| `build/runtime` | Release build of the runtime tests with synthetic module metadata |
| `build/game` | Static game executable and generated images |
| `build/asan` | Standalone AddressSanitizer probe |
| `build/launcher` | Launcher executable before packaging |
| `build/dist` | Packaged downloads |

## Prerequisites

Install Git, CMake 3.24 or later, Ninja, Python 3.10 or later and a toolchain
with C++20 support. The Windows graphics subproject requires CMake 3.25 or later.
The game needs a working display and a Vulkan 1.1 or newer device.
The launcher uses SDL3 and can run without Vulkan.

Use a checkout with a GitHub `origin` or set `GITHUB_REPOSITORY` to
`owner/name` before configuring. CMake reads Git configuration locally.
Packaged source trees already contain the repository in their profile.

### Windows

The Windows x64 host archive `llvm-mingw-20261117-ucrt-x86_64.zip` is available
from the [official release](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261117).
Its verified SHA-256 is
`4d002e330a0f703625aa5ccbc37e96f8f824413e163bfc7336774aabd2c3a412`.

The offline directory builder expects Python 3.14.10 x64, CMake 4.5.1
and Ninja 1.13.2. Use this Python version to create the environment if
you also plan to [package the launcher](releasing.md#offline-directory-bundles).

Extract the UCRT x64 archive and adjust the first line to match its
location. Run these commands once in PowerShell and keep the same session
for the following examples.

```powershell
$env:LLVM_MINGW_ROOT = "E:/tools/llvm-mingw-20261117-ucrt-x86_64"
python -m venv .venv
$env:PATH = "$PWD\.venv\Scripts;$env:PATH"
python -m pip install cmake==4.5.1 ninja==1.13.2 capstone==5.0.9 lz4==4.4.5 `
  cryptography==46.0.5 cffi==2.1.1 pycparser==3.12
```

Quote each complete `-DNAME=value` argument in PowerShell. The project
toolchain file selects the Windows compiler and resource compiler from
`LLVM_MINGW_ROOT`. Pass the environment value to CMake as shown below.

### Linux

Use Ubuntu 26.04 x86-64. These Bash commands set up the development,
test and packaging dependencies and select Clang 21 for new build trees.
Keep this shell open while following the examples.

```sh
sudo apt-get update
sudo apt-get install --no-install-recommends \
  ca-certificates git build-essential clang-21 libstdc++-15-dev \
  cmake ninja-build python3-venv llvm-21 \
  libssl-dev xauth xvfb fonts-dejavu-core \
  libclang-rt-21-dev lld-21 pkg-config libsdl3-dev libshaderc-dev libvulkan-dev \
  libpango1.0-dev libglib2.0-dev libcairo2-dev libharfbuzz-dev \
  mesa-vulkan-drivers fonts-noto-cjk xdg-utils patchelf desktop-file-utils \
  libcurl4-openssl-dev libjitterentropy3-dev libzstd-dev zlib1g-dev \
  curl squashfs-tools python3-jsonschema

python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install capstone==5.0.9 lz4==4.4.5 \
  cryptography==51.0.1 cffi==2.1.1 pycparser==3.12
export CC=clang-21 CXX=clang++-21
```

Use SDL3 3.4 or later and a shaderc package linked with glslang and
SPIRV-Tools. Native game and runtime builds require 64-bit Clang.
The basic tool configuration also supports GCC.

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

## Building the launcher

Build the launcher separately when working on its desktop interface.
The native target also builds the configuration library. A CMake build
produces a development executable. Release metadata, third-party notices,
sources and the import backend are added by the [packaging step](releasing.md#local-packaging).
Run `--version`, `--licenses` and `--verify-package` on the packaged file.

### Windows

```powershell
cmake -S . -B build/launcher -G Ninja `
  "-DCMAKE_BUILD_TYPE=Release" `
  "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/llvm-mingw.cmake" `
  "-DLLVM_MINGW_ROOT=$env:LLVM_MINGW_ROOT" `
  "-DPython3_EXECUTABLE=$PWD/.venv/Scripts/python.exe" `
  "-DBUILD_TESTING=OFF"
cmake --build build/launcher --target nabbit-launcher --parallel 4
```

### Linux

For a single-file release, skip the development build below. Use the
[static build](releasing.md#local-packaging) in a fresh `build/launcher`
directory.

```sh
cmake -S . -B build/launcher -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  "-DPython3_EXECUTABLE=$PWD/.venv/bin/python" \
  -DBUILD_TESTING=OFF
cmake --build build/launcher --target nabbit-launcher --parallel 4
```

## Building the import backend

CMake fetches pinned source archives, verifies their SHA-256 digests and
links NSTool 1.9.2 with the copy of libpietendo under `third_party/`.
This step needs no game files or keys. Use this build for [XCI and NSP
imports](importing.md#usage) and for packaging. The test checks the empty
BKTR table encountered in update 1.0.2.

### Windows

```powershell
cmake -S cmake/nstool -B build/nstool -G Ninja `
  "-DCMAKE_BUILD_TYPE=Release" `
  "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/llvm-mingw.cmake" `
  "-DLLVM_MINGW_ROOT=$env:LLVM_MINGW_ROOT"
cmake --build build/nstool --parallel 4
ctest --test-dir build/nstool --no-tests=error --output-on-failure
```

### Linux

```sh
cmake -S cmake/nstool -B build/nstool -G Ninja \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/nstool --parallel 4
ctest --test-dir build/nstool --no-tests=error --output-on-failure
```

Use `build/nstool/nstool.exe` on Windows and `build/nstool/nstool` on Linux.

## ROM-free builds

### Format and import checks

These commands use synthetic packages. The optional integration tests
require Python `cryptography` and NSTool. Build the [import backend](#building-the-import-backend)
above first, or point `NABBIT_NSTOOL_EXECUTABLE` at the
[official binary](importing.md#upstream-binary-for-integration-tests)
used by the basic CI jobs. To omit the integration tests, leave out the
`NABBIT_NSTOOL_EXECUTABLE` argument in a fresh build directory. The basic
build includes the native launcher but requires no Vulkan driver.
On headless Linux, use Xvfb for the window tests.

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
xvfb-run -a ctest --test-dir build/tools --no-tests=error --output-on-failure --parallel 4
```

### Runtime checks

Configure `NABBIT_RUNTIME_TESTS=ON` without `NABBIT_GAME_DIR`. This builds
the production host, rendering and audio code with synthetic metadata
from `tests/fixtures/runtime`. It produces test programs and no playable
game. The examples include the optional NSTool integration tests. To
require all Vulkan probes, follow the [GPU test instructions](testing.md#required-gpu-probes).

#### Windows

```powershell
cmake -S . -B build/runtime -G Ninja `
  "-DCMAKE_BUILD_TYPE=Release" `
  "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/llvm-mingw.cmake" `
  "-DLLVM_MINGW_ROOT=$env:LLVM_MINGW_ROOT" `
  "-DPython3_EXECUTABLE=$PWD/.venv/Scripts/python.exe" `
  "-DNABBIT_RUNTIME_TESTS=ON" `
  "-DNABBIT_FETCH_VULKAN_HEADERS=ON" `
  "-DNABBIT_NSTOOL_EXECUTABLE=$PWD/build/nstool/nstool.exe"
cmake --build build/runtime --parallel 4
ctest --test-dir build/runtime --no-tests=error --output-on-failure --parallel 4
```

#### Linux

```sh
cmake -S . -B build/runtime -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  "-DPython3_EXECUTABLE=$PWD/.venv/bin/python" \
  -DNABBIT_RUNTIME_TESTS=ON \
  "-DNABBIT_NSTOOL_EXECUTABLE=$PWD/build/nstool/nstool"
cmake --build build/runtime --parallel 4
xvfb-run -a ctest --test-dir build/runtime --no-tests=error --output-on-failure --parallel 4
```

Use [CTest and the standalone probes](testing.md) to check the selected
configuration. CI names its runtime directory `build/windows` on Windows
and `build/linux` on Linux. The local examples use `build/runtime` on
both systems.

## Building the game

Use the [import commands](importing.md#usage) to populate `build/import`
or substitute an existing import in `NABBIT_GAME_DIR`.
Include `control.nacp` from the game's Control content.
Allow space for a copy of `romfs/` in `build/game/generated/romfs.bin`.
[Firmware data](firmware.md) is optional. Without MiiModel resources the
built-in fallback leaves Mii heads invisible.
The commands also build `nabbit-yaz0` for local shader collection.

### Windows

```powershell
cmake -S . -B build/game -G Ninja `
  "-DCMAKE_BUILD_TYPE=Release" `
  "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/llvm-mingw.cmake" `
  "-DLLVM_MINGW_ROOT=$env:LLVM_MINGW_ROOT" `
  "-DPython3_EXECUTABLE=$PWD/.venv/Scripts/python.exe" `
  "-DNABBIT_GAME_DIR=$PWD/build/import" `
  "-DNABBIT_FETCH_VULKAN_HEADERS=ON"
cmake --build build/game --target nabbit-game nabbit-yaz0 --parallel 8
```

### Linux

```sh
cmake -S . -B build/game -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  "-DPython3_EXECUTABLE=$PWD/.venv/bin/python" \
  "-DNABBIT_GAME_DIR=$PWD/build/import"
cmake --build build/game --target nabbit-game nabbit-yaz0 --parallel 8
```

For the full set of tests, build all targets in this directory before
[running CTest](testing.md). See [static recompilation](recompiler.md#module-startup)
for the generated files and startup checks.

## Running the game

The runner finds `generated/` beside the executable. An optional positional
argument selects another image directory. Linux resolves the executable
via `/proc/self/exe`.
The graphics cache lives in `cache/` under the working directory. The
examples start in `build/game` to keep the cache with this build.
To protect existing progress, set `NABBIT_USER_DIR` to a separate
absolute path before launching the game.

```powershell
Push-Location build/game
try {
  .\nabbit-game.exe | Out-Host
} finally {
  Pop-Location
}
```

```sh
(cd build/game && ./nabbit-game)
```

The game sends standard output and errors to `logs/nabbit.log` inside
the user directory. The current log and four earlier runs are retained.
Each start rotates the files through `nabbit.log.1` to `nabbit.log.4`,
newest first. Even `--help` and early module errors go to this log.
Writes are unbuffered. A second instance cannot rotate or share logs
while another process holds `logs/nabbit.lock` there.
The Windows GUI executable opens no console and reports log initialization
errors in a dialog.
Windows graphics preparation writes these errors to standard error to
avoid blocking the worker.
Linux uses standard error in both modes. See [player data](../README.md#player-data)
for the default directories.

## Graphics dependencies

### Windows

The [graphics subproject](../cmake/graphics/CMakeLists.txt) builds
static SDL3 and shaderc libraries from pinned, verified sources. Allow
extra time for the first build. The Windows game requires a Vulkan driver.
The build generates an import library from `vulkan-1.dll`. Set
`NABBIT_FETCH_VULKAN_HEADERS=ON` to download the pinned headers or pass
`NABBIT_VULKAN_INCLUDE_DIR` pointing to an existing include directory.

A [relocatable graphics SDK](#relocatable-graphics-sdk) can supply the
headers and libraries offline. For runtime tests, `NABBIT_VULKAN_LOADER`
defaults to the system loader. Set it to the absolute path of another
Windows loader or pass `"-DNABBIT_VULKAN_LOADER="` for a driver-free
build. Without a loader CMake compiles the shader probe but omits GPU
execution tests. This mode is incompatible with `NABBIT_REQUIRE_GPU_TESTS=ON`.

### Linux

The native build uses shared SDL3 and shaderc, Pango/Cairo, OpenSSL 3,
POSIX threads and the desktop Vulkan loader. Use a real display session
and a supported GPU for game and performance checks. Xvfb and a software
driver can exercise the offscreen tests.

### Relocatable graphics SDK

Export the Windows SDK with the same LLVM-MinGW distribution used to
compile the game. Start with the `build/runtime` configuration using
`NABBIT_FETCH_VULKAN_HEADERS=ON`.

```powershell
$build = "$PWD/build/runtime"
$cmake = "$PWD/.venv/Lib/site-packages/cmake/data/bin/cmake.exe"
python -B tools/export_graphics_sdk.py `
  --dependencies "$build/graphics-deps" `
  --vulkan-headers "$build/_deps/nabbit_vulkan_headers-src/include" `
  --output "$PWD/build/graphics-sdk" `
  --cmake "$cmake" `
  --compiler "$env:LLVM_MINGW_ROOT/bin/x86_64-w64-mingw32-clang.exe"
```

Use a fresh output directory and keep the dependency build idle during
export. The exporter installs relocatable SDL targets, static libraries,
headers and licenses. The manifest records source and compiler identities
and each file's size and SHA-256. An interrupted export leaves temporary
files for inspection.

In a fresh CMake build, pass `"-DNABBIT_GRAPHICS_SDK=$PWD/build/graphics-sdk"`
in place of the header download option. CMake verifies the SDK before
importing targets. It rejects missing, unexpected, changed or linked files
and incompatible inputs. The SDK identity participates in shader cache
selection. No game content is included.

The Linux directory builder assembles its own SDK from Ubuntu headers
and shared libraries. Select the SDK for the target platform even when
cross-compiling.

## AddressSanitizer builds

For an imported game, add `"-DNABBIT_GAME_ASAN=ON"` to the game
configuration and rebuild `nabbit-game`. This instruments host graphics
and audio code, leaving generated game code uninstrumented. Turn the
option off and relink before packaging. To test ASan without game
files, run the standalone probe below.

### Windows

CMake looks for a complete set of LLVM-MinGW ASan, C++ and unwind DLLs
in `x86_64-w64-mingw32/bin` and then `bin` under `LLVM_MINGW_ROOT`.
It copies the selected set next to the executable. Set
`ASAN_SYMBOLIZER_PATH` to the toolchain's `bin/llvm-symbolizer.exe` for
symbolized stacks. Exceptions outside guest memory pass back to ASan.

```powershell
cmake -S tests/windows_asan -B build/asan -G Ninja `
  "-DCMAKE_BUILD_TYPE=Release" `
  "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/llvm-mingw.cmake" `
  "-DLLVM_MINGW_ROOT=$env:LLVM_MINGW_ROOT"
cmake --build build/asan --parallel 4
ctest --test-dir build/asan --no-tests=error --output-on-failure
```

### Linux

Install the matching `libclang-rt-21-dev` package. The probe checks
instrumented stack redzones and signal handling in the Linux entry point.

```sh
cmake -S tests/linux_asan -B build/asan -G Ninja \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/asan --parallel 4
ctest --test-dir build/asan --no-tests=error --output-on-failure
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
and import tests run on either host. To cross-compile a game, also supply
the import, Windows Vulkan headers and a Windows loader for generating
the import library.

Use native NSTool for imports on Linux. If you also need a Windows
NSTool executable, build it separately. The pinned libtoolchain source
includes `Windows.h` while the Linux-hosted toolchain supplies `windows.h`.
On a case-sensitive file system, use a local forwarding header for this
build only.

```sh
mkdir -p build/windows-cross/header-alias
printf '%s\n' '#include <windows.h>' > build/windows-cross/header-alias/Windows.h
cmake -S cmake/nstool -B build/windows-cross/nstool -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/llvm-mingw.cmake" \
  "-DLLVM_MINGW_ROOT=$LLVM_MINGW_ROOT"
CPLUS_INCLUDE_PATH="$PWD/build/windows-cross/header-alias" \
  cmake --build build/windows-cross/nstool --parallel 4
```

## Troubleshooting

- After changing compilers or target platforms, configure in a new build
  directory. CMake caches the compiler and dependency paths.
- If CMake cannot import Python packages, check `Python3_EXECUTABLE` in
  `CMakeCache.txt` and use that interpreter to install the dependencies.
- If a Windows graphics configure fails, inspect `graphics-configure.log`
  and `graphics-configure-errors.log` in the selected build directory.
- Set `NABBIT_VK_VALIDATION=1` to request Vulkan validation with a
  suitable layer installed. Check the [testing guide](testing.md) for
  graphics and gameplay checks.
