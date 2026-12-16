# Nabbit Launcher

Extract the entire launcher package. You do not need to install Python,
a compiler, CMake, or Nintendo firmware separately.

On Windows x64, run `NabbitLauncher.exe`. Your GPU and driver must support
Vulkan.

The launcher checks your first preferred Windows display language each
time it starts. All Chinese variants, including Traditional Chinese, use
Simplified Chinese. Other languages and unknown settings use English.

The **Game language** setting controls the game text independently.
Changing it leaves the launcher language unchanged.

1. Select the base game NSP or XCI, an optional update, and your own
   `prod.keys`. You can also select a game directory that Nabbit has
   already imported successfully.
2. Choose an installation directory outside the launcher directory.
   Allow at least 16 GiB of free space for an imported game or 24 GiB
   if you start from a package. Nabbit keeps intermediate files so you
   can resume after a failure.
3. Choose **Prepare / Retry**. The launcher imports the game, compiles
   it, and prepares graphics resources for your GPU. The first run can
   take several minutes, depending on your CPU, storage, and GPU.
4. When preparation finishes, choose **Start Game**. On later launches,
   you can start the installed version directly. Use **Prepare / Retry**
   again if you change the game, update, or driver, or if preparation
   fails.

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

Choose the game language in the launcher or press **F10** and select
**Language and Tools** in the game. The change takes effect the next
time you start the game.

By default, Nabbit stores settings, run logs, and saves in
`%LOCALAPPDATA%\Nabbit`. Set `NABBIT_USER_DIR` to use a separate user
directory. Preparation logs are in the `logs` subdirectory of the installation
directory. Use the launcher buttons to open the log and save directories.
Close the game before backing up your progress.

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

This version is still in development. Testing so far used a GTX 1080.
Other GPUs and the full game still need testing. Completing graphics
preparation alone does not verify a full playthrough.
