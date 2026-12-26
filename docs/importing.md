# Importing XCI and NSP packages

Supply your own game and keys. The importer uses the Python standard
library to read containers and NSTool to decrypt and extract NCA contents.
It runs offline, independently of game compilation.

## Usage

Run these examples from the repository root with Python 3.10 or later.
Use the [patched NSTool 1.9.2 build](building.md#building-the-import-backend)
on either platform. The official Windows executable crashes on the empty
BKTR table in the tested 1.0.2 update.
The [single-file launcher](launcher.md) already embeds the patched tool.

Choose one example. Both `--work-dir` and `--out` must name new directories
under existing parents. Choose fresh paths on retry. Pass an absolute path
to the extractor.

### Windows (PowerShell)

```powershell
python -B tools/import_game.py "D:/dumps/base.xci" `
  --update "D:/dumps/update.nsp" --keys "D:/keys/prod.keys" `
  --nstool "$PWD/build/nstool/nstool.exe" `
  --work-dir "$PWD/build/import-work" --out "$PWD/build/import"
```

### Linux (Bash)

```sh
python3 -B tools/import_game.py /path/to/base.nsp \
  --update /path/to/update.nsp --keys /path/to/prod.keys \
  --nstool "$PWD/build/nstool/nstool" \
  --work-dir "$PWD/build/import-work" --out "$PWD/build/import"
```

Use an uncompressed NSP or XCI as the base. Omit `--update` to use the
highest matching patch in that container, or just the base when there is
no matching patch. A separate update takes precedence over built-in patches.

If you omit `--work-dir`, set `TMPDIR` to an absolute path to a real
directory. On Linux it must belong to you and have mode `0700`. The
importer creates a unique subdirectory there.

### Import options and output

- Use `--ticket PATH` to add a common ticket. Repeat for multiple tickets. The
  importer also passes conventionally named `.tik` members automatically.
- Use `--title-id HEX` for a 16-digit hexadecimal title ID. The default selects NSMBU Deluxe.
- Use `--timeout SECONDS` to override the 600-second limit per NSTool call.
- Use `--work-dir PATH` for a new work directory. Existing directories are never overwritten.

An import with Control content has the following layout.

```text
build/import/
  exefs/
    main
    main.npdm
    rtld
    sdk
    ...
  romfs/
    ...
  control.nacp
  import.json
```

The importer writes `control.nacp` only when the selected CNMT includes
Control content. The `import.json` manifest records the container format,
effective version, content hashes, module build IDs, NPDM architecture and
resource statistics. It contains no keys or tickets. `import_complete: true`
means the file import finished. The `game_support` field remains `unverified`.
A package without Control content can therefore import successfully but
cannot provide the `control.nacp` required to [build the game](building.md#building-the-game).
The [preparation worker](preparing.md) checks for a completed import of
this title with an AArch32 process, `control.nacp`, `exefs/main`,
`exefs/sdk`, `exefs/main.npdm` and a `romfs/` directory.

## Output and failure recovery

Extraction and required-file checks finish in the work directory before a
new output directory is created. Existing outputs are rejected. A
`.import-incomplete` marker remains until all files and the manifest are
written. Interrupted outputs carrying it are not successful imports. This
supports cross-filesystem copying but does not promise power-loss atomicity.

Work directories are retained on both success and failure, including the
required NCAs, temporary tickets, and extracted data. Output occupies
additional space. Clean up only after inspecting the result. Publication
includes Program index 0, its RomFS and any available Control content. DLC and manuals are
outside this scope. This is not universal NSP/XCI or SDK compatibility.

## Container reading

`nabbit_tools.package.Package` supports PFS0 in uncompressed NSPs and the
root HFS0/secure partition of XCIs with a card header at offset zero. An
XCI update partition contains system updates, not game patches. NSZ/XCZ,
split files, and SDK-wrapped XCIs are not supported.

The reader validates file bounds, table sizes, overlapping data,
case-insensitive duplicate names, Windows filename aliases, and the SHA-256
of the XCI root header and HFS0 members. It does not authenticate signatures.
Only selected NCAs/tickets are copied to the work directory, using streaming
I/O. Content export also checks CNMT lengths and full content SHA-256 hashes.

All format tests use handwritten synthetic inputs without game content.

## Content selection

`content_meta` selects executable content by CNMT Title ID, Application/Patch
type, and Program index, not NCA size. Defaults are `0100EA80032EA000` and
Program index 0. The importer checks table lengths and duplicates. Fragmented
updates cannot stand in for full patches. The trailing Digest is retained
as an opaque development-era value, not checked against the retail CNMT's
current SHA-256. Integrity checks use the outer NCA content ID and selected
content lengths/hashes. See the [CNMT Digest format](https://switchbrew.org/wiki/CNMT#Digest).

A patch must reference the selected Application, match its declared Patch
ID, and have a newer version. The highest version wins. Conflicting content
at the same version is rejected. NSTool receives the base Program NCA via
`--basenca`. Directory overlays cannot replace BKTR reconstruction.

## NSTool backend contract

The adapter targets [NSTool v1.9.2](https://github.com/jakcron/nstool/releases/tag/v1.9.2).
Specify the executable and your own `prod.keys` explicitly. Calls use an
argument array without a shell. Common tickets are passed as paths with
`--tik`. Key values are not placed on the command line. NSTool may read an
existing `$HOME/.switch/title.keys` according to its own rules. Nabbit does
not modify that directory. Personalized tickets and missing or newer keys
may exceed the backend's capabilities and cause import failure.

NSTool 1.9.2 normally exits with status 1 for help. The adapter recognizes
that case. Unreadable NCA partitions can still produce status 0, so it also
checks skipped/unread partition reports and required output files. Calls
have timeouts, and failures retain the work directory. Logs record stages,
exit codes, and failure categories rather than raw output that may contain keys.

The adapter launches NSTool with your permissions. Only pass a trusted
executable to `--nstool`.

### Empty BKTR tables

The tested update contains a base-only RomFS indirect-storage entry with
an empty AES-CTR-EX patch table. The project's
[libpietendo change](../third_party/libpietendo/src/hac/BKTRSubsectionEncryptedStream.cpp)
represents the table as a zero-length patch stream. Indirect reads still
use the base data and the importer still checks content hashes.

## Upstream binary for integration tests

For a comparison with the upstream release, fetch the pinned binary into
a fresh directory. The basic CI jobs use this version with synthetic
packages.

```powershell
python -B tools/fetch_nstool.py --out build/nstool-upstream
```

```sh
python3 -B tools/fetch_nstool.py --out build/nstool-upstream
```

The helper verifies the release SHA-256 for Windows x64 and Linux x86-64.
Use `--platform windows-x64` to fetch the Windows archive on another
host. Set `NABBIT_NSTOOL_EXECUTABLE` to the absolute path to `nstool.exe`
or `nstool` under the output directory for the
[import checks](building.md#format-and-import-checks). The integration
tests also need Python `cryptography` to construct synthetic packages.
Ordinary game package import does not require that Python library.

## Validation scope

Unit tests cover containers, content selection, argument bounds, propagated
failures, overwrite protection, and incomplete-output markers. Integration
tests construct NSO, RomFS, CNMT, custom AES-XTS/AES-CTR keys, and common
tickets, package encrypted NCAs into NSP/XCI, and exercise the real NSTool
through the complete CLI. These fixtures contain no game or console data.

Synthetic updates cover replacement Program NCAs and `--basenca` forwarding.
A separate C++ regression covers BKTR storage referring only to base data
with no encrypted patch region. A successful retail import does not establish
compatibility with every BKTR update.
