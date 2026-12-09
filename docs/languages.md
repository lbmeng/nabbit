# Game languages

Set `game.language` in `settings.ini` before starting the game.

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

The game stores `game.language` in `%LOCALAPPDATA%/Nabbit/settings.ini`.
When `NABBIT_USER_DIR` is set, it uses `settings.ini` in that directory instead.
The preference is separate from game saves and applies to all save slots
within that user directory.

The UTF-8 file uses `schema=1`. Set `game.language` to `auto` or a supported
language code. Existing `language.txt` choices are migrated
when the new entry is absent. The old file is retained. An existing new
entry takes priority, including when another process updates it during
migration. Changes preserve unrelated settings.

A missing preference uses System default. A malformed or unsupported preference
also falls back to System default and is reported in the run log.
A successful change replaces `settings.ini` atomically. A failed save
leaves the previous selection intact. The run log records the
preference and the effective game language.
