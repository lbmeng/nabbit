# Nabbit Launcher

Extract the entire launcher package. You do not need to install Python,
a compiler, CMake, or Nintendo firmware separately. The launcher uses SDL3
and Dear ImGui and can fall back to software rendering. Preparation and
gameplay require a GPU and driver that support Vulkan 1.1 or later.

## Downloads

Open **Releases** on the project's GitHub page and choose a stable
version or a nightly prerelease. Download `SHA256SUMS`
and the archive for your platform from the same release. The window
title shows the release tag. The full source commit is in `bundle.json`.

On Windows, compare the PowerShell hash with the ZIP entry in `SHA256SUMS`.

```powershell
Get-FileHash -Algorithm SHA256 .\Nabbit-windows-x86_64.zip
```

On Linux, run the following command from the download directory.

```sh
grep '  Nabbit-linux-x86_64\.tar\.gz$' SHA256SUMS | sha256sum -c -
```

If verification fails, discard the download. Extract each new version
into a fresh directory and select your existing installation. Keep
`SHA256SUMS` outside the extracted directory so the file inventory stays
intact. Updating the launcher leaves installed games and saves in place.

## Starting the launcher

The launcher checks the system language each time it starts. All
Chinese locales, including Traditional Chinese, use Simplified Chinese.
Other locales and unknown settings use English. Windows uses the first
preferred display language. Linux uses the first nonempty value of
`LC_ALL`, `LC_MESSAGES`, and `LANG`, in that order.

The **Game language** setting controls the game text independently.
Changing it leaves the launcher language unchanged.

- On **Windows x64**, run `NabbitLauncher.exe`.
- The **Linux x86-64** package targets Ubuntu 26.04 Desktop. On a file
  system that allows execution, run `tar -xzf Nabbit-linux-x86_64.tar.gz`
  to preserve executable permissions. Open the `Nabbit-linux-x86_64`
  directory and run `./NabbitLauncher`. Both programs support X11 and
  native Wayland. The launcher embeds the fonts for its own labels.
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
.\NabbitLauncher.exe --play "E:/Nabbit/installation" | Out-Host
```

```sh
./NabbitLauncher --play "/home/player/Games/Nabbit"
```

Omit the path to use the remembered installation. The launcher verifies the release
before starting it. Opening the window, launching an installed game,
managing saves, exporting diagnostics and rolling back all run natively.
Keep the whole package for preparing or updating the game.

**First-time setup**

1. Select the base game NSP or XCI, an optional update, and your own
   `prod.keys`. You can also select a game directory that Nabbit has
   already imported successfully.
2. The installation directory defaults to `installation` under the user
   directory. You can choose another directory outside the launcher
   directory where you can write files and run programs. Allow at least
   16 GiB of free space for an imported game or 24 GiB if you start
   from a package. Nabbit keeps intermediate files so you can resume
   after a failure.
3. Choose **Prepare / Retry**. The bundled Python worker imports the game, compiles
   it, and prepares graphics resources for your GPU. The first run can
   take several minutes, depending on your CPU, storage, and GPU.
4. When preparation finishes, choose **Start Game**. On later launches,
   you can start the installed version directly. Use **Prepare / Retry**
   again if you change the game, update, or driver, or if preparation
   fails.

The **Activity** panel shows progress and recent tool output. Use
**Copy log** to copy the visible history, **Setup Logs** to open the
current log or log directory, and **Game Logs** to open the game log folder.

You can cancel preparation or close the launcher and wait for the task
to stop. On the next attempt, Nabbit verifies and reuses completed work.
Cancellation or failure leaves the last working version in place. Once
the game starts, you can close the launcher without closing the game.

Shader preparation builds baseline pipelines for the resources it found.
The game compiles additional pipelines as it encounters new rendering
states during play.

To update Nabbit, extract the new launcher into a fresh directory.
Select your existing installation directory and game inputs, then choose
**Prepare / Retry**. A successful update keeps the previous version.

To roll back, close the game running from that installation and choose
**Roll Back to Previous Version**. The launcher verifies the files and
prepares graphics resources for the older version before switching.
Choose **Cancel Operation** to stop. Cancellation or failure leaves the
current version active. Roll back again to return to the newer version.
Profiles, saves, and settings stay as they are.

On both Windows and Linux, choose the game language in the launcher
or press **F10** and select **Language and Tools** in the game. The
change takes effect the next time you start the game.

Nabbit keeps settings, run logs, screenshots, saves, and backups in the
same user directory.

| Platform | Default user directory |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Nabbit` |
| Linux | `$XDG_DATA_HOME/Nabbit` or `$HOME/.local/share/Nabbit` if `XDG_DATA_HOME` is unset, empty or relative |

Set `NABBIT_USER_DIR` to specify the user directory directly. Nabbit
does not migrate older directories automatically. If you used a lowercase
`nabbit` directory on Linux, set `NABBIT_USER_DIR` to its absolute path
to keep using your existing installation and saves. Close both programs
before copying any data.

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

The package includes specific versions of the build tools and graphics
libraries. Leave the launcher directory intact. The integrity check
rejects damaged or unexpected files. Your game files, keys, and saves
stay on your computer. Nabbit neither uploads them nor includes them in
the distribution. Third-party licenses are in `licenses` and in the
corresponding component directories under `runtime` and `source`.

Completing graphics preparation does not guarantee that every level of
Mario or Luigi U is playable.

## Single-file launcher cache

Use `--cache-dir` to print the tool cache path without creating it.

| Platform | Default tool cache |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Nabbit\Cache\launcher-v1` |
| Linux | `$XDG_CACHE_HOME/Nabbit/launcher-v1` or `$HOME/.cache/Nabbit/launcher-v1` if `XDG_CACHE_HOME` is empty or relative |

Windows stores the default cache under the same `Nabbit` folder as player
data. On a case-insensitive volume an existing folder may still appear
as `nabbit` in Explorer. Both spellings reach the same files. Linux uses
separate data and cache locations, each with a `Nabbit` directory.

Set `NABBIT_CACHE_DIR` to override the base directory. The launcher
adds `launcher-v1` to that path.

## Linux application menu (optional)

The launcher and game include window icons. Some Wayland desktops
look up the icon through the application menu. The desktop ID stays
the same when the repository is renamed. Builds from another GitHub
owner have a separate desktop ID. To add Nabbit for the
current user, run the following commands in the extracted launcher
directory. The `desktop-file-utils` package provides `desktop-file-install`.

```sh
case "${XDG_DATA_HOME-}" in
  /*) data=$XDG_DATA_HOME ;;
  *)  data="$HOME/.local/share" ;;
esac
id=$(./NabbitLauncher --print-app-id)
mkdir -p "$data/icons/hicolor/256x256/apps" "$data/applications"
./NabbitLauncher --print-icon > "$data/icons/hicolor/256x256/apps/$id.png"
desktop-file-install --dir="$data/applications" \
  --set-key=Exec --set-value="\"$PWD/NabbitLauncher\"" \
  "source/src/launcher/$id.desktop"
```

If you move the launcher or extract a new version, run the commands
again from the new directory to update the menu entry.
