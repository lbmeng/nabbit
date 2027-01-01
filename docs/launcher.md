# Nabbit Launcher

For standalone use, download one executable. You do not need to install
Python, a compiler, CMake, or Nintendo firmware separately. The launcher uses SDL3
and Dear ImGui and can fall back to software rendering. Preparation and
gameplay require a GPU and driver that support Vulkan 1.1 or later.

## Downloads

Open **Releases** on the project's GitHub page and choose a stable
version or a nightly prerelease. Download `SHA256SUMS`
and the executable for your platform from the same release. The window
title shows the release tag. Use `--version` to see the full source commit.

On Windows, compare the PowerShell hash with the matching entry in `SHA256SUMS`.

```powershell
Get-FileHash -Algorithm SHA256 .\NabbitLauncher-windows-x86_64.exe
Select-String '  NabbitLauncher-windows-x86_64\.exe$' .\SHA256SUMS
```

On Linux, run the following command from the download directory.

```sh
grep '  NabbitLauncher-linux-x86_64$' SHA256SUMS | sha256sum -c - &&
  chmod +x NabbitLauncher-linux-x86_64
```

If verification fails, discard the download. After verification you can
move or rename the executable. Updating it leaves installed games and
saves in place. Older offline bundles require their entire extracted
directory.

## RecompLauncher

The RecompLauncher downloads contain the same standalone program and a
`recomplauncher.json` profile. Use `NabbitLauncher-windows-x86_64.zip` on
Windows or `NabbitLauncher-linux-x86_64.AppImage` on Ubuntu 26.04 x86-64.
Check the selected file against its entry in `SHA256SUMS`.

To try a local build without a catalog listing, extract the ZIP to a
writable folder or unpack the AppImage in a new directory.

```sh
chmod +x NabbitLauncher-linux-x86_64.AppImage
./NabbitLauncher-linux-x86_64.AppImage --appimage-extract
```

In RecompLauncher, open **Settings → Developers**, enable **Developer
tools**, then choose **Add a build**. Select the folder containing
`recomplauncher.json` and the executable or `AppRun`. On Linux this is
`squashfs-root`. Keep the whole folder. Local builds are managed manually.

1. In **Easy Setup**, choose your base XCI or NSP and your own `prod.keys`.
   You can add an update package. Alternatively, select an existing
   Nabbit import folder containing `import.json`. An imported game needs
   keys only when you also supply optional firmware for Mii heads.
   NUP, NSZ and XCZ files are unsupported.
2. Start setup. Nabbit downloads and verifies missing tools, builds
   the game and prepares graphics. Allow the same disk space and
   network access as for standalone preparation below. Canceling before
   activation leaves the old release selected. If the frontend stops
   setup abruptly, retry to clean up and resume.
3. Choose **Play**. Nabbit starts the installed game and waits for
   it to close so RecompLauncher can track the session. Updates can
   request another preparation. Keep your original inputs for rebuilds.

RecompLauncher supplies `RECOMPLAUNCHER_DATA`, normally the game's
`recompdata` directory. Nabbit uses these locations inside it.

| Directory | Contents |
| --- | --- |
| `user/` | Settings, profiles, saves, backups, screenshots and game logs |
| `cache/launcher-v1/` | Verified downloads, sources and build tools |
| `installation/` | Prepared builds, graphics cache and setup logs |

These paths take precedence over standalone directory overrides.
Moving the whole library folder keeps the installed releases together.
Keep a backup of `user/` before removing a managed installation. Nabbit
does not automatically copy existing standalone data. The profile
does not enable RecompLauncher cloud saves or settings editing.

## Starting the launcher

The launcher checks the system language each time it starts. All
Chinese locales, including Traditional Chinese, use Simplified Chinese.
Other locales and unknown settings use English. Windows uses the first
preferred display language. Linux uses the first nonempty value of
`LC_ALL`, `LC_MESSAGES`, and `LANG`, in that order.

**Game language** controls game text independently. The launcher offers
**System default** and 15 language choices. In the game, **F10 → Language
and Tools → Language** lists only choices supported by the imported game.
Changes take effect at the next game launch.

- On **Windows x64**, double-click `NabbitLauncher-windows-x86_64.exe` or
  run `.\NabbitLauncher-windows-x86_64.exe` from its directory in PowerShell.
- On **Ubuntu 26.04 Desktop x86-64**, run `./NabbitLauncher-linux-x86_64`
  on a file system that allows execution. The launcher and game support
  X11 and native Wayland. The launcher embeds the fonts for its own labels.
  Install `fonts-noto-cjk` if file paths or profile names show missing
  characters. Opening directories requires `xdg-open`. A desktop file
  picker may use an XDG portal. If it is unavailable, enter a full path.

**Existing installation**

Paste the path into **Installation Directory** or choose **Browse** and
select the directory containing `current-build.json`. Once the launcher
recognizes it, choose **Start Game**. You can leave the game package
and key fields empty. The launcher remembers the installation directory
after a successful launch. The original import directory supplies the
input files for preparing a new version.

To play directly from the launcher directory, run the command for your
platform. In PowerShell, pipe the output to `Out-Host` to wait for the
launcher.

```powershell
.\NabbitLauncher-windows-x86_64.exe --play "E:/Nabbit/installation" | Out-Host
```

```sh
./NabbitLauncher-linux-x86_64 --play "/home/player/Games/Nabbit"
```

Omit the path to use the remembered installation. After moving an installation,
choose the new location once. The launcher verifies the release
before starting it. Opening the window, launching an installed game,
managing saves, exporting diagnostics and rolling back all run natively.
These operations work offline with an empty tool cache.

**First-time setup**

1. Select the base game NSP or XCI, an optional update, and your own
   `prod.keys`. You can also select a game directory that Nabbit has
   already imported successfully.
2. The installation directory defaults to `installation` under the user
   directory. You can choose another directory outside the tool cache
   where you can write files and run programs. Allow at least
   16 GiB of free space for an imported game or 24 GiB if you start
   from a package. Nabbit keeps intermediate files so you can resume
   after a failure.
3. Choose **Prepare / Retry**. The launcher unpacks the embedded project
   sources, preparation scripts and patched NSTool. It fetches missing
   [build tools](#build-tools-and-offline-use), imports the game, compiles
   it and prepares graphics resources for your GPU. First setup can take
   a while, especially on Windows where it also builds the graphics SDK.
4. When preparation finishes, choose **Start Game**. On later launches,
   you can start the installed version directly. Use **Prepare / Retry**
   again if you change the game, update, or driver, or if preparation
   fails.

The **Activity** panel shows progress and recent tool output. Use
**Copy log** to copy the visible history, **Setup Logs** to open the
current log or log directory, and **Game Logs** to open the game log folder.

If **Building the graphics SDK** fails on Windows, choose **Copy log**
in the error dialog or the **Activity** panel before closing the launcher.
At this point the launcher hasn't started importing the game or writing
its setup log. Choose **Build tools → Prepare tools** to retry without
selecting game files or keys. When reporting a failure, include the first
`FAILED:` or `error:` line and the messages around it. Remove personal
paths before sharing the excerpt.

You can cancel preparation or close the launcher and wait for the task
to stop. On the next attempt, Nabbit verifies and reuses completed work.
Cancellation or failure leaves the last working version in place. Once
the game starts, you can close the launcher without closing the game.

Shader preparation builds baseline pipelines for the resources it found.
The game compiles additional pipelines as it encounters new rendering
states during play.

To update Nabbit, close the old launcher and run the new executable.
Select your existing installation directory and game inputs, then choose
**Prepare / Retry**. A successful update keeps the previous version.

To roll back, close the game running from that installation and choose
**Roll Back to Previous Version**. The launcher verifies the files and
prepares graphics resources for the older version before switching.
Choose **Cancel Operation** to stop. Cancellation or failure leaves the
current version active. Roll back again to return to the newer version.
Profiles, saves, and settings stay as they are.

Nabbit keeps settings, run logs, screenshots, saves, and backups in the
same user directory.

| Platform | Default user directory |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Nabbit` |
| Linux | `$XDG_DATA_HOME/Nabbit` or `$HOME/.local/share/Nabbit` if `XDG_DATA_HOME` is unset, empty or relative |

For standalone use, set `NABBIT_USER_DIR` to specify the user directory
directly. Nabbit does not migrate older directories automatically. Close
both programs before copying any data.

Preparation logs are in `logs` under the installation directory. Game
logs are in `logs` under the user directory.

With the default layout, press **Q + E** at the title screen. Move with
**WASD** or the arrow keys. Hold **J** to run and press **K** or **Space**
to jump. In game menus, **L** confirms and **K** or **Space** goes back.
**Enter** opens the game's pause menu.

To restore the defaults, open **F10 → Keyboard and Mouse** and choose
**Reset All Keyboard and Mouse Bindings**.

On an Xbox controller, press **LB + RB** at the title screen, **B** to
confirm, **A** to jump or go back, and **X** to run. The game displays
A and B icons using the Switch button positions.

Press **F10** or **Start + Back** on a controller to open the in-game
settings. **F11** toggles fullscreen, **F12** saves a screenshot, and
**Pause** pauses or resumes the game. See [In-game settings](settings.md)
for the full keyboard, mouse and controller maps, audio and graphics, and
[Profiles and saves](saves.md) for backup and recovery. Both guides are
included in the launcher package for offline use.

**Export Diagnostics** creates a local ZIP file with application and GPU
details, selected settings, and filtered excerpts from the ends of recent
logs. It redacts paths and long hexadecimal values. The archive excludes
keys, game resources, generated code, screenshots, profile names, and
saves. The export stays on your computer and contains only part of each
run log.

Under **Firmware (optional)**, select your own firmware ZIP file or NCA
directory and provide `prod.keys`. Preparation imports only the Mii
resources and stores them with the current version. You can leave this
field empty and still play, but Mii heads will be invisible. After
changing or clearing the field, choose **Prepare / Retry**. An import
failure leaves the working version in place.

Use **Profiles and Saves** to manage up to eight local profiles and to
export, back up, or restore their progress. Existing progress stays in
the default profile. Before importing a ZIP file or a raw save directory,
Nabbit backs up the current progress. If validation fails, the original
save remains active. Cleanup keeps the current save, the four most recent
older generations, and all ZIP backups.

## Build tools and offline use

Open **Build tools** to check the download size or choose **Prepare tools**
before selecting game files. An empty cache currently needs about 267 MiB
of downloads on Windows and 138 MiB on Linux. Allow extra disk space for
unpacking and building. The launcher uses HTTPS and checks file sizes and
SHA-256 hashes before installing anything. Your game, keys and saves stay
local. Linux downloads require `libcurl.so.4` and trusted CA certificates.
Ubuntu's `dpkg-deb` extracts the packages into the cache without installing
system packages or requiring administrator access.

| Platform | Default tool cache |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Nabbit\Cache\launcher-v1` |
| Linux | `$XDG_CACHE_HOME/Nabbit/launcher-v1` or `$HOME/.cache/Nabbit/launcher-v1` if `XDG_CACHE_HOME` is unset, empty or relative |

Windows stores the default cache under the same `Nabbit` folder as player
data. Linux uses separate data and cache locations.

Use **Open cache** to find the directory. To relocate it, set
`NABBIT_CACHE_DIR` to an absolute, writable base directory where programs
can run. The launcher adds `launcher-v1`. Keep game installations and
personal files outside the cache. To reuse an existing
cache, select the directory containing `launcher-v1` as the base.

- **Verify cache** checks the extracted sources and installed tools.
  **Prepare tools** repairs damaged entries and reuses verified files.
  After an interruption, retry to remove abandoned setup directories
  and resume supported downloads.
- For an offline computer, prepare tools on a connected computer using
  the same launcher and OS. Copy the cache's `downloads` directory, keeping
  its filenames intact. Choose **Import offline…** and select that copy.
  The launcher verifies the inputs and assembles the tools locally.
  Set `NABBIT_OFFLINE=1` to prevent requests for missing downloads.
- **Clear cache…** removes all cached downloads, source snapshots and
  build tools under this cache after confirmation. Installed versions,
  settings and saves stay in place. Prepare or import the tools again
  before rebuilding.
- **Licenses** shows the notices for the launcher and embedded components
  without requiring a download. The extracted snapshot includes
  `THIRD-PARTY.txt` next to `launcher.md`, `settings.md` and `saves.md`.

Launcher updates can reuse verified tools offline when the build
dependencies and installation rules are unchanged. An older cache also
needs a matching tool recipe and a compatible, verified inventory. Keep
verified downloads for repairs. When a version needs different inputs,
import those downloads or let the launcher fetch them.

The same operations are available from the command line. In PowerShell,
pipe output to `Out-Host` to wait for the GUI executable and see its output.

| Option | Action |
| --- | --- |
| `--version`, `--licenses` | Print release metadata or third-party notices |
| `--print-app-id` | Print the desktop application ID shared by the launcher and game |
| `--verify-package` | Check the executable's embedded payload |
| `--cache-dir` | Print the cache directory |
| `--prepare-cache`, `--import-cache DIR` | Prepare tools online or from a local downloads folder |
| `--verify-cache` | Verify cached sources and tools without repairing them |
| `--clear-cache` | Remove cached data immediately, without a prompt |

Successful preparation, import and verification end with a JSON record
containing the `source`, `runtime` and `nstool` paths.

Completing graphics preparation does not guarantee that every level of
Mario or Luigi U is playable.

## Linux application menu (optional)

The launcher and game include window icons. Some Wayland desktops
look up the icon through the application menu. The desktop ID stays
the same when the repository is renamed. Builds from another GitHub
owner have a separate desktop ID. To add Nabbit for the
current user, run the following commands from the launcher directory
after preparing the tools. This example uses Ubuntu's Python 3 to read
the verified source path and `desktop-file-utils` to install the entry.

```sh
case "${XDG_DATA_HOME-}" in
  /*) data=$XDG_DATA_HOME ;;
  *)  data="$HOME/.local/share" ;;
esac
launcher="$PWD/NabbitLauncher-linux-x86_64"
id=$("$launcher" --print-app-id)
source_dir=$("$launcher" --verify-cache | tail -n 1 |
  python3 -c 'import json, sys; print(json.load(sys.stdin)["source"])')
mkdir -p "$data/icons/hicolor/256x256/apps" "$data/applications"
"$launcher" --print-icon > "$data/icons/hicolor/256x256/apps/$id.png"
desktop-file-install --dir="$data/applications" \
  --set-key=Exec --set-value="\"$launcher\"" \
  "$source_dir/src/launcher/$id.desktop"
```

If you move the launcher or change its name, run the commands
again from the new directory to update the menu entry.
