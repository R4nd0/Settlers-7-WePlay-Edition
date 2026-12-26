# Game language

Players choose the language of Settlers 7 in the launcher under **Settings → Game language**. This is not the language of the launcher, which is set at the top right. The first entry, **As before**, changes nothing.

## What is offered

`tools/installer/game_language.py` lists German, English, Polish, French, Italian, Spanish, Dutch and Czech, each only if this copy has its archive and its texts. Russian is not offered (owner decision, 2026-12-26). `LngEN-US` is not listed: it has the English texts and voices and only two pictures of its own. A player whose game already uses one of these two keeps it with **As before**.

| Language | Archive `Base/BBA/Lng<code>.bba` | Ubisoft, Steam | Gold (`Data/Base/BBA`) |
| --- | --- | --- | --- |
| German, English, Polish | voices and two pictures | yes | yes |
| French, Italian, Spanish, Dutch | two pictures | text only | text only |
| Czech | two pictures | text only | not present |

The texts of all languages are in `Shr.bba` (`Text/<code>/InGame`), with the same keys in every language. For every language except English the game also loads `LngEN.bba`, so a text-only language speaks English. This was read in the program code; nobody has listened to it yet.

## How the game picks its language

| Edition | Source |
| --- | --- |
| Ubisoft History | `Language` of game 11788 in the registry of Ubisoft Connect (HKLM), without it `Default` in `Base/BBA/Language.ini` |
| Steam History | the language Steam reports; `Language.ini` has no effect |
| Gold | `Default` in `Language.ini` |

No edition reads `-lng`. The text in the program is an argument it passes to a helper program.

## How the launcher sets it

The choice is stored in `LocalData/game-language.json`. The launcher writes it into the memory of the game it has just started, before the first instruction (`game_language.chain`, called in `platform_standalone.launch`). The executable's hash selects the places, and the original bytes are compared first. If the bytes differ or the archive has disappeared, the game starts as before and the launcher shows a warning. No game file and no registry value changes.

Changing `Language.ini` instead is not an option: `crossplay_content.Catalog` compares every file below `Base` (Gold: `Data`), including `Language.ini` and all `Lng*.bba`. A changed file would refuse every room.

## Rooms, saves and replays

The catalog checks files, not the chosen language, so its digest is the same for every player. A save made in German opens in a game set to Czech (Ubisoft). A room with two languages chosen here has not been played yet.

## WePlay's own texts

They exist in German and English. The WePlay Online panel reads the game's word for "Color" (`gameLanguage()` in `tools/gold/mixed_lobby_choice.lua`): German and English games get their own language, all others get the launcher's language. No raw keys appear. English for all others would need a changed `Interface.bba` and a new catalog digest.
