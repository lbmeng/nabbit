# Nabbit

A static recompilation project for New Super Mario Bros. U Deluxe on
Windows x64 and Linux x86-64, with Vulkan graphics.

The repository contains no Nintendo game code, console keys or firmware.
The settings header uses a [cropped landscape](src/game/graphics/assets/game_settings_bg.png).
Game code is statically compiled at build time and runs with user-imported
resources. Runtime tests can render the settings without a game import.

> **Packaged source**  If you opened `source/README.md` in a launcher bundle,
> read the top-level `README.md` for setup and launch instructions.
> The same directory contains `settings.md` and `saves.md` for offline use.
> The `docs/` links below are relative to a full checkout. The `repo`
> field in the packaged `repository.json` identifies
> the GitHub repository for this build.
> For the matching source, check out `revision` from `bundle.json`. Older
> bundles identify the commit by the first 12 characters of `version`.

| Component | Current scope |
| --- | --- |
| Offline launcher | Local import, compilation, graphics preparation, version rollback, profiles, backups and diagnostics |
| Native game | `nabbit-game.exe` on Windows, `nabbit-game` on Linux. NVN/Vulkan, SDL audio and gamepads, keyboard/mouse, rumble, local saves |
| Build-time A32 translation | Static main/sdk functions, VFP/NEON; unknown paths fail; no interpreter/JIT |
| Horizon services | Memory, threads, synchronization, IPC, filesystems, required application interfaces; no firmware boot |
| NSO/NPDM inspection | Segments, hashes, architecture, A32 dynamic symbols/relocations, entry hints |
| XCI/NSP import | Base 1.0.0 and update 1.0.2 |
| CTest | ROM-free instruction, format, kernel, input, save, and graphics-adapter tests |

## Playing

Open **Releases** on this project's GitHub page and choose a build.
Stable versions carry a `v` tag. Nightly prereleases follow successful
updates to `main`. Download `Nabbit-windows-x86_64.zip` or
`Nabbit-linux-x86_64.tar.gz` and [check the SHA-256 digest](docs/launcher.md#downloads).
The automatic source archives lack the launcher and its build tools.

Extract the entire launcher package. Run `.\NabbitLauncher.exe` on Windows
or `./NabbitLauncher` on Linux. The Linux package targets Ubuntu 26.04
Desktop x86-64. The launcher and game support X11 and native Wayland.
The game requires Vulkan 1.1 or newer. The launcher uses Simplified
Chinese for Chinese system languages and English for all other languages.
The **Game language** setting only affects the game.

Select your own game and keys, choose **Prepare / Retry**, then choose
**Start Game** to play.
For an existing installation, select or paste its directory under
**Installation Directory**, then choose **Start Game**. The launcher
remembers the directory after it starts the game. The shared C++ launcher
uses SDL3 and Dear ImGui. Starting an installed game, managing saves and
rolling back a release work without Python. Preparation uses the bundled
interpreter and build tools.
See the [launcher guide](docs/launcher.md) for installation and updates.

Game text follows the system language. On either desktop, use
**F10 → Language and Tools → Language** to change it or return to
**System default**. The choice is saved and takes effect the next time
the game starts.
See [game languages](docs/languages.md) for available translations and settings.
Firmware is optional. The executable includes a generated MiiModel fallback with
invisible Mii heads. It contains no firmware models or textures. Imported
MiiModel resources take priority when supplied; see [system resources](docs/firmware.md).
For a source build, run the game executable directly. It reads images
from the adjacent `generated/` directory by default. One positional argument
selects another image directory.

Press `Q` + `E` at the title. Move with WASD or the arrow keys, hold `J` to
run, press `K` or Space to jump or go back, and press `L` to confirm.
Enter opens the game's pause menu. See the
[default controls](docs/settings.md#default-controls) for the other
keys and mouse alternatives.
Press **F11** to toggle borderless fullscreen, **F12** to take a screenshot
and **Pause** to pause or resume.
Window bounds and fullscreen selection are retained across runs.
Open the in-game **Settings** panel with **F10** or **Start + Back** on a
controller. Windows and Linux share the same panel in windowed and
fullscreen modes. Use **Tab** or the shoulder buttons to change sections.
See [in-game settings](docs/settings.md) for controls and device behavior.

The launcher manages up to eight local profiles and their independent saves.
See [profiles and save backups](docs/saves.md) for import, export and recovery.
Xbox PC controllers use Switch button positions by default. Press
LB + RB at the title, move with the left stick or D-pad, use A to jump/back,
B to confirm, X to run, and Menu to pause. Controllers can be connected
before or after launch and join stable slots for up to four local players.
Use Settings to reassign devices. See [controller options](docs/settings.md#xbox-pc-controllers)
for label-based mapping and device selection.

## Player data

| Platform | Default user directory |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Nabbit` |
| Linux | `$XDG_DATA_HOME/Nabbit`, or `$HOME/.local/share/Nabbit` if the variable is unset, empty or relative |

An explicit `NABBIT_USER_DIR` overrides the whole path on both platforms.
The launcher and game share `settings.ini`, `save/`, `backups/`, `screenshots/`
and `logs/` there. The launcher initially suggests `installation/` under
this directory. The game retains `logs/nabbit.log` and four previous runs
(`nabbit.log.1` through `.4`, newest first).

Earlier directories are not read or migrated automatically. Close both
programs before copying existing data or point `NABBIT_USER_DIR` at it.

## Development

- [Publishing stable and nightly launcher builds](docs/releasing.md)
- [Windows and Linux builds and cross-compilation](docs/building.md)
- [Preparing, updating, and rolling back a local build](docs/preparing.md)
- [Local game preparation and recovery](docs/preparing.md)
- [Static recompilation and runtime architecture](docs/recompiler.md)
- [Optional firmware resources and the built-in fallback](docs/firmware.md)
- [Testing and gameplay regression](docs/testing.md)
- [Offline module inspection](docs/recompiler.md#offline-module-inspection)
- [XCI/NSP import commands and supported inputs](docs/importing.md)
- [Pinned upstream references and licenses](docs/upstreams.md)

Original Nabbit code is MIT-licensed. Vendored code retains its own licenses.
The project license does not grant rights to game code or assets.

## Credits

Thanks to the contributors to these projects.

- [MHGURecomp](https://github.com/morerokk/MHGURecomp) supplies the AArch32/VFP/NEON
  generator, Horizon kernel and IPC, NVN/Maxwell/Vulkan, audio runtime,
  and SDL gamepad input and rumble,
  under the MIT license. Pinned sources live in `third_party/mhgu/`.
  Runtime adaptations live there and in `src/game/`.
- [Dear ImGui](https://github.com/ocornut/imgui) supplies the launcher and settings
  UI with SDL3 and Vulkan backends under the MIT license. The embedded [Noto Sans CJK
  subsets](third_party/noto/README.md) use the SIL Open Font License 1.1.
- [JSON for Modern C++](https://github.com/nlohmann/json) and
  [miniz](https://github.com/richgel999/miniz) handle launcher metadata
  and ZIP archives. The source tree contains their MIT licenses.
- The public-domain [Xbox controller photographs](third_party/controllers/NOTICE.txt)
  by Evan-Amos illustrate the corresponding hardware families.
- [Ryujinx](third_party/ryujinx/README.md) is the source of the
  MIT-licensed adaptations for the audio Delay effect, Mii generation,
  applet storage and controller support.
- [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator)
  provides Vulkan memory allocation under the MIT license. Its source and separate
  license are retained with the pinned runtime.
- [libpietendo](https://github.com/jakcron/libpietendo) and
  [NSTool](https://github.com/jakcron/nstool) handle local content import under
  the MIT license. Pinned libpietendo sources live in `third_party/libpietendo/`.
  The empty BKTR table fix directly updates the C++ implementation.
- [SDL](https://github.com/libsdl-org/SDL),
  [shaderc](https://github.com/google/shaderc),
  [glslang](https://github.com/KhronosGroup/glslang),
  [SPIRV-Tools](https://github.com/KhronosGroup/SPIRV-Tools), and
  [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) provide
  windowing, audio and graphics dependencies. Each retains its license.
  The [build files](cmake/) pin versions and archive digests.

The MHGURecomp, libpietendo, Dear ImGui, JSON and miniz directories contain
`UPSTREAM.json` files recording revisions, archive and file hashes, and any
source normalization. Subsequent adaptations have separate commits.
