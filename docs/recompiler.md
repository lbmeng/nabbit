# Static recompilation and runtime

To compile the game, start with the [game build instructions](building.md#building-the-game).
The [offline inspection tool](#offline-module-inspection) is optional.

Nabbit translates AArch32 instructions to C at build time with the MIT-licensed
[MHGURecomp](https://github.com/morerokk/MHGURecomp) instruction generator,
pinned to `f46132735ffa5d81fd682e2259d3d55672838336`. The archive SHA-256 is
`ba80ad8d782faddeef7b77f95cc8e3a88e17a6aeb2855b735cf0fc27c16ff5aa`.
The source and license are in `third_party/mhgu/`.

`third_party/mhgu/` supplies the A32/VFP/NEON generator, math helpers, and
Horizon kernel/IPC layer. MHGU address patches and function-entry hooks are
removed. Nabbit retains its diagnostic entry points. No interpreter, JIT,
mod system, or MHGU game logic replacement is included. Adaptations edit
tracked source directly. `UPSTREAM.json` records provenance and file hashes.

The adapted generator corrects NEON table lookup and floating-point
opcode routing. A [differential test](testing.md#neon-differential-tests)
compares generated code with Unicorn using synthetic instructions.

## Module startup

CMake checks the AArch32 NPDM, NSO segments and MOD0/ELF32 bounds, then
generates static `main` and `sdk` functions and relocated images. The
generator rejects additional `subsdk` modules, Thumb symbols and unsupported
relocations. Implicit and explicit addends follow the
[Arm ELF ABI](https://github.com/ARM-software/abi-aa/blob/main/aaelf32/aaelf32.rst#dynamic-relocations).
It finds the SDK startup export by symbol and invokes each module's
`DT_INIT` through an initialization callback.

At startup the runner checks the sizes and SHA-256 digests of module
images. Missing calls, untranslated instructions and unknown static
functions terminate execution with a diagnostic.

See [gameplay checks](testing.md#compatibility-boundaries) for the tested paths and limitations.

CMake reuses generated output when the input fingerprints match and
all outputs exist. The generator preserves timestamps on unchanged files
for incremental compilation. Keep `MHGURecomp-LICENSE.txt` with any
redistributable generator output.

Generated C and module images contain local game content. Keep them in
ignored build directories and out of distributed packages.

## Horizon kernel and services

The kernel adapts pinned thread, handle, and synchronization code with the
game title ID and host clock/diagnostics. Windows commits guest heap pages
on demand. Linux reserves a fixed four GiB virtual address window without
replacing existing mappings. It enables access to committed pages with
`mprotect` and tracks their availability for host reads. The graphics
runtime uses asynchronous write protection and `PAGEMAP_SCAN` when
available and falls back to content hashing otherwise. Set
`NABBIT_DISABLE_WRITE_WATCH=1` to exercise the Linux fallback.
NPDM supplies main-thread priority and stack size. `NABBIT_TRACE_SVC=1` logs system calls.
`NABBIT_DUMP_THREADS=10` reports threads after ten seconds. `game-kernel`
checks memory, heap limits, event waits/timeouts, and thread lifecycle using
handwritten native functions. Guest threads retain ideal, allowed, and active
virtual cores for affinity queries and updates. These IDs drive per-core
completion events independently of host processor IDs. Semantics follow
the [open-source Horizon kernel](https://github.com/Atmosphere-NX/Atmosphere/blob/master/libraries/libmesosphere/source/svc/kern_svc_thread.cpp).
Argument handling is independently implemented and tests require two child
threads to observe distinct virtual cores.

IPC implements service management, ordinary sessions, domain objects, and
control commands with message/guest-buffer bounds checks. Unknown services
fail at first use. `NABBIT_TRACE_IPC=1` logs interfaces and command IDs. `lm`
routes guest text logs through stderr to the run log. Native tests cover
lookup, requests and responses, domain conversion, excessive descriptors,
and raw-payload bounds.

Application services provide one local user's launch parameters, foreground
docked mode, focus events, performance settings, and content queries with
no add-ons. Source branches define the supported commands. Unknown commands
fail. Display versions come from local Control NACP metadata. Interface
references are [libnx applet](https://github.com/switchbrew/libnx/blob/master/nx/source/services/applet.c)
and [libnx apm](https://github.com/switchbrew/libnx/blob/master/nx/source/services/apm.c).

The build packs imported `romfs/` into `generated/romfs.bin` for the statically
translated SDK. It needs roughly as much extra disk space as the resource
directory and preserves names, hierarchy, and contents. `fsp-srv` provides
read-only resource storage and local account save mounts. Images and
generated code are local game content and must not be committed or published.

The `set` service and applet language query use the same startup choice.
See [game languages](languages.md) for preference handling and regional
fallbacks. Account services reuse the selected local profile's launch UID
without linking a network account.

See [save generations](saves.md#save-generations) for how the host commits local account saves.

## NVN and Vulkan

`src/game/hle_symbols.txt` replaces SDK NVN exports by name. Unknown host
calls fail. The pinned NVN/Tegra/Maxwell/Vulkan sources omit Forge, menus,
input prompts, and title-specific frame-rate hooks. HDR and upscaling remain
disabled. Host settings provide MSAA, FXAA, internal resolution and anisotropy.
See [settings](settings.md) for their scope and application timing.

Global shader reads map NVN-bound storage to submission-owned host data
with byte, halfword, word and vector loads. Unmapped or
out-of-range loads return zero. Glyph vertices use this path. The renderer
synchronizes GPU storage writes and copies them back to mapped guest
storage.

SDL3 supplies the window. Display events run at 60 Hz. NVN presentation
intervals also pace the host. An interval of 1 means 60 Hz, 2 means
30 Hz, and 0 is uncapped. Long loads and interval changes reset
the clock without modifying guest frame-rate variables.

Guest command memory holds eight-byte tokens. The memory pool owns the
expanded host parameters. Commands remain executable after the recording
object is finalized. Reusing an offset replaces its record. Releasing the
pool releases the host data. Native tests cover bounded growth callbacks,
chunk links, copied arguments, reuse, and adjacent-memory guards.

`game-graphics-abi` checks AAPCS/VFP argument layouts with handwritten
register/stack fixtures. `NABBIT_TRACE_NVN=1` logs calls,
`NABBIT_SYNC_SHADERS=1` builds shaders synchronously, and
`NABBIT_SHOT_AT=1,60` saves selected presented frames under `shots/` in the
working directory.

## Default controls

The host publishes controller state to HID shared memory. The guest SDK
reads it through its normal input path. See the [default controls](settings.md#default-controls)
for keyboard and mouse bindings.

Six-axis samples report gravity, zero angular velocity and identity
orientation. The host handles start, stop, fusion and at-rest queries
for a stationary sensor.

The [input replay format](testing.md#input-replay) uses presented frame numbers.

## Offline module inspection

Use `tools/survey.py` to inspect decrypted NSO modules without running them.
It reads local files and writes JSON to standard output or to `--output`.
Create the output directory first and keep the report with your local
build artifacts. The tool neither searches for keys nor extracts assets.

For XCI or NSP files, [import the game](importing.md) first. The following
example assumes the imported directory is `build/import`. The build uses
the same parsers directly. Running the survey is optional.

```sh
python3 -B tools/survey.py build/import/exefs/main build/import/exefs/sdk \
  --npdm build/import/exefs/main.npdm --output build/survey.json
```

Each entry in `modules[]` reports the file name, build ID, file hash, BSS
size and details of the text, read-only data and writable data segments.
The reader checks file and memory ranges, bounds LZ4 decompression and
verifies enabled segment hashes. The report omits segment contents.

Each NSO has two separate 256 MiB limits, one on the input file and one
on the sum of its expanded segments and BSS. These apply independently to
each module. The NPDM input limit is 1 MiB. Exceeding an inspection limit
alone does not establish corruption.

The NSO header does not identify the instruction set. With `--npdm`, the
tool checks the META header and reports `process.architecture`. Without
it, the `process` object is absent. An AArch32 flag alone cannot establish
Thumb usage or ABI compatibility. Inspection does not verify signatures
or access controls.

The top-level `game_support` value `"unverified"` and the per-module
`modules[].execution_supported` value `false` describe the scope of the
survey. The tool makes no prediction about whether a game will run.

### AArch32 dynamic metadata

Use `--dynamic` with an AArch32 NPDM to add `modules[].dynamic`. For
example, in PowerShell run

```powershell
python -B tools/survey.py build/import/exefs/main build/import/exefs/sdk `
  --npdm build/import/exefs/main.npdm --dynamic --output build/survey.json
```

The dynamic report includes the following metadata.

- Relative MOD0, BSS, dynamic-table, and module-object addresses
- ELF32 dependencies, SONAME, imports, and visible global/weak exports
- Counts, types, and referenced symbol indices for REL, RELA, and JMPREL
- Initializer/finalizer addresses and initializer-array sizes
- ARM exidx counts, global ordering, and entry hints from unwind records and symbols
- Thumb entry counts inferred from function-symbol low bits

Addresses remain module-relative and unrelocated. Unknown relocation types
retain their numeric values without implying support. Entry hints are not
a complete list of functions. Functions can share unwind entries or lack
symbols. ARM and Thumb hints remain distinct pending disassembly. Retail
modules contain separately ordered groups of exidx entries, so the reader
validates each target without requiring global ordering and reports the
result in `modules[].dynamic.unwind.ordered`.

Supported metadata includes ELF32 symbol tables with SysV `DT_HASH` and the
AArch32 ARM exidx layout. GNU-hash-only symbol tables, ELF64, and DWARF unwind
tables are unsupported. Missing/AArch64 NPDM, missing MOD0, out-of-range
tables, missing companion tags, and incorrect entry sizes fail explicitly.
Ordinary segment inspection remains available without `--dynamic`.

The parser reads existing segments without allocating a full address space
for unmapped holes. Limits are 32 MiB per metadata table, one million symbols
and relocations each, and 4095 bytes per name. Metadata cannot be read from
BSS or holes. Relocation destinations may reference zero-filled BSS.
The tool emits no code, applies no relocations, decodes no instructions
and executes no modules.

Format references are the [Arm ELF32 ABI](https://github.com/ARM-software/abi-aa/blob/main/aaelf32/aaelf32.rst),
[Arm EHABI](https://github.com/ARM-software/abi-aa/blob/main/ehabi32/ehabi32.rst),
and the pinned [MHGURecomp MOD0 reader](https://github.com/morerokk/MHGURecomp/blob/f46132735ffa5d81fd682e2259d3d55672838336/tools/nso.py).
The bounded reader and its tests were independently written.

The tests construct NSO and NPDM inputs in memory or temporary directories.
They require no game samples.
