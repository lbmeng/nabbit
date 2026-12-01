# Importing XCI and NSP packages

Content import is separate from CPU recompilation. Container parsing uses
the Python standard library; a user-selected NSTool handles NCA decryption
and filesystem extraction. The repository includes no tool binaries, games,
console keys, or firmware.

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

NSTool is a trusted user-supplied program; the adapter is not an OS sandbox.
Only pass a trusted executable to `--nstool`.
