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
