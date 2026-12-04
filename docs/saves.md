# Local saves

## Save generations

Saves live under
`%LOCALAPPDATA%/Nabbit/save/`, followed by game/user directories.
`NABBIT_USER_DIR` overrides the user-data root. Mounting copies the committed
generation into a work directory; committing preserves a complete generation
before replacing the `current` pointer. Uncommitted changes disappear on
restart. Old generations and abandoned work directories are retained for
inspection; automatic cleanup is not implemented. Paths reject traversal,
Windows device names, and reparse points. A process lock prevents concurrent
access to one save. Unsupported filesystem commands still fail explicitly.
