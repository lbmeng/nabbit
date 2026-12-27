# Upstream references

The initial source review took place on 2026-12-01 and the gamepad
adapter review on 2026-12-03.
MiiModel fallback format reviewed 2026-12-03 against
[nxnative `hle_mii.c`](https://git.dukantic.fr/dukantic/nxnative_patch/src/commit/1d4b8e82bcbae79fe10164d210779a4060b61605/dm/host/hle_mii.c)
at `1d4b8e82bcbae79fe10164d210779a4060b61605`. Nabbit independently generates
the six file layouts with empty textures and zero-area geometry. The
generator uses no upstream code or Nintendo resource bytes.

## Code and format references

The tree includes MHGURecomp's generator, kernel, IPC, NVN/Vulkan and
audio sources with local adaptations. Nabbit retains the upstream licenses.
The other projects in the table are interface or format references.
A revision identifies the source reviewed for each project. Its gameplay
results do not establish compatibility here.

| Source | Pinned revision | Reference area | Main license |
| --- | --- | --- | --- |
| [MHGURecomp](https://github.com/morerokk/MHGURecomp) | `f46132735ffa5d81fd682e2259d3d55672838336` | AArch32, ELF32, SVC32, NVN/Vulkan, SDL gamepad/rumble | MIT |
| [LASRecomp](https://github.com/peiikai/LASRecomp) | `768503946a9877144ca0e3897f52945a5e68fb67` | NVN/Maxwell, Metal, possible Apple platforms | MIT; third-party components have separate licenses |
| [nsmbu-recomp](https://github.com/nsmbu-recomp/nsmbu-recomp) | `64850da83221c342fa0f2c060394c8cfde5451da` | Wii U game structure, resources, and debugging | MPL-2.0 |
| [codedx](https://github.com/RicBent/codedx) | `fa8db7f517b77d6bd39d85f33a70aba9986069c0` | Deluxe AArch32 ABI, actors, and symbols | GPL-3.0 |
| [Native-NX](https://github.com/Doctordefector/Native-NX) | `97dcc30a6a2fcdc5ae33803c091a088869d6a62f` | Pikmin 3 A32 bring-up | Check each directory and source separately |

MHGU's `tools/gen.py` contains title-specific address patches and cannot be
used unchanged for another game. Its ARM translator does not support Thumb.
Code mods may enter an interpreter or JIT. Upstream playability reports do
not establish compatibility with NSMBU Deluxe.

The gamepad adapter in `src/game/graphics/gamepad.c` reuses the same pinned
revision's [runtime/host_input.c](https://github.com/morerokk/MHGURecomp/blob/f46132735ffa5d81fd682e2259d3d55672838336/runtime/host_input.c):
startup enumeration, hotplug, device filtering and switching, Switch-position
and label mappings, axes/triggers, and rumble output limiting. Its
`MHGU_PAD` and `MHGU_PAD_POSITIONAL` options use the `NABBIT_` prefix here.
MHGU-specific menus, camera actions, plugins, and Android haptics are outside
this adapter's scope. The copyright notice is retained in the C source.
`third_party/mhgu/LICENSE` provides the MIT license and is copied beside the
game executable on both platforms.

`src/game/input.c` adapts the amplitude mixing and atomic rumble handoff from
[runtime/services/misc.c](https://github.com/morerokk/MHGURecomp/blob/f46132735ffa5d81fd682e2259d3d55672838336/runtime/services/misc.c)
and [runtime/hle/input.c](https://github.com/morerokk/MHGURecomp/blob/f46132735ffa5d81fd682e2259d3d55672838336/runtime/hle/input.c).
Nabbit keeps the SDK's HID path and handles single/batch updates, per-device
state, vibration permission, and deactivation in its service implementation.
The original import manifest describes the vendored files before the
local adaptations.

## Graphics build dependencies

The Windows graphics build downloads source archives and checks their
SHA-256 digests. [GraphicsDependencies.cmake](../cmake/GraphicsDependencies.cmake)
pins shaderc v2026.4, glslang 16.6.0, SPIRV-Tools and
SPIRV-Headers. Both SPIR-V projects use `vulkan-sdk-1.4.363.0`.
[SDLSource.cmake](../cmake/SDLSource.cmake) pins SDL3 3.4.18 and is
shared with the launcher. The [graphics build](../cmake/graphics/CMakeLists.txt) collects the
licenses alongside the build outputs.

For Windows, [VulkanHeaders.cmake](../cmake/VulkanHeaders.cmake) can
fetch Khronos Vulkan-Headers `v1.3.290` at revision
`b379292b2ab6df5771ba9870d53cf8b2c9295daf`. The headers supply API
declarations under their `LICENSE.md`. Execution uses the host driver.

Native Linux builds can use the distribution's SDL3, shaderc and Vulkan
development packages. See [the build requirements](building.md#prerequisites)
for the libraries and headers used on Ubuntu. The Linux single-file
launcher instead links the pinned SDL3 build statically.

## Ryujinx adaptations

The game adapts the audio Delay effect and both default and random Mii generation.
The applet storage and controller support code also draw on Ryujinx.
The [source notes](../third_party/ryujinx/README.md) identify the upstream
revision and the files used. The game ships the
[MIT license](../third_party/ryujinx/LICENSE.txt) as `licenses/Ryujinx.txt`.

## Launcher and settings panel

The runtime builds the [Dear ImGui 1.92.8](https://github.com/ocornut/imgui/tree/8936b58fe26e8c3da834b8f60b06511d537b4c63)
core and Vulkan backend from [local sources](../third_party/imgui/UPSTREAM.json).
The native launcher also uses the vendored SDL3 backends. Its source
tree includes [JSON for Modern C++](../third_party/json/UPSTREAM.json)
and [miniz](../third_party/miniz/UPSTREAM.json) with their MIT licenses.
Nabbit handles game input and builds the settings panel on the window thread.
The renderer consumes its draw lists on the existing Vulkan queue.
The embedded [Noto Sans CJK SC subsets](../third_party/noto/README.md)
cover the fixed labels on both desktops. The game ships the licenses in
`licenses/DearImGui.txt` and `licenses/NotoSansCJK.txt`.

The settings header uses a [1280 x 140 landscape](../src/game/graphics/assets/game_settings_bg.png)
cropped from an Acorn Plains-1 capture. The embedded snapshot
includes only that strip. Builds without the image use the original
drawn landscape. The [Xbox 360](https://commons.wikimedia.org/wiki/File:Xbox-360-S-Controller.png)
and [Xbox One](https://commons.wikimedia.org/wiki/File:Microsoft-Xbox-One-controller.jpg)
photos by Evan-Amos are public domain. See the [photo credits and source
hashes](../third_party/controllers/NOTICE.txt), also shipped as
`licenses/ControllerPhotos.txt`.

## Launcher distribution

The [single-file builder](../tools/build_single_launcher.py) collects the
project license, notices from tracked dependencies, SDL3 and its bundled
components, NSTool and its dependencies, and platform runtime notices.
Use **Build tools → Licenses** or `--licenses` to read them offline. The
same text is available as `THIRD-PARTY.txt` in the extracted snapshot.

### Downloads during preparation

The [download inventory](../tools/launcher_dependencies.json) records
each upstream URL, byte length and SHA-256 digest. Python, CMake, Ninja,
compiler distributions and SDK inputs come from upstream during setup.
These downloads are separate from the sources and NSTool embedded in
the executable. The cache retains the archives and installed licenses.
Check each component's terms before redistributing cached files.

### RecompLauncher archives

The [RecompLauncher package builder](../tools/build_recomplauncher.py)
checks the SHA-256 of the x86-64 [AppImage type 2 runtime, release
20251108](https://github.com/AppImage/type2-runtime/releases/tag/20251108).
The Linux AppImage includes the [runtime license and dependency
notices](../third_party/appimage/LICENSE.txt) as `AppImage-LICENSE.txt`.
The Windows ZIP needs no additional runtime.

## Import backend

[NSTool v1.9.2](https://github.com/jakcron/nstool/releases/tag/v1.9.2) runs as
an external MIT-licensed program. The launcher embeds the tested executable
from [our NSTool build](../cmake/nstool/CMakeLists.txt), which links the
patched libpietendo in `third_party/libpietendo/`. Other dependencies are
obtained by the build. The official archives below are used by the
standalone import tests.
The adapter follows this version's `-k`, `--tik`, `--basenca`, `-t nca`, and
`-x` options. Exported NCA partitions have numeric names such as `0` and `1`.

| Official release archive | SHA-256 |
| --- | --- |
| `nstool-v1.9.2-ubuntu_x86_64.zip` | `2ab1d484d79199d1bb428cb920a49cece0ae4d7129c80120eaf48b7361785351` |
| `nstool-v1.9.2-win_x64.zip` | `34659dc47249a3c00f7fc88a11f4e5ba14dfbec0a6a96b4f3f71368a7e1c9374` |

PFS0/HFS0, NCA, and CNMT format references come from public NSTool,
libpietendo, and Atmosphere definitions. Nabbit's parsers and synthetic
fixture generators were independently written, without copying those
implementations.
