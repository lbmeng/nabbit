# Optional firmware system resources

Nabbit implements Horizon services on the host without booting a Switch
firmware kernel or system processes. Games may still read firmware resource
files. This title requests system data `0100000000000802` (MiiModel), which
is absent from both the base and update RomFS.

Firmware is no longer required to build or start the game. CMake runs
`tools/generate_mii_fallback.py` using only the Python standard library and
embeds the resulting read-only RomFS in the executable. Its six resource
files have blank texture tiles and zero-area meshes generated from constants.
The generator reads no firmware, keys, or game data. The existing guest Mii
loader still reads valid files through `fsp-srv`.

With the fallback, **Mii heads are invisible**. Ordinary game characters use the game's own
resources. Full Mii appearance and all game modes are not established by
startup or early-level testing. The format reference is the
[nxnative MiiModel investigation](https://git.dukantic.fr/dukantic/nxnative_patch/src/commit/1d4b8e82bcbae79fe10164d210779a4060b61605/dm/host/hle_mii.c).
Nabbit implements its own generator and RomFS storage adapter.

The runtime looks for `system/<data-id>.bin` under the selected image
directory. For MiiModel, `generated/system/0100000000000802.bin` takes
precedence in a default build. Only a missing MiiModel image selects
the embedded fallback. An unreadable image or an invalid RomFS header
still fails. Other system data IDs can use matching local images and
return target-not-found when absent. Each open has its own read-only
storage object. The embedded data requires no extraction or disk writes.

## Importing original resources (optional)

The launcher accepts a firmware ZIP or NCA directory under **Firmware
(optional)**. Select your own `prod.keys` and prepare the game.
The single-file launcher embeds the importer and patched NSTool. Tool
setup downloads and installs Python and its `cryptography` dependency
into the local cache on first use. You can also
[import the downloads offline](launcher.md#build-tools-and-offline-use).

Preparation verifies and caches only the MiiModel import for publication
with each version. If an import fails, the active version stays in place.
Clear the field and prepare again to use the fallback in the new version.

`tools/import_system_data.py` imports selected resources from your firmware
ZIP or NCA directory. Python `cryptography` reads NCA headers. The tool
selects Data/PublicData by ID, verifies content hashes, extracts through
NSTool 1.9.2, and builds read-only RomFS images. It does not decrypt every
system program or print keys/raw NSTool output.

For a source build, use the [build environment](building.md#prerequisites)
and [patched NSTool](building.md#building-the-import-backend). Install
`cryptography` in the same Python environment. Run one example from
the repository root.

### Windows (PowerShell)

```powershell
python -B tools/import_system_data.py "D:/dumps/Firmware 20.5.0.zip" `
  --keys "D:/keys/prod.keys" --nstool "$PWD/build/nstool/nstool.exe" `
  --output build/game/generated/system --work build/system-import
```

### Linux (Bash)

```sh
python3 -B tools/import_system_data.py /path/to/firmware.zip \
  --keys /path/to/prod.keys --nstool "$PWD/build/nstool/nstool" \
  --output build/game/generated/system --work build/system-import
```

### Output

Output and work directories must be new. Existing outputs are never
overwritten. MiiModel is selected by default. Repeat `--data-id` with
hexadecimal IDs for other resources. Output contains `<data-id>.bin` and
source hashes in `import.json`.

ROMs, imports, and generated images remain ignored local data and must not
be committed or distributed with the code. The game uses only the generated
resource images at runtime. Keep keys and the firmware ZIP outside the release.

Tests cover fallback geometry/texture bounds, independent RomFS extraction,
embedded-image reads and closure, absence of the entire system directory,
original-image precedence, corrupt-image rejection, and unknown system IDs.
Import tests cover synthetic encrypted PublicData NCA directory/ZIP imports,
header/content hash failures, duplicate/missing IDs, unsafe ZIP paths,
concurrent game/system storage, bounds, independent closure, and corrupt
images. `system-data-import` uses real NSTool when
`NABBIT_NSTOOL_EXECUTABLE` is set. The `game-system-storage` test uses no
firmware.
