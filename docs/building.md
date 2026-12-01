# Building Nabbit

## Build configurations

Use a separate Ninja build directory for each configuration. Run commands
from the root of the checkout. Keep local inputs, generated files and
downloads out of version control.

| Directory | Purpose |
| --- | --- |
| `build/tools` | Debug build and basic ROM-free tests |

## Prerequisites

Install Git, CMake 3.24 or later, Ninja, Python 3.10 or later and a toolchain
with C++20 support.

### Linux

Use Ubuntu 26.04 x86-64. These Bash commands set up the tool tests and select Clang 21 for new build trees.
Keep this shell open while following the examples.

```sh
sudo apt-get update
sudo apt-get install --no-install-recommends \
  ca-certificates git build-essential clang-21 libstdc++-15-dev \
  cmake ninja-build python3-venv

python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install cryptography==46.0.5
export CC=clang-21 CXX=clang++-21
```

## ROM-free builds

### Format and import checks

These commands use synthetic packages. The optional integration tests
require Python `cryptography` and NSTool. Follow the [upstream download
instructions](importing.md#upstream-binary-for-integration-tests) first. To omit the integration tests, leave out the
`NABBIT_NSTOOL_EXECUTABLE` argument in a fresh build directory.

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
