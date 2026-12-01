# Module inspection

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

The tests construct NSO and NPDM inputs in memory or temporary directories.
They require no game samples.
