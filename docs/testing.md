# Testing Nabbit

Check the tools and host runtime with synthetic inputs first. Compile the
game and record gameplay results separately with your own resources.

## Automated checks

Use the [build guide](building.md#rom-free-builds) to configure and build
a test tree. List its registered tests with `ctest -N`. The list depends
on the target, options and available dependencies.

```sh
ctest --test-dir build/tools -N
ctest --test-dir build/runtime -N
ctest --test-dir build/game -N
```

Run only the commands for directories you configured. Enabling
`NABBIT_NSTOOL_EXECUTABLE` adds real-backend tests using synthetic inputs.
Missing dependencies or extraction errors fail those tests.
The [separate NSTool build](building.md#building-the-import-backend)
tests the empty BKTR table with no retail inputs.

### Coverage by feature

| Area | What the automated tests check |
| --- | --- |
| Module inspection and import | NSO, NPDM and ELF32 metadata, relocations, container bounds, CNMT selection, NSTool arguments, encrypted fixtures and interrupted imports |
| CPU and host | ARM helpers, instruction discovery, guest memory and write tracking, kernel calls, IPC, host calls and service lifetimes |
| Storage and settings | RomFS, MiiModel fallback and optional imports, language masks, profiles, save transactions, backup archives and log rotation |
| Preparation | Child process cleanup, resumable stages, input inventories, Yaz0, resource archives, shader catalogs, SDK checks and rollback |
| Graphics | NVN ABI, command storage, texture and sampler lifetime, shader translation, cache identity, storage buffers, presentation, pause and settings rendering |
| Input and audio | Default controls, virtual pads, independent input tracks, vibration, audio decoding and the Delay effect |
| Launcher | UI languages, controller actions, process lifetime, configuration exports, diagnostic archives and packaged startup |
| Distribution | Repository and desktop IDs, download checks, cache repair, release metadata, draft recovery and nightly retention |

### Continuous integration

The [Linux job](../.github/workflows/build.yml) checks source
[formatting and lint](building.md#source-style-checks) separately from CTest.
It covers both platforms' code. The style step trusts only the mounted
checkout for its Git commands. A probe simulates a different owner and
requires Git to find tracked C and Python files before running the
formatters.

[GitHub Actions](../.github/workflows/build.yml) runs two jobs per platform.
The Debug jobs test formats and imports with the official NSTool, host
services, the native launcher and the ImGui profile dialog.
The launcher tests check Windows display language selection, Linux locale
precedence, English fallback and matching message placeholders. They also
exercise progress updates and small windows in both English and Simplified
Chinese, including when the game language differs from the launcher.
The Release jobs build our patched NSTool, run its empty-BKTR regression,
compare the generated NEON code with Unicorn and require the offscreen
Vulkan tests. Windows builds the Vulkan loader and registers Lavapipe
only for the test run. Linux uses Mesa with a virtual display. These
software drivers exercise render paths without testing physical GPUs.

Both runtime jobs also run a standalone
[AddressSanitizer probe](building.md#addresssanitizer-builds) before the
runtime build. Each failed job retains CTest logs for seven days. The
[JUnit checks](#required-gpu-probes) require the appropriate platform
memory result in both jobs and every GPU result in the runtime job.

## Required GPU probes

Start with a configured [runtime build](building.md#runtime-checks) on a
machine with a Vulkan 1.1 loader and a usable driver. Enabling
`NABBIT_REQUIRE_GPU_TESTS` makes a missing loader a configuration error,
and an unusable device or unsupported numeric probe a test failure.
Run the full suite, then check its JUnit report. All required tests
must run, pass and print each expected result line.

### Windows (PowerShell)

```powershell
cmake -S . -B build/runtime "-DNABBIT_REQUIRE_GPU_TESTS=ON"
if ($LASTEXITCODE) { throw "Cannot require GPU probes" }
cmake --build build/runtime --parallel 4
if ($LASTEXITCODE) { throw "Runtime build failed" }
ctest --test-dir build/runtime --no-tests=error --output-on-failure `
  --parallel 4 --output-junit Testing/Temporary/results.xml
if ($LASTEXITCODE) { throw "Runtime tests failed" }
python -B tests/check_probes.py build/runtime/Testing/Temporary/results.xml `
  game-windows-memory game-shader-gpu game-settings-gpu
```

### Linux (Bash)

```sh
cmake -S . -B build/runtime -DNABBIT_REQUIRE_GPU_TESTS=ON
cmake --build build/runtime --parallel 4
SDL_VIDEO_DRIVER=x11 xvfb-run -a ctest --test-dir build/runtime \
  --no-tests=error --output-on-failure --parallel 4 \
  --output-junit Testing/Temporary/results.xml
python3 -B tests/check_probes.py build/runtime/Testing/Temporary/results.xml \
  game-linux-memory game-shader-gpu game-settings-gpu
```

### Memory checks

For a [basic build](building.md#format-and-import-checks), add
`--output-junit Testing/Temporary/results.xml` to the `build/tools` CTest
command and check just the platform's memory test.

```powershell
python -B tests/check_probes.py build/tools/Testing/Temporary/results.xml game-windows-memory
```

```sh
python3 -B tests/check_probes.py build/tools/Testing/Temporary/results.xml game-linux-memory
```
Windows checks GetWriteWatch and page protections. Linux always checks
untracked writes and reports whether the kernel also supports
`PAGEMAP_SCAN`.

## AddressSanitizer probes

Run the [standalone probe](building.md#addresssanitizer-builds). It
executes instrumented code and checks poisoned stack redzones. On
Windows also check all three staged runtime DLLs.

```powershell
foreach ($dll in 'libclang_rt.asan_dynamic-x86_64.dll', 'libc++.dll', 'libunwind.dll') {
  if (!(Test-Path -LiteralPath "build/asan/$dll" -PathType Leaf)) {
    throw "Missing ASan runtime dependency $dll"
  }
}
```
On Linux the probe also checks that the native entry point leaves ASan's
signal handlers installed.

## NEON differential tests

This separate check assembles handwritten instructions, compiles generated
C into a Windows DLL or Linux shared object and compares the full vector
register file against Unicorn ARM execution. It covers D/Q registers,
overlapping operands, high registers, floating-point boundaries, zero
comparisons, VABS/VNEG and four-register table lookups. Use the
[development environment](building.md#prerequisites). No game input is needed.

### Windows (PowerShell)

```powershell
python -m pip install unicorn==2.1.4
python -B tests/test_recompiler_neon.py --backend third_party/mhgu `
  --clang "$env:LLVM_MINGW_ROOT/bin/clang.exe" `
  --objcopy "$env:LLVM_MINGW_ROOT/bin/llvm-objcopy.exe"
```

### Linux (Bash)

```sh
python3 -m pip install unicorn==2.1.4
python3 -B tests/test_recompiler_neon.py --backend third_party/mhgu \
  --clang clang-21 --objcopy llvm-objcopy-21
```

## Launcher packages

`launcher-bootstrap` checks window startup and direct play without
Python. The package tests exercise the finished downloads separately.

Before packaging, CI checks the launcher's native dependencies. Windows
checks PE imports against system libraries and API sets with `llvm-readobj`.
Linux uses `readelf` to reject dynamic SDL3 and libcrypto dependencies.

Both Release jobs run [the single-file test](../tests/test_single_launcher.py)
on the executable that will be published. It uses paths containing spaces
and Chinese characters, removes development tools from PATH and opens the
window before the cache exists. It verifies the embedded source, licenses
and patched NSTool, downloads the pinned dependencies and builds a private
toolchain. Offline checks repair a damaged source file, rebuild native
targets and exercise the preparation worker with a synthetic failure.
The test clears the cache, starts an installed fixture in standalone and
managed modes, and checks that missing offline inputs fail without
installing tools.

Use a [freshly packaged file](releasing.md#local-packaging) for local tests.
To run offline, append `--import-cache` and the path to a complete
[downloads directory](launcher.md#build-tools-and-offline-use).

```powershell
python -B tests/test_single_launcher.py build/dist/NabbitLauncher-windows-x86_64.exe
```

```sh
xvfb-run -a python3 -B tests/test_single_launcher.py build/dist/NabbitLauncher-linux-x86_64
```

`launcher-headless` runs the manifest arguments against a synthetic worker
and checks package and folder inputs, cancellation, failure and a moved
installation. `launcher-preparation` covers cancellation at completion
and checks that damaged output still fails verification. If the test
volume has less than 16 or 24 GiB free, the test driver supplies the
required capacity to the same preparation code. The launcher itself
always checks the disk. The tests exercise insufficient space separately.

`launcher-cache-upgrade` tests offline reuse of an older index, interrupted
setup and rejection of damaged tools. `launcher-release` checks startup
and rollback after moving both older absolute records and new relative
ones.

Each runtime job also runs [the integration package test](../tests/test_recomplauncher.py).
It unpacks the ZIP or AppImage into a path with spaces and non-ASCII
characters, checks the executable against the standalone download and
launches a synthetic game with the manifest's arguments. Linux validates
the manifest against the pinned SDK schema. See the
[wrapper test commands](releasing.md#recomplauncher-packages).
For a client check, follow
[local RecompLauncher setup](launcher.md#recomplauncher) and test
preparation, cancellation, retry, offline play and a library move with
your own inputs.

The [publishing job](releasing.md) waits for all four checks. On both
platforms `launcher-publication` simulates GitHub responses to test the
daily check for new commits, tag validation, conflicting builds, failed
uploads, retries and nightly retention. It needs no network access or
release credentials.

The [directory bundle test](releasing.md#offline-directory-bundles) remains
available for local builds with preinstalled tools.

## Game build checks

Configure [the game](building.md#building-the-game) with `NABBIT_GAME_DIR`
on Windows or Linux. Build all targets to include the test programs.
Run the following commands from the checkout.

```sh
cmake --build build/game --parallel 8
ctest --test-dir build/game --no-tests=error --output-on-failure --parallel 4
```

### Languages and settings

`game-language-metadata` checks synthetic NACP language masks independently of
title strings. `game-languages` checks locale tags, Chinese scripts, regional
fallbacks and application-language bit order. `game-kernel` checks matching
eight-byte system and applet language responses for all 16 application slots.
It also exercises default and random Mii records, bounded applet storage,
incoming IPC objects and controller support with insufficient, excessive or
noncontiguous player assignments, completion events and cancellation.

`game-language-setting` checks persistence across processes, Unicode paths,
invalid preferences and preservation after a failed replacement.
`game-settings-ui` drives the shared ImGui panel with keyboard, mouse
and virtual controller input. It checks rebinding and restoring each
slot, reserved shortcuts, slider hit testing, player prompts
and language changes on the next initialization.

When the Vulkan loader is available, `game-settings-gpu` renders the panel
offscreen with SDL's dummy video driver. It checks all sections, binding
capture, player assignment and dismissal at sizes from 320×240 to 1920×1080.
For each view it compares the interior pixels with a blend of 70% reference
panel and 30% known background. Synthetic views exercise both
controller photographs, including clicks on the physical controls and
their side labels. The input test checks that a virtual device advertising
Microsoft IDs still gets the generic diagram. Attach real hardware to
check the IDs reported by a specific driver.

Local builds skip this test when no usable Vulkan 1.1 device is available.
[Required probes](#required-gpu-probes) also
check sample-rate shading, unformatted storage image writes, 64-bit
shader integers and writes from both graphics stages.

To inspect the rendered PNGs, create an empty output directory in the
runtime build and pass it to the wrapper.

```powershell
$previews = New-Item -ItemType Directory -Path "build/runtime/previews-$([guid]::NewGuid())"
python -B tests/run_settings_ui_test.py build/runtime/nabbit-settings-gpu-tests.exe $previews.FullName
```

```sh
previews=$(mktemp -d "$PWD/build/runtime/previews-XXXXXXXX") &&
  python3 -B tests/run_settings_ui_test.py build/runtime/nabbit-settings-gpu-tests "$previews"
```

The wrapper runs each fixture in a temporary user directory and checks
that Dear ImGui leaves no `imgui.ini`. Normal F12 screenshots contain the
game image alone.

### Graphics and runtime

`game-fragment-termination` checks explicit discard termination in a
handwritten SPIR-V module, extension placement, repeated lowering,
unchanged non-discard code, and rejection of malformed instructions.
GPU timing and visual correctness require a separate Vulkan gameplay check.
`game-shader-wait` checks that pending shader jobs survive delayed workers
and unrelated notifications, and that success or failure wakes all consumers.
`game-jump-tables` covers A32 switch discovery across scheduled NEON operations
without overlooking real writes to a branch's base or target registers.

`game-run-logging` starts separate native processes to check five-run
retention, stdout/stderr and native handle output, Unicode paths, default
and overridden user directories, GUI startup without standard handles,
concurrent-writer rejection, abrupt termination, and rotation failures.
It uses isolated directories and does not alter the player's logs.
`game-gui-startup` checks the actual game's Windows GUI subsystem or Linux
ELF header, `--help` startup, arguments containing spaces and logging of
early image failures. The Windows startup check uses a detached process.
The GUI startup test requires the game build. Neither test needs retail
images at execution time.

### Keyboard and controllers

`game-sdl-gamepad` attaches virtual Xbox-style controllers through SDL3 and
tests startup enumeration, hotplug, active-device switching, positional and
label mappings, triggers, both sticks, keyboard/mouse merging, focus loss,
and disconnect release. Virtual rumble callbacks check motor strengths,
change limiting, renewal, immediate stop, switching, and shutdown. These
fixtures restrict device selection to their virtual pads and do not send
rumble to physical controllers. `game-kernel` covers single and batched HID
vibration requests, amplitude clamping, per-hand mixing, malformed payloads,
permission changes, and deactivation.

Physical USB/Bluetooth transport, wireless report timing, and in-game feel
require separate hardware checks. For an Xbox PC controller, verify the
default B-to-confirm/A-to-jump mapping, diagonals with run/jump held, both
triggers, pausing, hotplug during play, and rumble during an effect. Switch
focus away during a held input/effect and check that both stop. Record the
controller model, connection type, mapping option, and observed behavior.

`game-default-controls` checks the keyboard and mouse bindings individually
and together. It exercises both directions of a running jump, stick tilt,
opposing directions and focus loss. It also reloads saved bindings and
verifies that a full reset restores the defaults.

For a keyboard-only check, press **Q + E** at the title, confirm with
**L**, go back with **K**, then hold **J** and jump with **K** while
moving left and right.

For two to four players, follow the
[local multiplayer checks](settings.md#testing-local-multiplayer).

## Cold and warm pipeline tests

Quit the game. Use the same imported resources and decoder as in
[offline graphics preparation](preparing.md#offline-graphics-preparation).
This integration test needs a display and Vulkan device. It exercises
a temporary cache without touching an installation's prepared cache.

### Windows (PowerShell)

```powershell
python -B tools/collect_shaders.py --game "$PWD/build/import" `
  --decoder "$PWD/build/game/nabbit-yaz0.dll" --output "$PWD/build/catalog.bin"
cmake -S . -B build/game "-DNABBIT_TEST_SHADER_CATALOG=$PWD/build/catalog.bin"
cmake --build build/game --parallel 8
ctest --test-dir build/game --no-tests=error --output-on-failure -R '^game-graphics-preparation$'
```

### Linux (Bash)

```sh
python3 -B tools/collect_shaders.py --game "$PWD/build/import" \
  --decoder "$PWD/build/game/nabbit-yaz0.so" --output "$PWD/build/catalog.bin"
cmake -S . -B build/game "-DNABBIT_TEST_SHADER_CATALOG=$PWD/build/catalog.bin"
cmake --build build/game --parallel 8
ctest --test-dir build/game --no-tests=error --output-on-failure -R '^game-graphics-preparation$'
```

## Input replay

Set `NABBIT_INPUT_REPLAY` to an absolute path to a local text file.
Each line contains `start_frame duration button_mask [player]`. The
optional player number is 1 through 4 and defaults to 1. For example,

```text
0 1 0 1
600 20 0x1 2
955 15 0x1 2
```

The first line keeps player 1 connected but idle. When player 2 presses
A at frame 600, the game should swap Npad IDs 0 and 1 and open mode
selection. Pressing A again on the same controller at frame 955 should
open the player count screen.

Button masks include `0x1` for A, `0xc0` for L + R and `0x4000` for right.
Blank lines and `#` comments are allowed. The file can contain up to
4,096 spans. Spans for each player must be ordered and cannot overlap
each other. Different players can act at the same time.

Players named in the file stay connected throughout the run. An empty
file keeps player 1 connected. Buttons are released outside their spans.
Replay replaces live input regardless of focus and suppresses rumble.
It cannot test hotplug or physical controllers. Unset the variable to
restore live input.

Use `NABBIT_TRACE_INPUT=1` to log HID connections, Npad swaps and button changes.
Frame numbers do not make guest scheduling or simulation deterministic.

## Gameplay regression

Build both revisions with the same toolchain and the same imported base
game 1.0.0. Keep the same MiiModel resource choice in each image directory
(both imported, or both using the built-in fallback).
For firmware-free checks, use an image directory containing only `main.bin`,
`sdk.bin`, and `romfs.bin`. Omit `system/` entirely. Confirm the built-in
MiiModel fallback message in the runtime log. Check fresh-profile startup
and a copied save through menus, world map, and movement/jumping in a level.
This does not validate Mii appearance. The fallback has invisible heads.

Keep separate copies of the same initial save snapshot and select each with
`NABBIT_USER_DIR`. A save directory cannot be opened by two processes at once.
Keep executables, game images, keys, saves, raw frame captures and logs out of Git.
For each screenshot used as evidence, record the game version, scene and
limits of the check.

For interactive checks, unset `NABBIT_INPUT_REPLAY` so live input is active.
Start `nabbit-game.exe` or `nabbit-game` without arguments from a different working directory
to verify adjacent-image discovery. Check the following milestones.

1. Title text, save slots, player count, character selection, and world map
2. Entry into Acorn Plains-1, movement, jumping, coins, and enemy collisions
3. Question blocks changing into visible brown used blocks after being hit
4. Death, return to the map, and re-entry into a level
5. Completion of the first level and progression into the second
6. Acorn Plains castle movement, heat distortion, and frame pacing

See the [default controls](settings.md#default-controls). Record the tested commit,
executable SHA-256, game version, relevant settings, and observed progress. State
whether evidence comes from automated capture or a person playing.

Frame-based replay can help reproduce inputs, but it does not freeze guest
thread scheduling or simulation timing. Compare functional milestones and
rendered content rather than requiring every animation pixel to match.
Wait for pending compilation to finish before comparing frame pacing.
See [input replay](#input-replay) for the file format.

## Window lifecycle regression

Use an isolated user directory and inspect `logs/nabbit.log`, which captures
standard output and errors. Confirm that each minimize action actually
hides the window. Test both normal and maximized windows.

1. Start with a visible window and record the acquire-error count
2. Minimize for at least 10 seconds and check for new acquire errors
3. Restore for at least 5 seconds and confirm new frames render correctly
4. Maximize, then repeat minimization and restoration

Count all `[vk] acquire failed:` messages as well as error `-1000001004`
(`VK_ERROR_OUT_OF_DATE_KHR`). Unavailable surfaces should defer presentation.
Restoration must resume it. Do not accept quiet logs alone as a passing
result. Frame counters can advance while presentation is skipped, so use
new captures or visible animation to verify recovery. This behavior does
not pause the guest simulation. Keep the same MiiModel resource choice when
comparing builds, and check firmware-free startup separately.

## Compatibility boundaries

Windows checks on base 1.0.0 covered the title, menus, character selection,
save commits, intro and map scenes, movement, jumping, coins, collisions
and returning to the map after a death in Acorn Plains-1. Further checks
covered used question blocks and progression into Acorn Plains-2.
The player reached the Acorn Plains castle and confirmed smooth gameplay
and correct graphics after the fragment-termination fix. That check did
not establish castle completion or equivalent 1.0.2 gameplay on Windows.
Other Windows sessions exercised local multiplayer, save recovery, audio
and world map performance. The full performance measurements used a GTX 1080.

On Linux, checks covered preparation, rollback, save recovery and the
first course on both 1.0.0 and 1.0.2. Base 1.0.0 resumed a quick save at
Acorn Plains-2 in a new process and entered the underground area. The
update continued from a copy of that save, cleared Acorn Plains-2
and resumed at the tower. Separate checks covered Luigi U and Mii
Challenges. A castle rendering check used a temporary course substitution.

A later 1.0.2 run cleared Acorn Plains-3, Acorn Plains-5 and the castle.
After restarting, the regular castle save restored the character, lives,
collected Star Coin and unlocked route. The player entered Layer-Cake
Desert-1. The [language checks](languages.md#validation-status) reached
the mode selection menu in 15 languages on both platforms.

Linux Coin Battle checks used input replay for two and four players.
Rumble and reconnection with multiple physical controllers still need
testing on Linux.

GPU storage-buffer writeback and the audio mixer's Delay effect have
dedicated tests. Separate tests cover default and random Mii generation,
controller support and Challenge mode jump table discovery. These
checks do not establish full Mario or Luigi U campaign completion or
coverage across different GPUs.
Use `NABBIT_USER_DIR` to retest an installation in isolation. See the
[platform defaults](../README.md#player-data).
