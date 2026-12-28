# Modding AI opponents

The built-in opponents use editable XML for economic goals, opening priorities,
attack settings and unit preferences. Each opponent's Lua profile selects a
strategy folder. The native engine evaluates the XML rules and executes plan
types such as `EAI::CPlanPlaceBuilding`.

## Where the AI files are

Look in `Base/BBA/` for History Edition and `Data/Base/BBA/` for Gold. The
paths below are entries inside those archives.

| Archive entry | What it controls |
| --- | --- |
| `Shr.bba` → `Config/AI/<strategy>/Preferences.xml` | Stock targets, preferences for objectives and building upgrades, and strategy variables such as `SuperiorityPref` |
| `Shr.bba` → `Config/AI/<strategy>/Functors.xml` | Engine components and their settings, such as opening production priorities or the general's `Aggressive` and `AttackMode` settings where present |
| `Shr.bba` → `Config/AI/<strategy>/Goals/*.xml` | Decisions and plans for objectives such as building a stronghold, researching technology or sending expeditions |
| `Shr.bba` → `Config/AI/Shared/` | Common preferences, components and goals such as bread production and population growth |
| `Shr.bba` → `Config/AI/*/UnitTrainingPlans/*.xml` | Unit-type preference weights for generals |
| `Interface.bba` → `Script/profiles/ainames.lua` | Profile definitions, including display name, portrait, visibility, default difficulty and strategy folder |

The Lua profile calls `SetAIProfileFolderName` to select its strategy folder.
Look up the visible declaration when a name also appears on campaign variants.
Changing a strategy affects every profile that selects that folder. For example,
Emilia and the regular Ludowig share `MilitaryTradeCleric`.

The [AI XML toolkit](AI-XML-TOOLKIT.md) lists every analyzer, goal element,
plan and preference that the XML can use, and what it cannot express.

[Kingfredo](KINGFREDO.md) is a separate opponent built from local game assets.
His profile defaults to Hard and gives research and trade expeditions greater
priority.

## Regular opponents

| Opponent | Profile key | Strategy folder under `Config/AI/` |
| --- | --- | --- |
| Bishop Mattheusz | `Profile29` | `Cleric` |
| Countess Emilia | `Profile26` | `MilitaryTradeCleric` |
| Country Bumpkin Rupert | `Profile22` | `TradeMilitaryNonAgg` |
| Dracorian | `Profile21` | `ClericMilitary` |
| Druid Mystizia | `Profile28` | `ClericTrade` |
| Field Marshal Ludowig | `Grimhold_Allrounder` | `MilitaryTradeCleric` |
| King Balderus | `Profile4` | `Military` |
| King Konradin | `Profile1` | `Default` |
| Lord Wolvering | `Profile3` | `MilitaryTrade` |
| Maid Marielle | `Profile24` | `ClericMilitaryNonAgg` |
| Princess Loretta | `Profile25` | `TradeMilitary` |
| Princess Zoe | `Profile2` | `TradeCleric` |
| Ramirez | `Profile30` | `Trade` |
| Raspun | `Profile8` | `MilitaryCleric` |

The original catalog also contains 33 hidden campaign variants and placeholders.
See the [AI catalog documentation](AI-CATALOG-UNLOCK.md) for the scope of
WePlay's opponent-selection patch.

## Extract and edit a strategy

Start with a separate game copy and keep its original archive as a backup. From
the repository root, copy that edition's `Shr.bba` to `work/ai-modding/Shr.bba`
and use the [S7Packer 1.2 setup instructions](../tools/s7packer/README.md).

```powershell
./outputs/S7Packer-1.2/S7Packer.exe ./work/ai-modding/Shr.bba
```

For example, open
`work/ai-modding/Shr_Extracted/Config/AI/TradeMilitaryNonAgg/Preferences.xml`.
Find the variable named `SuperiorityPref` and change its value from `1.5f` to
`2.5f`. Keep the filename, XML structure and numeric suffix, then write a new
archive outside the extracted directory.

```powershell
./outputs/S7Packer-1.2/S7Packer.exe ./work/ai-modding/Shr_Extracted/ ./work/ai-modding/Shr-edited.bba
```

Extract the new archive and check the edited value before using it. The
repository's [BBA reader and replacement module](../tools/lan/bba.py) also
supports replacing an existing entry while preserving the original filename
tables. Use `Archive.read(path)` to extract the entry and
`Archive.replace({path: edited_bytes})` to produce the new archive.

For a gameplay comparison, close the game, install the edited archive as
`Shr.bba` in the separate copy and start a fresh single-player skirmish with
Rupert. Use the same map, difficulty, settings and game-turn checkpoints for a
control run with the original archive. Restore the backup when finished.

## How the AI works inside

[AI-NATIVE-REFERENCE.md](AI-NATIVE-REFERENCE.md) describes goals, plans, generals,
victory point goals and the rules for AI mods in multiplayer.

## Verification

The checked Gold, Ubisoft History and Steam History archives contained the same
185 files under `Config/AI/`, including 184 XML files. Their contents matched
byte for byte across the three editions, and the decoded Lua profile
assignments matched.

The repository's BBA module successfully wrote and re-read the example
`SuperiorityPref` edit in all three archive variants. The other AI entries
remained byte-identical. The isolated live attempts stopped at Windows startup
checks before either game launched. The gameplay effect of the example edit,
its behavior on save reload and multiplayer compatibility remain unverified.
