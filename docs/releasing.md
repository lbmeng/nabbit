# Packaging Nabbit Launcher

## Offline directory bundles

Use this format when an offline installation must include the compiler,
Python, CMake, Ninja, NSTool and a matching graphics SDK up front.
Keep the entire directory together. It contains the native executable,
configuration library, tracked build sources and licenses. The builder
records file sizes and SHA-256 digests for verification. The inventory
cannot authenticate the publisher.

Start with a clean checkout. Use new output and extraction directories.
`--allow-dirty` marks a local development snapshot. Keep private keys,
game resources, generated game builds and player data out of the bundle.

### Windows

Build [NSTool](building.md#building-the-import-backend) and export the
[Windows graphics SDK](building.md#relocatable-graphics-sdk) with the
same LLVM-MinGW 20261117 UCRT x64 installation used for packaging.
Use Python 3.14.10 x64, CMake 4.5.1 and the Ninja 1.13.2 wheel
(`1.13.2.git.kitware.jobserver-pipe-1`).
Use the [runtime build](building.md#runtime-checks) for the launcher and
configuration library.

The [Windows prerequisites](building.md#windows) install the five Python
dependencies in one directory. Keep their `.dist-info` directories and
exactly one `_cffi_backend*.pyd` for that interpreter, even if you skip
firmware import. Supply the base Python installation and CMake's complete
`data` directory.

```powershell
$packages = "$PWD/.venv/Lib/site-packages"
$pythonHome = python -c "import sys; print(sys.base_prefix)"
python -B tools/build_windows_bundle.py `
  --python-home "$pythonHome" --python-packages "$packages" `
  --cmake-root "$packages/cmake/data" --ninja .venv/Scripts/ninja.exe `
  --ninja-license "$packages/ninja-1.13.2.dist-info/licenses/LICENSE_Apache_20" `
  --toolchain "$env:LLVM_MINGW_ROOT" --graphics-sdk build/graphics-sdk `
  --nstool build/nstool/nstool.exe --nstool-sources build/nstool/_deps `
  --launcher build/runtime/NabbitLauncher.exe `
  --config-library build/runtime/nabbit-config.dll --output build/Nabbit
if ($LASTEXITCODE) { throw "Cannot build the directory bundle" }
python -B tools/archive_launcher.py build/Nabbit build/dist `
  --extract-to "build/offline check"
if ($LASTEXITCODE) { throw "Cannot archive the directory bundle" }
python -B tests/test_launcher_bundle.py "$PWD/build/offline check/Nabbit-windows-x86_64"
```

The relocation test builds and runs the native targets with only
Windows system directories on `PATH` and verifies the package inventory.
The bundle does not include a Vulkan loader or a GPU driver.

With the interpreter temporarily unavailable, the test opens the window
and launches a synthetic installation twice to verify that its location
persists.

The older `tools/build_launcher_bundle.py` entry point invokes the same
Windows builder with the same arguments.

### Linux

Install the [Ubuntu prerequisites](building.md#linux). Complete the
[NSTool build](building.md#building-the-import-backend) and
[runtime build](building.md#runtime-checks) first. The builder assembles
the SDK from Ubuntu 26.04 headers and shared libraries. It expects Python
3.14, CMake 4.2, Clang/LLD 21 and GCC 15 development files. Use `--prefix`
for an additional extracted Ubuntu `/usr` tree.

```sh
python3 -B tools/build_linux_bundle.py \
  --python-packages .venv/lib/python3.14/site-packages \
  --nstool build/nstool/nstool --nstool-sources build/nstool/_deps \
  --launcher build/runtime/NabbitLauncher --config-library build/runtime/nabbit-config.so \
  --output build/Nabbit
python3 -B tools/archive_launcher.py build/Nabbit build/dist \
  --extract-to "build/offline check"
xvfb-run -a python3 -B tests/test_launcher_bundle.py \
  "$PWD/build/offline check/Nabbit-linux-x86_64"
```

The archive is `build/dist/Nabbit-linux-x86_64.tar.gz`.

The launcher loads SDL3 and libcrypto from the bundled SDK. The test
rebuilds the launcher and runtime with an empty `PATH`, temporarily moves
the interpreter out of reach, checks window startup and direct play, and
verifies the restored inventory.

The prepared game keeps SDL3 and shaderc in `lib/` beside its executable.
It uses the desktop Vulkan loader and driver, Pango/Cairo, OpenSSL 3 and
system runtime libraries. The compiler sysroot is private to the build.
Earlier glibc releases and other distributions have not been validated.
