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
