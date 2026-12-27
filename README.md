# Nabbit

Nabbit statically recompiles New Super Mario Bros. U Deluxe for Windows
x64 and Linux x86-64. It translates AArch32 code to C at build time and
runs the result natively with Vulkan graphics. You supply the game and
keys. The repository contains no game executables, console keys or firmware.
The settings header uses a [cropped landscape](src/game/graphics/assets/game_settings_bg.png).

## Playing

Open **Releases** on GitHub. Choose a stable `v` tag or a nightly
prerelease from a successful build of `main`.
Download the standalone executable for your platform and
[verify its SHA-256 digest](docs/launcher.md#downloads).

- **Windows x64** — Double-click `NabbitLauncher-windows-x86_64.exe` or run
  `.\NabbitLauncher-windows-x86_64.exe` in PowerShell from the download directory.
- **Ubuntu 26.04 Desktop x86-64** — Run `chmod +x NabbitLauncher-linux-x86_64`
  and then `./NabbitLauncher-linux-x86_64`. The launcher and game support
  X11 and native Wayland.

1. Select your base XCI or NSP, your own `prod.keys` and an optional update.
   You can also use an existing import.
2. Choose **Prepare / Retry**. The first run downloads verified build tools
   and caches them for reuse. Game preparation and play require Vulkan 1.1
   or later. [Firmware](docs/firmware.md) is optional. Without the original
   MiiModel resources, Mii heads are invisible.
3. Choose **Start Game**. To resume an existing installation, select its
   directory and start directly. Playing an installed game, managing saves
   and rolling back a version work offline without Python.

See the [launcher guide](docs/launcher.md) for updates, recovery and
[offline setup](docs/launcher.md#build-tools-and-offline-use).

For [RecompLauncher](docs/launcher.md#recomplauncher), download the Windows
ZIP or Linux AppImage. **Easy Setup** prepares the game without opening
another launcher window. **Play** starts the installed game.

## Controls and language

Press **Q + E** at the title. Move with **WASD** or the arrow keys,
hold **J** to run, press **K** or **Space** to jump or go back, and
press **L** to confirm. **Enter** opens the game's pause menu. On an
Xbox controller, press **LB + RB** at the title. Use **B** to confirm,
**A** to jump and **X** to run.

Use **F10** or **Start + Back** to open settings, **F11** to toggle
fullscreen, **F12** to take a screenshot and **Pause** to pause or
resume. See [keyboard and mouse controls](docs/settings.md#default-controls)
and [controller mappings](docs/settings.md#xbox-pc-controllers).

The launcher uses Simplified Chinese on Chinese systems and English
elsewhere. Game text follows the system by default. To change it, use
**Game language** in the launcher or **F10 → Language and Tools → Language**
in the game. The [language preference](docs/languages.md) takes effect
on the next launch.

## Player data

| Platform | Default user directory |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Nabbit` |
| Linux | `$XDG_DATA_HOME/Nabbit`, or `$HOME/.local/share/Nabbit` if the variable is unset, empty or relative |

For a standalone installation, `NABBIT_USER_DIR` overrides the whole path.
RecompLauncher keeps its own player data in `recompdata/user` in the
game's library folder.
The launcher and game share `settings.ini`, `save/`, `backups/`, `screenshots/`
and `logs/` there. The launcher initially suggests `installation/` under
this directory. The game retains `logs/nabbit.log` and four previous runs
(`nabbit.log.1` through `.4`, newest first).

You can keep separate progress for up to eight local profiles. Close both
programs before moving player data. See [profiles and saves](docs/saves.md)
for backup and recovery.

## Development

To work on the game, build it directly with CMake or run the preparation
worker. Neither path requires building the launcher first. A downloaded
launcher uses its embedded source snapshot, independently of your checkout.

- [Build Nabbit on Windows and Linux](docs/building.md)
- [Import an XCI or NSP](docs/importing.md)
- [Prepare a local build, warm graphics caches and recover after a failure](docs/preparing.md)
- [Static recompilation and runtime architecture](docs/recompiler.md)
  and [offline module inspection](docs/recompiler.md#offline-module-inspection)
- [Run ROM-free tests and check gameplay](docs/testing.md)
- [Package the launcher and publish stable or nightly releases](docs/releasing.md)
- [Upstream versions, dependencies and licenses](docs/upstreams.md)

> **Packaged source**
> If you opened `source/README.md` in the launcher cache,
> the parent directory contains `launcher.md`, `settings.md`, `saves.md` and
> `THIRD-PARTY.txt` for offline use. Run the launcher with `--version`
> to find the matching source commit in `revision`.
> Links to `docs/` in this README require a full checkout. The `repo`
> field in the packaged [profile](recomplauncher.json) identifies
> the GitHub repository for this build.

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
