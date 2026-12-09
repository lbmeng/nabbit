# Game controls

## Default controls

**F11** toggles borderless fullscreen on the current display. Holding the
key switches modes only once. The shortcut leaves game bindings intact.

HID publishes a full-size player-one controller through shared memory,
leaving the SDK input reader intact. The keyboard uses SDL scancodes. Key
names below refer to physical positions on a US QWERTY keyboard.

| Switch input | Primary key | Alternate input |
| --- | --- | --- |
| Left stick | W / A / S / D | None |
| D-pad | Arrow keys | None |
| A | L | Right mouse button |
| B | K | Space |
| X | I | Left mouse button |
| Y | J | Middle mouse button |
| L / R | Q / E | None |
| ZL / ZR | U / O | None |
| + | Enter | Keypad Enter |
| - | Backspace | None |
| Left stick click | Left Ctrl | Right Ctrl |
| Right stick click | Left Alt | Right Alt |
| Right stick directions | Unbound | None |

Hold Left Shift to reduce stick deflection to about half for slow walking.
Diagonal stick input is normalized. Arrow keys send D-pad directions directly.

All buttons and axes clear when focus is lost. Keyboard, mouse and gamepad
buttons combine; stick axes add and clamp to the Switch range before their
direction bits are calculated. Native tests cover combined movement/actions,
opposing directions, walk speed, alternate bindings, focus changes,
shared-memory history wraparound, and deactivation. Mouse camera movement
and MHGU-specific item-wheel actions are not implemented.

### Xbox PC controllers

SDL3 handles Xbox PC controllers on Windows. The adapter reuses the pinned
MHGURecomp gamepad lifecycle, selection, mappings, and rumble limiter.
Controllers are detected at startup and on hotplug. Up to eight devices can
be open, with one active device feeding player one; additional local players
are not implemented. Press a button on another controller to select it.
Button reports during the first 500 ms after opening a device are ignored
for selection, matching upstream's protection against stale startup reports.
Disconnecting the active device releases its input and selects a remaining
device if available.

| Xbox input | Switch input (default position mapping) |
| --- | --- |
| A / B / X / Y | B / A / Y / X |
| LB / RB | L / R |
| LT / RT | ZL / ZR |
| Menu / View | + / - |
| D-pad | D-pad |
| Left / right stick | Left / right stick |
| Left / right stick click | Left / right stick click |

The default preserves Switch button positions, so the Xbox face-button
letters differ from the game's prompts. Set `NABBIT_PAD_POSITIONAL=0` before
launch for label mapping: Xbox A/B/X/Y then produce Switch A/B/X/Y.
The default axis deadzone is 3000 out of 32767; triggers activate above
8000, and stick-direction buttons activate past 16000 on either axis.

Set `NABBIT_PAD` to a case-insensitive name substring such as `Xbox`, or a
hexadecimal `vendor:product` pair, to limit which devices are opened.
For example, in PowerShell:

```powershell
$env:NABBIT_PAD = 'Xbox'
$env:NABBIT_PAD_POSITIONAL = '0'
.\build\game\nabbit-game.exe
```

For devices exposing SDL rumble, the game's low/high vibration amplitudes
drive the low/high motors. Each band takes the maximum of the left and right
Switch device amplitudes. HD Rumble frequencies are not reproduced.
Starts and stops are immediate. Strength changes are at least 50 ms apart
(100 ms for devices SDL identifies as wireless), with a minimum change of
3072 out of 65535. Sustained effects renew every 100 ms with a 200 ms timeout.
Rumble stops on focus loss, controller switching, and shutdown. Disconnected
devices are closed, and unsupported actuators are skipped.
