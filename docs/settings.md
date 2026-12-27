# In-game settings

Windows and Linux both display the settings panel inside the game.
Press **F10** or **Start + Back** on a controller to open the panel
in windowed or fullscreen mode. The game keeps running while the panel
is open. The controls you use in the panel do not reach the game. Press
**Pause** first if you want to freeze the game.

This guide gives the English equivalents of the Chinese control labels.

The panel overlays the game at 30% transparency. On GPUs that support
linear scaling, Nabbit softens the image behind the panel to keep text
legible over moving scenes. The banner shows trees and mountains from
a screenshot of the first course.

| Action | Keyboard | Controller (Xbox layout) |
| --- | --- | --- |
| Switch categories | Tab / Shift + Tab | RB / LB |
| Select an item | Up / Down | D-pad up / down |
| Adjust a value or change an option | Left / Right | D-pad left / right |
| Confirm | Enter | A (bottom) |
| Reset the selected item | Home | X (left) |
| Clear the selected binding | Delete | Y (top) |
| Return to the game | Esc or F10 | B (right) |

Click a category on the left, use the arrows or switches, or scroll
the mouse wheel to select an item. Release a slider to save its value.
In small windows the sidebar shows only icons. The heading on the
right identifies the current category. Click **×** in the top right
to close the panel. Release the controls before resuming play.

Use **Window** to pause or resume the game, toggle fullscreen, or take
a screenshot. Under **Language and Tools**, you can choose the game
language and open the screenshot and log directories. Language and
internal resolution changes take effect at the next launch.

## Input

Nabbit supports four local players. You can assign the keyboard to
any player. Its input combines with that player's controller input.
Additional controllers fill free player slots in order. Disconnecting
one leaves the others in their assigned slots. Use **Configure Controller**
to reassign a device. If the target player already has
a controller, the two devices swap places.

Nabbit pairs the controller GUID with its serial number when available.
If the driver supplies no serial number, Nabbit uses the connection path
instead. If neither is available, it uses the device name with the GUID.
Changing the USB port or driver may cause Nabbit to treat the controller
as a new device. If the driver cannot distinguish identical controllers,
assignments last only for the current connection. The log records this
limitation.

### Default controls

Key names refer to physical positions on a US QWERTY keyboard.
The keyboard and mouse control player 1 by default. These bindings apply
during play and in game menus. In the F10 panel, use **Enter** to confirm
and **Tab** to change categories.

| Game input | Primary | Secondary |
| --- | --- | --- |
| Left stick / D-pad | WASD / arrow keys | None |
| A (confirm) | L | Right mouse button |
| B (jump or back) | K | Space |
| X | I | Left mouse button |
| Y (run) | J | Middle mouse button |
| L / R | Q / E | None |
| ZL / ZR | U / O | None |
| + (pause menu) | Enter | Keypad Enter |
| - | Backspace | None |
| Left / right stick click | Left Ctrl / left Alt | Right Ctrl / right Alt |
| Slow walk | Left Shift | None |
| Right stick directions | Unbound | None |

Press **Q + E** together at the title screen. To run and jump to the
right, hold **D + J** and tap **K**. Use **A** instead of **D** to go left.

Hold **Left Shift** to reduce stick deflection to about half. Diagonal
movement is normalized. The arrow keys send D-pad directions directly.
When multiple devices control one player, their buttons combine and
stick inputs add up to the stick limit. Losing focus releases the inputs.

### Rebinding the keyboard and mouse

Each keyboard and mouse action has two binding slots. Actions include
game buttons, directions on both sticks, and slow walking. Choose the
action and its **Primary** or **Secondary** slot, confirm
**Rebind Keyboard and Mouse**, then press the new key or mouse button. **Esc**
cancels the change. **F10**, **F11**, **F12**, and **Pause** are reserved
for host shortcuts.

Press **Delete** to clear the selected binding. **Reset Item** restores
the default for that slot. **Reset All Keyboard and Mouse Bindings**
restores the table above. A saved keyboard map takes precedence over
the defaults. Reset a single slot to keep the other custom bindings.

### Xbox PC controllers

Nabbit detects controllers at startup and when connected. It can open
up to eight devices for four player slots. A waiting controller can join
a free slot with a button press after the first 500 ms of its connection.
Unplugging it stops its vibration and releases its input.

| Xbox input | Switch input (default position mapping) |
| --- | --- |
| A / B / X / Y | B / A / Y / X |
| LB / RB | L / R |
| LT / RT | ZL / ZR |
| Menu / View | + / - |
| D-pad | D-pad |
| Left / right stick | Left / right stick |
| Left / right stick click | Left / right stick click |

The default preserves Switch button positions. To match button letters
instead, set `NABBIT_PAD_POSITIONAL=0` before launch. Xbox A/B/X/Y then
produce Switch A/B/X/Y unless a saved binding overrides the default.
The default axis dead zone is 3,000 out of 32,767. Triggers activate
above 8,000 and stick-direction buttons activate past 16,000 on either
axis.

Set `NABBIT_PAD` to a case-insensitive name substring such as `Xbox`, or a
hexadecimal `vendor:product` pair, to limit which devices are opened.
For example, set these variables in the terminal used to start Nabbit.

```powershell
$env:NABBIT_PAD = 'Xbox'
$env:NABBIT_PAD_POSITIONAL = '0'
```

```sh
export NABBIT_PAD=Xbox
export NABBIT_PAD_POSITIONAL=0
```

For devices exposing SDL rumble, the game's low/high vibration amplitudes
drive the low/high motors. Each band takes the maximum of the left and right
Switch device amplitudes. HD Rumble frequencies are not reproduced.
Starts and stops are immediate. Strength changes are at least 50 ms apart
(100 ms for devices SDL identifies as wireless), with a minimum change of
3072 out of 65535. Sustained effects renew every 100 ms with a 200 ms timeout.
Rumble stops on focus loss, controller switching, and shutdown. Disconnected
devices are closed, and unsupported actuators are skipped.

### Rebinding a controller

You can bind the controller buttons and both triggers individually to
game buttons. Nabbit saves a separate layout for each device.
Select a device under **Devices → Configure Controller**, then open
**Controller**. The diagram is hidden when no controller is connected.

Nabbit shows a photo of an Xbox 360 controller for recognized Microsoft
Xbox 360 devices. It uses an Xbox One photo for the Xbox One, Elite,
and Series families. Other devices, SDL virtual controllers, and
recognizable Steam Input devices use a generic diagram. Detection relies
on the type and hardware IDs reported by the driver. An adapter that
fully emulates the same hardware is indistinguishable from it.

Use Left and Right to select a game button or click it on the diagram.
The Xbox photo and labels on both sides show the current physical
bindings. Confirm **Rebind Controller**,
then press the desired button or trigger. The settings panel always
uses the physical D-pad for navigation, the bottom button to confirm,
and the right button to go back.

Dead zone and rumble strength changes apply immediately to all
controllers. Each player's input and rumble remain independent.

Modes such as Coin Battle check the player count. If the connected
devices or their assignments do not meet the requirements, the
**Connect Controllers** panel opens and shows the allowed range.
Assign players in order, starting with player 1. A keyboard and a
controller assigned to the same player count as one player.

The game resumes automatically when the count is valid. Press **Esc**,
choose **Back**, or close the panel to cancel the request. The game
stops producing frames while it waits, but the settings panel stays
responsive.

### Testing local multiplayer

Use a copy of a test save. You can test two players with one controller
and a keyboard and mouse. Use enough devices for three or four players
and for testing independent rumble on multiple controllers. Record each
controller's model, connection type (USB or Bluetooth), and player number.

1. Press **F10**. Use Up and Down to select an item and Left and Right
   to change it. With one controller, set **Keyboard Player** to 1,
   select the device under **Configure Controller**, and set
   **Controller Player** to 2. With two controllers, assign them to
   players 1 and 2. The keyboard can stay with player 1. Devices assigned
   to the same number count as one player.
2. Return to the game, select two players and different characters, then
   enter a regular course or Coin Battle. Move and jump with each
   character separately and then together. Check that neither player
   controls the other character and that both inputs register when
   performed together.
3. At a safe point, unplug one player's USB controller or turn off their
   Bluetooth controller while using it. Release all buttons and reconnect.
   Check that movement and rumble stop, the other player's input and
   number stay unchanged, and the reconnected player can continue.
4. Press **F10** and swap the device assignments. Check which character
   each device now controls. With a keyboard and one controller, swap
   **Keyboard Player** and **Controller Player**. With two controllers,
   check both after swapping. Restart with the same connections and
   verify that identifiable devices retain their assignments.
5. Leave only player 1 assigned and select a two-player Coin Battle.
   The **Connect Controllers** panel should open. Connect another device
   or assign the keyboard and existing controller to players 1 and 2.
   The game should resume automatically. Repeat the test and press
   **Esc** to check that you can return to player selection.
6. With multiple controllers, check that the correct device rumbles
   for each player and that rumble stops on disconnection or when you
   switch away from the game. Finish a course and check character
   controls, results, and continued play. Repeat with three or four
   players if enough devices are available.

If something goes wrong, record the steps, player numbers, device
models, and connections. Use **F12** to capture the game image through
the built-in readback and keep the screenshot with the log from that run.

## Audio and window controls

Master volume and background muting take effect immediately. Switching
audio devices takes about half a second. If the selected device
disconnects, output pauses until it reconnects. With **System Default**,
SDL follows the operating system's default output device.

Choose stereo or 5.1 output. The game mixer keeps six channels, and SDL
converts them to the device format. Selecting 5.1 on a stereo device
cannot produce discrete surround channels. Local automated tests check
six-channel ordering, stereo downmixing, and gain. Listening tests on
a physical six-speaker setup are still needed.

**F11** toggles borderless fullscreen. Nabbit saves the window position,
size, and fullscreen state and restores them on the next launch. If the
original monitor is unavailable, Nabbit moves the window back into view.
Maximizing or minimizing the window preserves its normal size.
On Wayland, the desktop compositor determines the final window position.

Press **Pause** or choose **Pause Game** under **F10 → Window**.
Press **Pause** again or choose **Resume Game** in the same place to
continue. Pausing freezes the game clock and audio playback. The window,
settings, fullscreen toggle, and screenshots remain available. Pausing
does not create a save state.

If a save is in progress or a transaction is still uncommitted, Nabbit
waits for it to finish before pausing and displays a message while it
waits.

**Pause on Focus Loss** is off by default. When enabled, switching
to another application pauses the game and switching back resumes it.
Opening the in-game panel does not count as losing focus. A manual
pause stays in effect when the window regains focus. Closing the window
while paused resumes the game so it can process a normal exit request.

**Show FPS / Frame Time** works in windowed and fullscreen modes. FPS
counts frames successfully submitted for presentation. The time in
milliseconds measures the interval between the two most recent
presentation submissions, including waits and scheduling delays. The
counter stops advancing while the window is minimized.

The overlay appears only while the game window is visible, has input
focus and the settings panel is closed. A pending or active pause takes
priority over the counters. During play, the overlay shows the number
of pending shader and pipeline jobs even with the FPS display off.
The count describes only the current queue.

Press **F12** to save the next game frame in the `screenshots` subdirectory
of the user directory. Each filename includes a timestamp, process ID,
and sequence number so repeated captures keep earlier files. The PNG
comes from a Vulkan readback and excludes the settings panel and FPS
overlay. Open the screenshot or log directory from
**F10 → Language and Tools**.

Nabbit stores `settings.ini` in the user directory. The Windows default
is `%LOCALAPPDATA%\Nabbit`. Linux uses `$XDG_DATA_HOME/Nabbit` or, if
`XDG_DATA_HOME` is unset, empty or relative, `$HOME/.local/share/Nabbit`.
For standalone use, set `NABBIT_USER_DIR` to choose another location.
RecompLauncher uses `recompdata/user`.

Nabbit writes settings atomically. If a write fails, the current settings
stay in effect. Game saves are separate, so restoring the default bindings
leaves your progress intact.

## Graphics settings

You can change MSAA, anisotropic filtering, and VSync while playing.
MSAA multisamples 3D scenes whose render attachments support it. Nabbit
reduces the sample count if the GPU cannot use the requested value.
It does not force multisampling on every 2D interface. Anisotropic
filtering improves eligible textures that use linear filtering when
scaled down. Shadow comparisons and point sampling are unchanged.

With VSync on, Nabbit prefers mailbox presentation and falls back to
FIFO. With VSync off, it prefers immediate presentation. The game's
own frame pacing and frame rate limit still apply.

FXAA takes effect immediately on the final SDR image. It detects edges
using brightness, so it also affects text and 2D elements. You can use
it alongside MSAA. Turning FXAA off restores the original sampling
during composition.

Choose an internal resolution of 720p, 900p, 1080p, 1440p, or 2160p.
Changes take effect at the next launch. The native rendering resolution
is 1080p. Higher settings can supersample the image in a smaller window.
Lower settings reduce the number of scene pixels.

Window size is independent of internal resolution. The final image
scales to fit the window. This setting selects a fixed resolution and
does not enable dynamic resolution, FSR, or a high frame rate mode.
