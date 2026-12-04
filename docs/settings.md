# Game controls

## Default controls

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

All buttons and axes clear when focus is lost. Native tests cover combined
movement/actions, opposing directions, walk speed, alternate bindings,
focus changes, shared-memory history wraparound, and deactivation.
Physical controllers and rumble are not connected. Mouse camera movement
and MHGU-specific item-wheel actions are not implemented.
