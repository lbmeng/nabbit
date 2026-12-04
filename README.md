# Nabbit

A static recompilation project for New Super Mario Bros. U Deluxe on Windows x64 and Vulkan.

The project uses the pinned MHGURecomp AArch32 generator and native runtime
sources. Game code is translated and compiled at build time; game inputs,
generated code, keys, firmware, saves, and build outputs remain local.
The repository does not distribute game code or Nintendo resources.

See [upstream references](docs/upstreams.md) for source revisions and licenses.

Use [the import tools](docs/importing.md) to validate package boundaries,
select base/update content, and extract user-supplied resources through
NSTool. [Module inspection](docs/recompiler.md#offline-module-inspection) checks NSO/NPDM metadata without
executing a game. Successful import alone does not establish compatibility.

MOD0/ELF32 inspection reports symbols, relocations, and entry hints.
See [building and tests](docs/building.md) for setup instructions.

Original project code is MIT-licensed. Third-party code retains its own
license. The project license does not grant rights to game code or assets.

## Credits

Thanks to the contributors to these projects.

- [MHGURecomp](https://github.com/morerokk/MHGURecomp) supplies the AArch32/VFP/NEON
  generator, Horizon kernel and IPC, NVN/Maxwell/Vulkan, and audio runtime,
  under the MIT license. Pinned sources live in `third_party/mhgu/`.
  Adaptations are committed directly to those source files.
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

The two source directories contain `UPSTREAM.json` files recording archive
revisions, hashes, import scope, and file hashes. Pristine imports only add
a final LF to files that lacked one; later adaptations have separate commits.
