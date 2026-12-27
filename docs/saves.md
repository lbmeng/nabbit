# Profiles and saves

Open **Profiles and Saves** in the launcher to create up to eight local
profiles, rename them, and choose the one to use on the next launch.
Your existing progress stays in the default profile. A running game
keeps using the profile selected at startup. All four local players
share that profile's progress.

Each profile has its own save directory. The name is for display only.
Renaming a profile leaves its saves in place. If the configuration is
damaged, Nabbit reports an error and leaves both the profile selection
and the configuration unchanged.

## Save generations

Nabbit keeps each profile's progress under `save/` in the user directory,
organized by game and user ID. When the game mounts a save, it copies
the active generation into a working directory. A commit writes a complete
generation before switching the `current` pointer. Restarting discards
uncommitted progress.

A lock protects each save during play and maintenance. Close any game
using the selected profile before managing its saves.

## Backup and recovery

- **Export ZIP** saves the latest committed progress along with a file
  list, sizes, and SHA-256 checksums.
- **Create Backup** writes a separate ZIP file under `backups` in the
  user directory. It keeps all existing backups.
- **Import ZIP** reads a save archive exported by Nabbit and verifies
  every file before making the imported save active.
- **Import Save Folder** takes the directory that directly contains
  files such as `rp_savedata.dat`. Avoid selecting a parent directory
  containing multiple generations or users.
- **Restore Backup** lets you select a ZIP file from the backup
  directory. If the destination profile already has progress, Nabbit
  backs it up first.
- **Clean Up Old Saves** keeps the active generation and the four
  most recent older generations. It removes the other committed
  generations and leaves ZIP backups and uncommitted staging
  directories untouched.

Nabbit imports files into a staging directory. After validation and
backup succeed, it switches the `current` pointer atomically. If import
or backup fails, the original save stays active. If updating the pointer
fails, a complete but inactive generation may remain on disk. The next
import uses a new number and leaves that generation intact. The ZIP
manifest detects accidental corruption. It does not authenticate the
publisher.

A save can contain up to 512 MiB of data and 4,096 files and directories
in total. Each path relative to the save root can have at most 16
components, including the filename. A file can therefore be inside
at most 15 nested directories. Nabbit rejects path traversal, reserved Windows
names, symbolic links, reparse points, duplicate names, and names that
differ only in case. Nabbit verifies the archive and its contents. A save
from a different source or game version can still be incompatible.

## Moving player data

On Windows, the default user directory is `%LOCALAPPDATA%\Nabbit`.
On Linux, it is `$XDG_DATA_HOME/Nabbit`. If `XDG_DATA_HOME` is unset,
empty or relative, Nabbit uses `$HOME/.local/share/Nabbit`. For standalone use,
set `NABBIT_USER_DIR` to the full path of a different directory.
RecompLauncher uses `recompdata/user`. Nabbit
does not migrate older directories automatically.

The buttons for opening the save and backup directories take you to the
selected profile. To move all your data, keep the profile configuration
in `settings.ini` together with the corresponding save directories. You
can import an individual ZIP file into a different profile.
