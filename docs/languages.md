# Game languages

Put one of the codes below in `language.txt` before starting the game.

If you have not saved a preference, **System default** follows the
Windows display language. Regional date and number formats do not
affect this choice. Chinese script tags distinguish
simplified and traditional Chinese. Regional variants fall back to a supported
variant of the same language where available, then US English or the first
supported language.

## Included translations

The imported game declares the supported languages. The verified
base 1.0.0 resources contain these 15 language variants:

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
Brazilian Portuguese is supported only for a build whose game metadata supports
it; it is absent from the base 1.0.0 resources.

## Validation status

Manual checks on December 5, 2026 verified simplified and traditional Chinese
text and a saved preference taking effect after restarting base game 1.0.0.
These checks do not establish that every listed language renders correctly.
One Japanese-language run logged `game=ja` but displayed English title text;
the cause remains under investigation. Other translations still need
gameplay validation.

The automated tests cover supported choices, saved settings and deferred
application at startup. They do not inspect the game's translated text.

## Saved preference

The game reads the choice from `%LOCALAPPDATA%/Nabbit/language.txt`.
When `NABBIT_USER_DIR` is set, it uses `language.txt` in that directory instead.
The preference is separate from game saves and applies to all save slots
within that user directory.

The file contains one code from the table, or `auto`, followed by a newline.
A missing preference uses System default. A malformed or unsupported preference
also falls back to System default and is reported in the run log.
Successful changes replace `language.txt` atomically. A failed save leaves the
previous selection intact. The run log records the
preference and the effective game language.
