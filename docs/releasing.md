# Publishing Nabbit Launcher

A GitHub release contains `Nabbit-windows-x86_64.zip`, `Nabbit-linux-x86_64.tar.gz` and
`SHA256SUMS`. Each archive has one top-level directory with the native
launcher, offline tools, source, notices and user guides. The Linux
package targets Ubuntu 26.04 Desktop x86-64. See the
[download instructions](launcher.md#downloads) to verify either package.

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
From a checkout, the GitHub CLI can download both launcher archives
and their checksums into a new directory. For a private repository,
sign in with an account that has access.

```sh
gh release download --dir build/latest --pattern 'Nabbit-windows-x86_64.zip' \
  --pattern 'Nabbit-linux-x86_64.tar.gz' --pattern SHA256SUMS
```

## Nightly

Every push to `main`, including a merged pull request, builds the tip
of that push. A push with several commits produces one nightly after
all checks pass. Pull requests, other branches and manual workflow
runs only run checks.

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

## Verification and recovery

The [workflow](../.github/workflows/build.yml) packages each platform
in its runtime job and runs the offline checks on an extracted copy.
Only release builds transfer the two tested archives to the publishing
job. The temporary Actions artifacts expire after one day.

`bundle.json` keeps the short commit in `version` and the full commit in
`revision`. Published packages also include `channel` (`stable` or
`nightly`) and `release` (the tag). For a local packaging check, pass
`--release nightly` or `--release v0.1.0` to the platform bundle builder
in a clean checkout. This only labels the package. Development builds
using `--allow-dirty` cannot carry a release label.

Only the publishing job requests `contents: write`. It checks both
manifests against the triggering commit, computes the two SHA-256
digests and uploads all three assets to a draft. It compares the
uploaded names, sizes and digests with the local files before making
the release visible.

If an upload fails, rerun failed jobs while the artifacts are available.
After they expire, rerun all jobs for the same push. The publisher can
repair its own draft for that commit. It refuses to overwrite published
downloads or unrelated drafts. If cleanup alone fails, the new release
is already visible. Check the tag rules before retrying the job.
