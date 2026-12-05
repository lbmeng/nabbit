# Firmware system resources

Nabbit implements Horizon services on the host without booting a Switch
firmware kernel or system processes. Games may still read firmware resource
files. This title requests system data `0100000000000802` (MiiModel), which
is absent from both the base and update RomFS.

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
source hashes in `import.json`. The runtime opens `system/<data-id>.bin`
relative to the selected image directory, with independent read-only
mappings per storage object. Missing resources return target-not-found.

ROMs, imports, and generated images remain ignored local data and must not
be committed or distributed with the code. Running the EXE needs the
generated resource images, not the keys or firmware ZIP.

Tests cover synthetic encrypted PublicData NCA directory/ZIP imports,
header/content hash failures, duplicate/missing IDs, unsafe ZIP paths,
concurrent game/system storage, bounds, independent closure, and corrupt
images. `system-data-import` uses real NSTool when
`NABBIT_NSTOOL_EXECUTABLE` is set. The `game-system-storage` test uses no
firmware.
