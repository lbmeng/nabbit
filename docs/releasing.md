# Publishing Nabbit Launcher

Each GitHub release ships four downloads and one `SHA256SUMS` file.

| Platform | Standalone | RecompLauncher |
| --- | --- | --- |
| Windows x64 | `NabbitLauncher-windows-x86_64.exe` | `NabbitLauncher-windows-x86_64.zip` |
| Linux x86-64 | `NabbitLauncher-linux-x86_64` | `NabbitLauncher-linux-x86_64.AppImage` |

Each standalone executable carries a ZIP payload with the tracked
build sources, preparation scripts, patched NSTool, user guides,
third-party notices and a manifest. The footer records the payload
length and a SHA-256 digest covering the executable and payload.
The [download instructions](launcher.md#downloads) explain how to verify
the whole file. Linux targets Ubuntu 26.04 Desktop x86-64.

The first preparation downloads the interpreter, build tools and SDK
inputs from the [pinned upstream locations](../tools/launcher_dependencies.json).
Later runs verify the local cache and reuse compatible tools. See
[offline setup](launcher.md#build-tools-and-offline-use) to use an
existing set of downloads. The RecompLauncher packages use this same
on-demand tool cache and contain the corresponding standalone executable
unchanged.

## Stable

Choose a tested commit on `main` that includes the publishing workflow.
Create an annotated tag of the form `vMAJOR.MINOR.PATCH`. Use decimal
components without leading zeros. For example, after reviewing the
current remote tip and choosing an unused version, run the following.

```sh
git fetch origin main
git log -1 origin/main
git tag -a v0.1.0 origin/main -m "Nabbit v0.1.0"
git push origin refs/tags/v0.1.0
```

Pushing the new tag runs all four checks again. The publisher resolves
the tag to a commit, checks that it belongs to `main` and verifies it
again before publishing. GitHub generates the release notes and marks
the stable release as **Latest**. Use a new version for corrections.
Moving an existing tag does not trigger publication.

After the first stable release, open **Releases → Latest** on GitHub.
From a checkout, the GitHub CLI can download both standalone programs
and their checksums into a new directory. For a private repository,
sign in with an account that has access.

```sh
gh release download --dir build/latest --pattern 'NabbitLauncher-windows-x86_64.exe' \
  --pattern 'NabbitLauncher-linux-x86_64' --pattern SHA256SUMS
```

## Nightly

The [nightly workflow](../.github/workflows/nightly.yml) checks `main`
daily at 18:17 UTC (02:17 the next day in Beijing). It compares the tip
of `main` at the scheduled trigger with the most recent nightly published
by GitHub Actions. If there are no new commits, it skips the builds and
publication. Drafts, stable releases and manual prereleases do not count.

For the first nightly or when there are new commits, the workflow runs
all four checks on that commit and publishes one nightly if they pass.
Pushes to `main` (including merges), pull requests and manual runs only
trigger checks. Other branches rely on the `pull_request` event so that
each update to an open pull request runs CI once.

A tag such as `nightly-20260101-0123456789ab` uses the UTC commit date
and the first 12 hexadecimal digits of the tested commit. This keeps
the name consistent across hosts and retries. Each nightly is a
prerelease and leaves the latest stable release unchanged.

After publishing a nightly, the workflow retains the ten most recently
published nightlies. It deletes older workflow-owned releases and
their matching tags. It skips drafts, stable versions, unrelated
prereleases and tags that have moved. Allow the repository token to
create and delete nightly tags. Immutable releases or tag rules that
forbid deletion can prevent automatic cleanup.

## Local packaging

Start from a clean checkout. Follow the [prerequisites](building.md#prerequisites)
for your host and [build the patched NSTool](building.md#building-the-import-backend).
Keep the same environment for the commands below. Start with a fresh
`build/launcher` directory and choose an output directory without an
existing download of the same name. Strip the executable **before**
attaching the payload. Stripping a finished download can destroy it.

The builder selects tracked source files from the checkout. It excludes
Git history, untracked inputs and build output. A CMake executable alone
does not contain the source snapshot, release metadata or notices.

### Windows

Use the same LLVM-MinGW root to compile the launcher, inspect PE imports
and collect runtime notices. The launcher-only build below fetches SDL3
under `build/launcher/_deps`.

```powershell
cmake -S . -B build/launcher -G Ninja `
  "-DCMAKE_BUILD_TYPE=Release" `
  "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/llvm-mingw.cmake" `
  "-DLLVM_MINGW_ROOT=$env:LLVM_MINGW_ROOT" `
  "-DPython3_EXECUTABLE=$PWD/.venv/Scripts/python.exe" `
  "-DBUILD_TESTING=OFF"
cmake --build build/launcher --target nabbit-launcher --parallel 4
if ($LASTEXITCODE) { throw "Cannot build the launcher" }
& "$env:LLVM_MINGW_ROOT/bin/llvm-strip.exe" --strip-unneeded `
  -o build/launcher.exe build/launcher/NabbitLauncher.exe
if ($LASTEXITCODE) { throw "Cannot strip the launcher" }
python -B tests/check_launcher_imports.py `
  "$env:LLVM_MINGW_ROOT/bin/llvm-readobj.exe" build/launcher.exe
if ($LASTEXITCODE) { throw "Unexpected launcher dependency" }
python -B tools/build_single_launcher.py --launcher build/launcher.exe `
  --sdl-source build/launcher/_deps/nabbit_sdl-src `
  --toolchain "$env:LLVM_MINGW_ROOT" --nstool build/nstool/nstool.exe `
  --nstool-sources build/nstool/_deps --output build/dist
if ($LASTEXITCODE) { throw "Cannot package the launcher" }
.\build\dist\NabbitLauncher-windows-x86_64.exe --verify-package | Out-Host
```

CI reuses its Windows runtime build. With that configuration the launcher
is in `build/windows` and the SDL3 sources are under
`build/windows/graphics-deps/_deps`. Keep the executable and source path
from the same configuration.

### Linux

Build with static SDL3 and libcrypto in a separate directory, with
tests disabled. Check that neither appears in the dynamic dependencies.

```sh
cmake -S . -B build/launcher -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  "-DPython3_EXECUTABLE=$PWD/.venv/bin/python" \
  -DBUILD_TESTING=OFF \
  -DNABBIT_STANDALONE_LAUNCHER=ON
cmake --build build/launcher --target nabbit-launcher --parallel 4
strip --strip-unneeded -o build/launcher.bin build/launcher/NabbitLauncher
readelf -d build/launcher.bin | grep NEEDED
python3 -B tools/build_single_launcher.py --launcher build/launcher.bin \
  --sdl-source build/launcher/_deps/nabbit_sdl-src \
  --nstool build/nstool/nstool --nstool-sources build/nstool/_deps \
  --output build/dist
./build/dist/NabbitLauncher-linux-x86_64 --verify-package
```

On either platform, run the [single-file tests](testing.md#launcher-packages)
on the finished download. Use `--version` to identify the build and
`--licenses` to inspect its notices.

### Tool cache compatibility

The runtime key covers the target ABI, pinned download digests, installer,
compiler options and graphics SDK inputs. Update `runtime_files()` in the
[packager](../tools/build_single_launcher.py) when another file affects
tool installation. UI, game or publishing changes can reuse the installed
tools when the recipe stays the same.

If no valid cache matches the current key, the launcher considers only
older keys explicitly listed for **that key** in the embedded manifest.
The builder reads the
[compatibility map](../tools/launcher_legacy_runtimes.json) for this key.
The launcher verifies the index and files before reusing an older
directory in place. Without a verified match, it assembles the tools
again from verified cached or newly downloaded inputs.

Review the toolchain, SDK and installer before adding a mapping. Older
recipes used different Python package paths or hashed all of `cmake/` and
`tools/`. Account for both LF and CRLF checkouts.

## RecompLauncher packages

Start with the [standalone download](#local-packaging) from this checkout.
Build the [ROM-free runtime](building.md#runtime-checks) in `build/runtime`
on the same platform for the `nabbit-launcher-fixture` test program.

The [source profile](../recomplauncher.json) omits the optional `repo`
field. Packaging fills it with `GITHUB_REPOSITORY` in GitHub Actions or
the owner and name from the local GitHub `origin` remote. After a rename,
update your local remote. For a mirror or a checkout without a GitHub
remote, set `GITHUB_REPOSITORY` to `owner/name` before building and keep
it set while packaging and testing.

The game, launcher and Linux desktop entry use `io.github.<owner>.Nabbit`.
Renaming the repository leaves this ID unchanged. After a transfer to
another owner, reconfigure and rebuild the launcher before packaging.
Players build the game from the embedded profile, so their own Git
settings cannot change the desktop ID.

The executable's source snapshot, the ZIP and the AppImage carry the
same generated profile. Package the Windows build with the profile at
the root of the ZIP, then test the extracted files.

```powershell
python -B tools/build_recomplauncher.py build/dist/NabbitLauncher-windows-x86_64.exe
if ($LASTEXITCODE) { throw "Cannot build the ZIP" }
python -B tests/test_recomplauncher.py build/dist/NabbitLauncher-windows-x86_64.exe `
  build/runtime/nabbit-launcher-fixture.exe
```

On Linux install `squashfs-tools`. The builder downloads and verifies the
pinned type 2 runtime. To build offline, append `--runtime PATH` pointing
to a local copy of the same `runtime-x86_64`. The profile lives at the
AppDir root beside `AppRun`, a relative link to `usr/bin/NabbitLauncher`.
RecompLauncher can run this directory without FUSE. The build targets
Ubuntu 26.04 x86-64 with glibc 2.43. The AppImage uses the same system
libraries and tool prerequisites as the Linux executable.

```sh
python3 -B tools/build_recomplauncher.py build/dist/NabbitLauncher-linux-x86_64
xvfb-run -a python3 -B tests/test_recomplauncher.py build/dist/NabbitLauncher-linux-x86_64 \
  build/runtime/nabbit-launcher-fixture
```

CI passes `--schema PATH` to the Linux test to check the upstream
[format 1 schema](https://github.com/elripalda/RecompLauncher/blob/a154eeb2b63135ba6d09753008876a1250791f7d/docs/recomplauncher.schema.json).
When updating that revision, review the format changes and update the
download digest in the workflow. The profile declares `start.opens` as
`game`. The older 0.95.0-beta.2 schema predates this field.

Publishing these assets does not add the project to the public catalog.
Before [submitting a listing](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md#get-listed),
check source visibility, stable release availability and acceptance of
the on-demand build tool downloads. The catalog handles prereleases
through a separate beta channel.

## Offline directory bundles

Use this format when an offline installation must include the compiler,
Python, CMake, Ninja, NSTool and a matching graphics SDK up front.
These optional developer bundles are separate from the GitHub downloads.
For offline use of the single-file launcher, follow the
[cache import instructions](launcher.md#build-tools-and-offline-use).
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

## Verification and recovery

The [workflow](../.github/workflows/build.yml) packages each platform
in its runtime job and exercises cold setup and offline reuse on a
relocated copy. It then extracts the matching RecompLauncher package
and checks managed startup. Only release builds transfer the two
platform artifacts to the publishing job. Each artifact holds the
standalone program and its wrapper. They expire after one day.

The embedded `bundle.json` keeps the short commit in `version` and the full
commit in `revision`. Published packages also include `channel` (`stable` or
`nightly`) and `release` (the tag). For a local packaging check, pass
`--release nightly` or `--release v0.1.0` to `tools/build_single_launcher.py`
in a clean checkout. This only labels the package. Development builds
using `--allow-dirty` cannot carry a release label.

The nightly check and all four build jobs use `contents: read`. Only
the publishing job runs with `contents: write`. It checks the payloads
and their inventories without executing either binary, compares both
manifests with the triggering commit, and verifies all four file
digests against the read-only jobs' outputs. It uploads the four
downloads and `SHA256SUMS` to a draft. It compares the
uploaded names, sizes and digests with the local files before making
the release visible.

If an upload fails, rerun failed jobs while the artifacts are available.
After they expire, rerun all jobs for the same commit. The publisher can
repair its own draft for that commit. It refuses to overwrite published
downloads or unrelated drafts. If cleanup alone fails, the new release
is already visible. Check the tag rules before retrying the job.
