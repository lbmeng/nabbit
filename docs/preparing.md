# Preparing a local game build

Run `tools/prepare_game.py` from a checkout to build and verify a local
installation. The worker imports a package or uses an existing import,
compiles the game and publishes an isolated release. It also prepares
Vulkan pipelines on the active GPU before activation.

The [single-file launcher](launcher.md) runs its embedded worker with a
verified toolchain in the local cache. Run the worker from your checkout
or [build directly with CMake](building.md#building-the-game) to try
source edits. Both paths work without a launcher build.

## Unattended preparation

The [RecompLauncher profile](../recomplauncher.json) runs the packaged
launcher with `--prepare-game`. You can also invoke it directly. On
Windows, pipe to `Out-Host` to wait for the GUI executable and read its
output. Use absolute paths for the installation.

```powershell
.\NabbitLauncher-windows-x86_64.exe --prepare-game `
  --game "D:\Games\base.xci" --keys "D:\Keys\prod.keys" `
  --update "D:\Games\update.nsp" --install "D:\Nabbit\installation" | Out-Host
if ($LASTEXITCODE) { exit $LASTEXITCODE }
```

```sh
./NabbitLauncher-linux-x86_64 --prepare-game \
  --game="$HOME/Games/import" --install="$HOME/Games/Nabbit/installation"
```

`--game` accepts a base NSP or XCI with `--keys` and an optional
`--update`, or a completed Nabbit import directory. A firmware ZIP
or NCA directory supplied with `--firmware` requires `--keys` even for
an existing import. Omit unused options. Both `--name value` and
`--name=value` work. Preparing this way leaves desktop input preferences
unchanged.

The command reports UTF-8 `progress <fraction> <stage>` lines. A fraction
of 1 means the published release passed verification. Missing or invalid
input paths can produce `wrong-input <id> <reason>` on standard error.
Exit status 0 indicates success, 2 an argument error (including a
relative installation path), 130 cancellation, and 1 another failure.
Cancellation ends when the worker activates the release. The launcher
finishes verifying that release even if it receives a later cancellation
request. To launch the result use `--play <installation>`.

With `RECOMPLAUNCHER_DATA` set, the installation defaults to its
`installation` subdirectory. An explicit destination must match it.
The profile relies on this environment variable for both commands so
the frontend can translate the directory when running through Wine.
Package inspection and `--help` work without a valid data directory.
`--play` waits for the game and returns its exit code in this mode or
when `RECOMPLAUNCHER=1`. A standalone `--play` returns after startup.
See the [managed layout](launcher.md#recomplauncher) for cache and save
locations. Use `--prepare-cache` to install tools alone.

## Direct worker requests

Use the [development environment](building.md#prerequisites). Save one
of these examples as `build/request.json`. Replace the example values
with absolute paths to your own import and executables.

### Windows (PowerShell)

```json
{
  "schema": 1,
  "game": "E:/Nabbit/build/import",
  "cmake": "E:/Nabbit/.venv/Lib/site-packages/cmake/data/bin/cmake.exe",
  "ninja": "E:/Nabbit/.venv/Scripts/ninja.exe",
  "toolchain": "E:/Tools/llvm-mingw-20261117-ucrt-x86_64",
  "jobs": 8
}
```

Use the same LLVM-MinGW installation as your build. The worker reads
the toolchain directory from the request.

```powershell
python -B tools/prepare_game.py --request build/request.json `
  --workspace E:/Games/Nabbit
```

### Linux (Bash)

Choose a toolchain directory containing both `bin/clang` and `bin/clang++`.

```json
{
  "schema": 1,
  "game": "/home/player/Nabbit/build/import",
  "cmake": "/usr/bin/cmake",
  "ninja": "/usr/bin/ninja",
  "toolchain": "/usr/lib/llvm-21",
  "jobs": 8
}
```

```sh
python3 -B tools/prepare_game.py --request build/request.json \
  --workspace /home/player/Games/Nabbit
```

### Inputs and workspace

Use a separate workspace, outside the imported game and source inputs.
For a package import, replace `game` with `source`, `keys`, and `nstool`.
Add `update` for an update package. These fields take absolute file paths.
The existing import backend checks the title, content hashes, package
matching, and NSTool version. Keys remain local and are not copied into
the release or printed by the worker.

Optional `firmware` accepts a firmware ZIP or NCA directory and also requires
`keys` and `nstool`, including when `game` is an existing import. The
`import-system` stage selects only MiiModel, validates the resulting image,
and publishes it under `generated/system` in the release. Changing or removing
the selection creates the corresponding resource set without forcing a
game recompilation. An import failure preserves the current release. Rollback
also restores the older release's resource selection. Without `firmware`, the
runtime uses its built-in fallback with invisible Mii heads. This import
requires Python `cryptography` in addition to the recompiler dependencies.

On Windows, `graphics_deps` can select an existing graphics dependency build directory.
Do not build it concurrently from another workspace. `vulkan_headers` can
select an existing include directory containing `vulkan/vulkan.h`.
Without these options, CMake obtains the pinned graphics sources and headers.
Linux uses the system packages or a Linux `graphics_sdk` and rejects both
Windows-specific fields.

For a [verified graphics SDK](building.md#relocatable-graphics-sdk), set
`graphics_sdk` to its absolute path and omit `graphics_deps` and
`vulkan_headers`. The worker checks the SDK before reusing a build.
An incompatible or damaged SDK cannot replace the active release.

## Progress and cancellation

Standard output contains one UTF-8 JSON event per line. Each event carries
`protocol: 1` and, after startup, a `run_id`. The table lists the events.

| Event | Contents |
| --- | --- |
| `task` | Overall `status`, and `result` on completion |
| `stage` | `stage` name and `running`, `complete`, or `reused` status |
| `progress` | An `operation` and its `completed` and `total` counts |
| `log` | The current stage log `path` |
| `output` | A decoded chunk of command output in `text` |
| `error` | A startup or terminal `message` |

Inventory checks and `collect-shaders` count files. During
`prepare-graphics`, `completed` is the number of ready programs and
`total` is the catalog program count. The separate `pipelines` field
counts pipelines created. Never sum counts across operations.

Do not parse partial lines while following a live output file. Command output
is data inside the JSON `text` string and can contain embedded newlines.

To cancel, atomically write `cancel.json` in the workspace with the active
run identifier.

```json
{"run_id":"the identifier from the active task event"}
```

Cancellation stops the command's Windows job or Linux process group,
including child build processes.
The worker returns 130. A request for an old run does not cancel a later
retry. Closing or killing a worker also releases its process and workspace
locks. The next run retries unfinished stages.

## Results and recovery

`prepare.json` journals stage inputs and results. Completed stages are reused
only when their input fingerprints match and their outputs still validate.
Compiler scratch files live under `builds/`, imports under `imports/`, and
published runtime files under `releases/`. A release includes the native
executable, generated module/resource images and dependency licenses.
Generated C files remain in the build directory.

The `directory` field in each release pointer is relative to the installation
directory (`releases/<id>`). Move the whole installation together, including
the previous release. Select its new location before launching it again.

`current-build.json` changes only after a release has been copied and checked.
The previous pointer is retained in `previous-build.json` when activation
changes it. A failed import, compilation, or publication does not replace
the current release. Corrupt build outputs trigger regeneration, and corrupt
published files are replaced through a new release directory. Malformed or
unknown journal schemas fail explicitly rather than overwriting the journal.

After compilation, `collect-shaders` scans local resources with the native
Yaz0 decoder, and `prepare-graphics` creates real pipelines on the active
Vulkan device. Only successful graphics preparation can publish and activate
a release. The result then reports `graphics_prepared: true`, the catalog
digest, program count, renderer/device identity, and `graphics.runtime`.
Resolve `graphics.runtime` (`runtime`) under the same installation directory.
Launch the game with that directory as its working directory to reuse the
prepared `cache/`. Game images are still loaded beside the executable.

Every explicit preparation rechecks the active GPU and cache files, even
when the previous run succeeded. The collector reuses unchanged resource results. Native worker
logs are isolated per task under `logs/<run_id>-graphics/logs/`. Cancellation
leaves the previous published release and complete pipeline cache intact.
Atomic SPIR-V entries already produced remain available to a retry.

Preparation success is not gameplay validation or a claim that every draw
state used by the whole game has been discovered.

Failed scratch directories and old releases are retained for inspection.
The launcher can verify and switch to the previous release without changing
profiles or saves.
Game resources, private keys, generated game code, and these workspace files
must remain outside source commits and redistributable application packages.

## Shader cache identity

The renderer identity includes content hashes of selected renderer
sources, headers and build files, along with compiler details. Because
the hashes cover whole files, even a comment or a formatting change in
one of those inputs can invalidate cached shaders. Changes outside that
set do not change those file hashes. The selected graphics SDK also
contributes to the identity.
Shader compilation caches SPIR-V for individual shaders. The Vulkan
pipeline cache also depends on the device and driver. A warm SPIR-V
cache alone cannot guarantee reuse of driver pipelines.

## Offline graphics preparation

For a manual run, [build the game](building.md#building-the-game) and
`nabbit-yaz0` for the same import. Close the game first. The cache allows
one writer at a time. Use a graphical session with a working Vulkan
device. This mode uses a hidden window and leaves the guest and its saves
alone. These examples use `build/game/cache/`, matching the working
directory in the [launch example](building.md#running-the-game).

### Windows (PowerShell)

```powershell
python -B tools/collect_shaders.py --game "$PWD/build/import" `
  --decoder "$PWD/build/game/nabbit-yaz0.dll" --output "$PWD/build/game/catalog.bin"
if ($LASTEXITCODE) { throw "Shader collection failed" }
Push-Location build/game
try {
  .\nabbit-game.exe --prepare-graphics catalog.bin progress.json | Out-Host
  if ($LASTEXITCODE) { throw "Graphics preparation failed" }
} finally {
  Pop-Location
}
```

### Linux (Bash)

```sh
python3 -B tools/collect_shaders.py --game "$PWD/build/import" \
  --decoder "$PWD/build/game/nabbit-yaz0.so" --output "$PWD/build/game/catalog.bin"
(cd build/game && ./nabbit-game --prepare-graphics catalog.bin progress.json)
```

### Reading the result

The worker translates resource programs, creates baseline graphics and
compute pipelines and queues matching variants learned during play.
Gameplay can still uncover new vertex layouts, attachment formats and
fixed-function state.

The worker updates `progress.json` atomically. It reports program and
pipeline counts, renderer and device identities, and pipeline cache
publication. It also records SPIR-V hits, compilations and the number
of accepted Vulkan cache bytes.

Check the exit code and the final report. Unsupported programs, failed
compilations and failure to save the Vulkan pipeline cache make preparation
fail. Writes of individual SPIR-V files are best effort. If one is missing,
a later run may compile that shader again. A nonempty cache or catalog
alone does not establish success.
