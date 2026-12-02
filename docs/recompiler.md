# Static recompilation and runtime

Nabbit translates AArch32 instructions to C at build time with the MIT-licensed
[MHGURecomp](https://github.com/morerokk/MHGURecomp) instruction generator,
pinned to `f46132735ffa5d81fd682e2259d3d55672838336`. The archive SHA-256 is
`ba80ad8d782faddeef7b77f95cc8e3a88e17a6aeb2855b735cf0fc27c16ff5aa`.
The source and license are in `third_party/mhgu/`.

`third_party/mhgu/` supplies the A32/VFP/NEON generator and math helpers.
MHGU address patches and function-entry hooks are removed. Nabbit retains
its diagnostic entry points. No interpreter, JIT, mod system, or MHGU game
logic replacement is included. Adaptations edit the tracked source directly.
`third_party/mhgu/UPSTREAM.json` records upstream provenance and file hashes.

The adapted generator corrects NEON table lookup and floating-point
opcode routing. A [differential test](testing.md#neon-differential-tests)
compares generated code with Unicorn using synthetic instructions.

Generated C and module images contain local game content. Keep them in
ignored build directories and out of distributed packages.

## Offline module inspection

Use `tools/survey.py` to inspect decrypted NSO modules without running them.
It reads local files and writes JSON to standard output or to `--output`.
Create the output directory first and keep the report with your local
build artifacts. The tool neither searches for keys nor extracts assets.

For XCI or NSP files, [import the game](importing.md) first. The following
example assumes the imported directory is `build/import`.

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
