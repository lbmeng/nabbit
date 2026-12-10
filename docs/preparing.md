# Preparing a local game build

Run `tools/prepare_game.py` from a checkout to build and verify a local
installation. The worker imports a package or uses an existing import,
compiles the game and publishes an isolated release.

## Direct worker requests

Use the [development environment](building.md#prerequisites). Save one
of these examples as `build/request.json`. Replace the example values
with absolute paths to your own import and executables.

### Windows (PowerShell)

```json
{
  "schema": 1,
  "game": "E:/Nabbit/build/import",
  "cmake": "E:/Tools/cmake/bin/cmake.exe",
  "ninja": "E:/Tools/ninja/ninja.exe",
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

### Inputs and workspace

Use a separate workspace, outside the imported game and source inputs.
For a package import, replace `game` with `source`, `keys`, and `nstool`.
Add `update` for an update package. These fields take absolute file paths.
The existing import backend checks the title, content hashes, package
matching, and NSTool version. Keys remain local and are not copied into
the release or printed by the worker.

`graphics_deps` can select an existing graphics dependency build directory.
Do not build it concurrently from another workspace. `vulkan_headers` can
select an existing include directory containing `vulkan/vulkan.h`.
Without these options, CMake obtains the pinned graphics sources and headers.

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

Do not parse partial lines while following a live output file. Command output
is data inside the JSON `text` string and can contain embedded newlines.

To cancel, atomically write `cancel.json` in the workspace with the active
run identifier.

```json
{"run_id":"the identifier from the active task event"}
```

Cancellation stops the command's Windows job, including its descendants.
The worker returns 130. A request for an old run does not cancel a later
retry. Closing or killing a worker also releases its process and workspace
locks. The next run retries unfinished stages.

## Results and recovery

`prepare.json` journals stage inputs and results. Completed stages are reused
only when their input fingerprints match and their outputs still validate.
Compiler scratch files live under `builds/`, imports under `imports/`, and
published runtime files under `releases/`. A release contains the EXE,
generated module/resource images, and dependency licenses; generated C files
remain in the build directory.

The `directory` field in each release pointer is relative to the installation
directory (`releases/<id>`). Move the whole installation together, including
the previous release. Select its new location before launching it again.

`current-build.json` changes only after a release has been copied and checked.
The previous pointer is retained in `previous-build.json` when activation
changes it. A failed import, compilation, or publication does not replace
the current release. Corrupt build outputs trigger regeneration, and corrupt
published files are replaced through a new release directory. Malformed or
unknown journal schemas fail explicitly rather than overwriting the journal.

The current result reports `graphics_prepared: false`: it describes a built
EXE and its resources, not completed Shader/pipeline warm-up or gameplay
validation. The launcher must check the future graphics-preparation result
before reporting its full first-run flow complete.

Failed scratch directories and old releases are retained for inspection.
Automatic retention and recovery controls will be added with the launcher.
Game resources, private keys, generated game code, and these workspace files
must remain outside source commits and redistributable application packages.

## Shader cache identity

The renderer identity includes content hashes of selected renderer
sources, headers and build files, along with compiler details. Because
the hashes cover whole files, even a comment or a formatting change in
one of those inputs can invalidate cached shaders. Changes outside that
set do not change those file hashes.
