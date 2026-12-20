# Game languages

On Windows and Linux, select a language in the launcher or under
**F10 → Language and Tools → Language**. Click the arrows or press
Left and Right to cycle through the choices. Each change is saved for
the next launch.
The game continues while the panel is open, so use the title screen or
press **Pause** first.

**System default** applies when no preference has been saved.
On Windows it follows the display language. On Linux it uses the first
nonempty value of `LC_ALL`, `LC_MESSAGES` and `LANG`. Locale names such as
`zh_CN.UTF-8` and `zh_TW.UTF-8` are accepted. Chinese script tags distinguish
simplified and traditional Chinese. Regional variants fall back to a supported
variant of the same language where available, then US English or the first
supported language.

## Included translations

The launcher's **Game language** selector has a fixed list of the 15
choices below plus **System default**. The F10 panel reads the language
mask from the imported game's `control.nacp` and skips unsupported
choices. The base game (1.0.0) declares all 15 variants in the table.

| Language | Preference code |
| --- | --- |
| English (US) | `en-US` |
| English (UK) | `en-GB` |
| Japanese | `ja` |
| French (France) | `fr` |
| German | `de` |
| Spanish (Latin America) | `es-419` |
| Spanish (Spain) | `es` |
| Italian | `it` |
| Dutch | `nl` |
| French (Canada) | `fr-CA` |
| Portuguese (Portugal) | `pt` |
| Russian | `ru` |
| Korean | `ko` |
| Chinese (Traditional) | `zh-Hant` |
| Chinese (Simplified) | `zh-Hans` |

These use the game's existing text, graphics and fonts. No language pack,
new translation, firmware installation or rebuilding is needed to switch.
Brazilian Portuguese (`pt-BR`) is absent from the launcher and the
base game. The F10 panel offers it only if the game declares support.

## Validation status

Manual checks on December 5, 2026 verified simplified and traditional Chinese
text and a saved preference taking effect after restarting base game 1.0.0.
These checks do not establish that every listed language renders correctly.
The Japanese title's English start prompt was checked against the original
Japanese message resource and is expected. The guest selects Japanese, and
the mode-selection menu renders Japanese text correctly.

The 1.0.2 launcher release was also started in 15 isolated user directories,
one for each language above. Frame-based input reached the mode-selection
menu in every run. Native screenshots were inspected for translated labels,
missing glyphs and clipped menu text; no such problems were found there.
This covers that menu, not all dialogue, subtitles or gameplay.

The automated tests cover supported languages, saved settings and changes
applied at startup. They do not inspect the game's translated text.

## Saved preference

The launcher and the game share `game.language` in `settings.ini` under the
[user directory](../README.md#player-data).
The preference is separate from game saves and applies to all save slots
within that user directory.

The UTF-8 file uses `schema=1`. Set `game.language` to `auto` or a supported
language code. If `game.language` is missing, the game reads the legacy
`language.txt` file in the same directory and keeps it intact. A value
already in `settings.ini` takes priority, even if another process wrote
it during migration. Unrelated settings are preserved.

A missing preference uses System default. A malformed or unsupported preference
also falls back to System default and is reported in the run log.
A successful change replaces `settings.ini` atomically. A failed save
leaves the previous selection intact and displays an error. The run log
records the preference and the effective game language.
