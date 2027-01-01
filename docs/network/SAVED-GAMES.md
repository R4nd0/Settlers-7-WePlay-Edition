# Saved multiplayer games, map variants and castles

Saving and continuing a multiplayer match. First part for players, the rest for developers: how the save reaches the
guests, and which faults of the original game had to be corrected so that a continued match stays in step.

## For players

**Saving.** Only the host saves. The game does it by itself every five minutes of playing time, always into the same
automatic slot. For a save that stays, use **Save game** in the game menu; that does not delay the automatic one.
With Gold as host, save by hand: the automatic save of a shared match is confirmed for the History Edition only.

**Continuing on WePlay Online.**

1. The same player is host again, with the same game copy.
2. Start S7, **WePlay Online**, create a lobby, then **LOAD GAME** on the map page. Choose the save.
3. The others join as usual. Everybody gets the seat with their name; a player with another name gets the first free one.
   The lobby shows who is missing.
4. The lobby shows how much of the save has arrived. When it is there and everyone is **Ready**, the host presses **START**.

**Continuing on LAN.** Everyone presses **Play on LAN**. The host opens **Multiplayer**, **Load game** and chooses the save.
The others join, take their old seats and press **Ready**. The host's **Start** becomes free when the save has been sent.

**Good to know**

- Computer players, teams and start positions come from the save. They cannot be changed.
- Everybody needs the same WePlay version.
- Do not copy a single `.s7s` file to another PC or profile. The list of who played it is not in there for the menu, and the
  game says that the save cannot be loaded in multiplayer. The same goes for old saves from before this feature.
- A match with a Map Forge variant needs that variant on the host. WePlay sends it to the others. If it is missing on the host, the menu says so.
- If a guest loses the connection while the save is being sent, the room ends. Open a new one and load again.

## What is stored

`tools/multiplayer-resume/runtime.lua` keeps, for each save: roles (human, computer), names, teams, start positions, computer
player settings, cooperative mode, map and variant. It writes this into the save and into an index in the profile, tied to
slot, name, date and map. The index is the reliable source: whether the data in the save can be read back after loading is
not settled.

| Slot | Use |
| --- | --- |
| 1000 | the world a guest received; never offered for loading |
| 1001 | automatic save; the original gives it no name |
| 1002 to 1009 | saves by hand |

The timer runs on game time (300,000 ms). It starts again with each world, never catches up on missed saves, and saves only for
the host in a running, undisturbed match. More: [tools/multiplayer-resume](../../tools/multiplayer-resume/README.md).

**Lobby trap.** The original destroys the private table of the lobby page when it closes. A late event that still writes seats
crashes the game. The hook therefore fetches the present table each time and stops when the page or the host role ends.

## Sending the save

The host sends the save in the lobby in pieces of 1 KiB. "Ready" says nothing about it. As long as our own queue is not
empty, the adapter reports "not ready" to the menu (`ReadResumeReadyState`, original `84BEB0`) and refreshes it afterwards. It
never sets the original's ready flag and changes no checksum. A new create or join throws the queue away, even if the game
reuses the same object.

| Part | Ubisoft | Steam |
| --- | --- | --- |
| send function | `EDB300` | `EDA9F0` |
| event constructor / destructor | `84A1D0` / `84A270` | `849FA0` / `84A040` |
| event type | `114DE08` | `114C3AC` |
| manager type | `11404F0` | `113EA18` |
| receiver patch | `ED2468` | `ED1B58` |

**LAN:** eight pieces per 20 ms at most, but only once per menu frame. With slow menu frames the rate falls:

| Menu frame | Model, 21 MiB | With `-ResumeCatchup` |
| --- | ---: | ---: |
| 20 ms | 53.7 s | 53.7 s |
| 63 ms | 169.3 s | 53.8 s |
| 125 ms | 335.9 s | 84.0 s |

Real games on one PC took 169.3 s, and 54.7 s with catch-up. `-ResumeCatchup` in `native/build.ps1` allows up to 32 pieces per
frame. It is **off**: one run with it stopped in the world. That was the terrain fault below, which also happened without it, and
repeats with both settings went on; nobody has qualified it for a release since.

**WePlay Online:** the room takes the pieces for its own channel, so the brake protected nothing and cost 80 to 95 s. Now the
whole queue is taken, at most 30 ms per frame (`resume_room_capture`), and joined into packets of up to 8 KiB. In the game
(lab run 15) the slowest guest had the save after one second.

## Faults after loading

### Terrain search that never ends

**Seen:** the world appears, then the host stands still with one core at full load, and the guest waits.

**Cause:** a computer player searched a building place with an angle of about 1.2e28 degrees. The x87 sine and cosine do not
reduce such numbers, the corners land at 1e29, and the search runs over a gigantic area.

**Fix:** `terrain_angle_bridge.inc` at `717807` (Steam `717517`): a finite angle of at least 2^63 degrees is reduced modulo 360 with whole
numbers. Ordinary angles stay bit by bit. The status line `local-ai-terrain-angle-reduced` shows that it was needed. It is a
safety net; the source of such angles is the next point.

### Workshop search with random angles

**Seen:** desync soon after loading, on one save always at the same turn (loaded 1200, desync 1628).

**Cause:** `EAI::CPlanPlaceWorkshop` has seven angles (object +60). Neither the constructor nor the save writes them; only a **new**
search sets them to 0, 30, 60, 90, 120, 150, 180. A search that was running when the game was saved goes on with whatever was in
memory, different on each PC. The random numbers are still equal then, so they do not show it.

**Fix:** `workshop_angles_bridge.inc` at the factory call `9BF23C` (Steam `9BEFCC`; type `1159F00`) runs the original constructor and then fills in
the seven angles. Nothing else of the search is touched. Checked with real games on one PC: 600, 550 and 600 common turn
checksums, all equal, with and without NEO logistics.

**Rule:** a value that only a "new" path sets is a suspect whenever a match breaks after loading.

## Multiplayer map variants

Map Forge variants ("templates", `<profile>/MapForge/<map path>/<name>.s7s`) in multiplayer had three faults:

1. **The name got lost.** The original getter returns a pointer into a string that it has just destroyed. Up to 15 bytes the
   text is on the stack and is overwritten; a longer name often survives by luck. The host then played with 25 victory
   points, the guest with the standard 6. **The turn checksums were equal all the same.** Fix: `map_template_bridge.inc` at
   `ED7B97` (Steam `ED7287`) hands over a copy that lives long enough.
2. **Saves with a variant were refused** by the load menu. Now it checks that the host has the variant, and passes its name on.
   A Gold host opened such a save with the standard rules. It now keeps the name of the variant for each save in its settings
   (`weplayMapRules`, by slot and date). For a Gold save from before, the name is unknown.
3. **The file never reached the others** (up to rc4.23-dev.3). In a room the guest loaded the standard rules: 7 points to win
   against the host's 11, and the room ended at START after about three minutes. Now the launchers pass the file on:
   - **Room (LAN or public lobby):** the host's lobby page reports the variant before the map (`weplay:rules:`), the host's
     launcher sends the file before the start message, the guest's launcher stores it, and the guest's menu loads the map with
     it. It reads the name in the line `#v|` of the lobby snapshot. Code: `tools/installer/map_rules.py`. An own file of the
     same name stays; the host's gets a number. If the file cannot be read or stored, nobody starts with other rules.
   - **Play on LAN:** here the games talk directly, so the launchers of the group keep their variants alike while the game
     runs (TCP 9115, members only). Of two files with one name the newer one gets the name on every PC, the other one stays
     beside it with a number. Code: `tools/installer/lan_rules.py`.

What follows:

- Equal checksums do not prove equal rules. Compare the needed points on both sides, and test with a name of at most 15
  bytes; 18 bytes did not show the fault.
- The same name does not prove the same content. Different files under one name gave unequal rules or a guest that hung.
- After loading, `UsesMapForgeTemplate` is false on the guest and true on the host. That is normal.
- A save that has already lost the name cannot get it back.

## Multiplayer castles

The original gives every player an empty castle in multiplayer. WePlay puts in the one chosen in Castle Forge and sends it to
the others. `CastleWirePrototype` in `native/build.ps1` is on by default.

**Way:** the guest adds its castle to the original join message; the host ties it to the real sender and passes it on with
the player data. There is no new connection.

| Ubisoft | Steam | Use |
| --- | --- | --- |
| `ED9B73` | `ED9263` | make the local player with castle |
| `ED201F` | `ED170F` | build the join message |
| `113F5FC`, `113F600` | `113DBA8`, `113DBAC` | write and copy it |
| `ED23F4`, `ED2411` | `ED1AE4`, `ED1B01` | host: read it and tie it to the sender |
| `668365` | `667F45` | player data field |

**Format** (`castle_wire.h`), all little-endian: u32 `32433753` ("S7C2"), u32 number of parts, type (u32 length, text), u32 number
of names, names, then per part three u16: name, parent (`FFFF` is the root), slot. Limits: 2048 bytes, 512 parts, 128 bytes per
name, slot up to 1024; letters, digits, `_`, `-`, `.` and no `..`; a parent comes before its children. Profile and castle names are
not sent.

Rules that came from faults:

- **The own castle takes the same way as the foreign ones.** Once the owner kept its castle name, and a castle that was too
  large, while the others had neither. Now a too large castle is empty for everybody.
- A delayed join message keeps its own castle, not the one of the latest message.
- Player number 0 is valid and is not "empty".
- Changing the format breaks matches with other versions; the adapter is part of the network ID.

Seen on one PC in both directions between Ubisoft and Steam with castles of 106 and 25 parts. Very large castles were not
tried.

## Old alliances from an earlier lobby

The long search after a castle desync ended elsewhere, and the cause can come back in any code that sets teams.

**Fault:** a player first opened a lobby where two computer players were allied, left it, and joined another host without
restarting. The guest took the new team numbers but **kept the old alliances**. The match broke much later
(first different checksum at record 4777).

**Cause:** the lobby stores the team number only. The alliances are lists of their own.

**Fix:** `lobby_team_bridge.inc` at `ED9D26` (Steam `ED9416`) calls the game's own team function (`586720`) instead of the plain store (`586310`), also when
the number is the same. It touches only the preparation data, never a running match or a replay. The failing sequence then ran
with 17,987 equal checksums.

**How it was found**, useful for the next desync:

- Get the replay **and** the desync save from both PCs. One side alone shows only its own world.
- Compare the start data in the replays first. Here the alliances already differed there.
- Then change only that one thing in a replay and play it: the other PC's world came out, down to a few expected bytes.
- The local/remote role of computer players differs between host and guest. That is normal.
- The checksum covers random numbers and some counters, not the whole world.

## Open

- Whether the metadata in the save can be read back, which would allow copying a save to another PC.
- Saves over a real LAN or the Internet, and very long matches after loading.
- Map Forge variants with "Play on LAN" on two real PCs.
