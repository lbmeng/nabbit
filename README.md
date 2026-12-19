# Nabbit

A static recompilation project for New Super Mario Bros. U Deluxe on Windows x64 and Vulkan.

The repository contains no Nintendo game code, assets, console keys, or
firmware. Automated tests use synthetic data. Game code is statically
compiled at build time and runs with user-imported resources.

> **Packaged source**  If you opened `source/README.md` in a launcher bundle,
> read the top-level `README.md` for setup and launch instructions.
> The same directory contains `settings.md` and `saves.md` for offline use.
> The `docs/` links below are relative to a full checkout. The `repo`
> field in the packaged `repository.json` identifies
> the GitHub repository for this build.
> For the matching release, check out the commit identified by the first
> 12 characters of `version` in `bundle.json`.

| Component | Current scope |
| --- | --- |
| Windows game runner | `nabbit-game.exe`: NVN/Vulkan, SDL audio, keyboard/mouse and Xbox PC gamepad input, rumble, local saves |
| Build-time A32 translation | Static main/sdk functions, VFP/NEON; unknown paths fail; no interpreter/JIT |
| Horizon services | Memory, threads, synchronization, IPC, filesystems, required application interfaces; no firmware boot |
| NSO/NPDM inspection | Segments, hashes, architecture, A32 dynamic symbols/relocations, entry hints |
| XCI/NSP import | Base 1.0.0 and update 1.0.2 imported; the update lacks equivalent gameplay validation |
| CTest | ROM-free instruction, format, kernel, input, save, and graphics-adapter tests |

Use the [launcher guide](docs/launcher.md) for an offline package.
For a source build, launch the game executable directly.
Game text follows the Windows display language. Use
**F10 → Language and Tools → Language** to choose a language for the
next launch or restore **System default**.
See [game languages](docs/languages.md) for available translations and settings.
Firmware is optional: the EXE includes a generated MiiModel fallback with
invisible Mii heads. It contains no firmware models or textures. Imported
MiiModel resources take priority when supplied; see [system resources](docs/firmware.md).
It reads images from adjacent `generated/` by default; one positional argument
selects another image directory.

Press `Q` + `E` at the title. Move with WASD or the arrow keys, hold `J` to
run, press `K` or Space to jump or go back, and press `L` to confirm.
Enter opens the game's pause menu. See the
[default controls](docs/settings.md#default-controls) for the other
keys and mouse alternatives.
Press **F11** to toggle borderless fullscreen on the current display.
Window bounds and fullscreen selection are retained across runs.
Open the in-game **Settings** panel with **F10** or **Start + Back** on a
controller. Use **Tab** or the shoulder buttons to change sections.
See [in-game settings](docs/settings.md) for controls and device behavior.
Xbox PC controllers use Switch button positions by default. Press
LB + RB at the title, move with the left stick or D-pad, use A to jump/back,
B to confirm, X to run, and Menu to pause. Controllers can be connected
before or after launch and join stable slots for up to four local players.
Use Settings to reassign devices. See [controller options](docs/settings.md#xbox-pc-controllers)
for label-based mapping and device selection.

The Windows game uses the GUI subsystem and opens no console window.
It writes diagnostics to `%LOCALAPPDATA%/Nabbit/logs/nabbit.log`.
Each launch rotates the previous logs, keeping the current run plus four
previous runs (`nabbit.log.1` through `.4`, newest first). With
`NABBIT_USER_DIR` set, logs go in its `logs/` subdirectory instead.

The default Windows data directory is `%LOCALAPPDATA%/Nabbit`.
Earlier directories are not migrated automatically. Set `NABBIT_USER_DIR`
to use an existing data directory or copy the files with the game closed.

- [Windows and Linux builds and cross-compilation](docs/building.md)
- [Packaging the offline launcher](docs/releasing.md)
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
- [Dear ImGui](https://github.com/ocornut/imgui) supplies the settings UI
  and Vulkan renderer under the MIT license. The embedded [Noto Sans CJK
  subsets](third_party/noto/README.md) use the SIL Open Font License 1.1.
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

The MHGURecomp, libpietendo and Dear ImGui source directories contain
`UPSTREAM.json` files recording revisions, archive and file hashes, and any
source normalization. Subsequent adaptations have separate commits.
