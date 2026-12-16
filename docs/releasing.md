# Packaging Nabbit Launcher

## Offline directory bundles

Use this format when an offline installation must include the compiler,
Python, CMake, Ninja, NSTool and a matching graphics SDK up front.
Keep the entire directory together. It contains the native executable,
configuration library, Python/Tk interface, tracked build sources and licenses. The builder
records file sizes and SHA-256 digests for verification. The inventory
cannot authenticate the publisher.

Start with a clean checkout. Use new output and extraction directories.
`--allow-dirty` marks a local development snapshot. Keep private keys,
game resources, generated game builds and player data out of the bundle.

### Windows

Build [NSTool](building.md#building-the-import-backend) and export the
[Windows graphics SDK](building.md#relocatable-graphics-sdk) with the
same LLVM-MinGW 20261117 UCRT x64 installation used for packaging.
Use Python 3.14.10 x64 with Tk, CMake 4.5.1 and the Ninja 1.13.2 wheel
(`1.13.2.git.kitware.jobserver-pipe-1`).
Use the [runtime build](building.md#runtime-checks) for the launcher and
configuration library.

Use `python -B tools/build_windows_bundle.py --help` for the required
inputs. Pass the base Python installation, the complete CMake `data`
directory and a packages directory with wheel license metadata. The
builder expects capstone 5.0.9 and lz4 4.4.5.
 It also verifies cryptography
46.0.5, cffi 2.1.1, pycparser 3.12 and a matching `_cffi_backend*.pyd`.

The older `tools/build_launcher_bundle.py` entry point invokes the same
Windows builder with the same arguments.
