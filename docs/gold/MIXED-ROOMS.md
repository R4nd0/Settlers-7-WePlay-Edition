# Mixed rooms: Gold, Ubisoft History and Steam History in one match

How a room with mixed editions is built, prepared, started, saved and loaded again, with the addresses and formats the native adapter uses.
State: rooms with every edition as host, computer players, save and reload work and are shipped. The live design of open rooms (join, leave, repair, late bind) is in [OPEN-ROOMS-PLAN](../OPEN-ROOMS-PLAN.md). What makes copies drift apart is in [DESYNC-AND-CRASHES](../network/DESYNC-AND-CRASHES.md).
Related: [HISTORY-BRIDGE](HISTORY-BRIDGE.md) (event bridge and arithmetic), [TRANSPORT](TRANSPORT.md), [EDITION](EDITION.md) (Gold itself), [release gate for reloads](../RC4-RELOAD-RELEASE-GATE.md), [saved games](../network/SAVED-GAMES.md) (History rooms, players' view).

All addresses assume the preferred image base `0x400000`. "U" is Ubisoft History, "S" is Steam History. Every address is guarded: the adapter compares the executable fingerprint and the original bytes before it touches anything.

## Rules that hold everywhere

1. **The original game decides.** The adapter relays original events and reads the result back. It never invents a turn, a checksum, a Ready or a start.
2. **A return value is no receipt.** A consumer that returned, or a map that already matches, proves nothing. A receipt needs the exact event bytes, the same owner, session and cache, and a readback that shows the wanted state.
3. **Four numbers that are not the same:** transport slot, edition, map slot, native connection ID (CID). Never derive one from another. CID 0 is valid in History; "none" is `0xffffffff`. A CID is no principal ID, no player slot and no Storm GUID.
4. **Never copy local references between engines.** Catalogue numbers, pointers and CIDs are translated or resolved by name on the receiver.
5. **Every room frame carries the authenticated sender slot.** Delivery to several members is checked for all of them before the first copy is queued.
6. **Preserve the original event object.** A held or forwarded event is copied; the original send is never replayed later with a borrowed pointer.
7. **Every wait has a limit,** and a clock that runs backwards or a duplicate, late or unknown answer ends the step.

## Room and transport

A room has 2 to 8 seats at the transport. The editions may repeat and any edition may host. The original maps have 2 to 4 seats, new maps up to 8; the game itself takes no more than 8 players.

The limit 8 stands in one place per language: `CrossplaySeats::Maximum` (`native/crossplay_seats.h`) and `MAX_MEMBERS` (`tools/installer/lobby_directory.py`). Everything else counts the seats of the map. A lobby opened from the running game starts with 8 seats and keeps as many as the host's map has castles. The parts with a fixed 4 or 2 that remain belong to the older way for two members and are not used by rooms.

Every member sends each turn frame to every other member, and the host PC's broker passes the guests' frames on. With 8 people the host PC sends 49 frames per turn, with 4 people 9.

New maps lie in `WIPMaps\Skirmish`, the original ones in `Maps\Skirmish`. Both are accepted, also in saves.

| Part | Where |
| --- | --- |
| Room broker, WPX2 | `tools/installer/crossplay_room_broker.py`, `Channel::StartRoom` in `native/crossplay_channel.cpp` |
| Older service for two members, WPX1 | same bounded socket code |
| Native admission of a room | `RoomLobbyAdmission`, `native/crossplay_admission.cpp` |
| Lobby, setup, save, world of a room | `native/crossplay_production_room_*.inc`, `crossplay_production_world.inc`, `crossplay_production_resume.inc` |

**WPX2.** Header: magic `WPX2`, version 2, kind, 16-byte session, sequence, source, slot, 0, length. HMAC-SHA256 with one key per member. Members are bound on `127.0.0.(slot+1)`. The "connected" body holds count, host slot, viewer, 0, generation (4), content digest (32), then for each member edition, slot, logical slot, 0, 16-byte identity, native identity and projection. The host is the first logical slot.

**Several copies on one PC.** Each process needs its own name for the game's instance mutex. The lab changes it in memory only. Without that Steam History stops with a "single instance" message.

**Build switches.** `native/build.ps1` and `native/build_gold.ps1` take `-CrossplayRoom`; `-CrossplayRoomLobbyLab` and `-CrossplayRoomWorldLab` are the lab steps. Gold also needs `-LocalSimulation`. Component checks are `native/build_crossplay_group.ps1`, `build_crossplay_reverse.ps1`, `build_crossplay_resume.ps1`, `build_crossplay_production.ps1`, `build_crossplay_neo_snapshot.ps1` and `build_crossplay_logistics.ps1`, each with `-OutputDirectory <fresh folder>`. Images that pin fixed game addresses are only built there, never run on their own.

## Admission and roster

Each member first opens its own original lobby. The members then exchange their original participant event and castle strings. The receiver keeps its own CID; every remote member gets a local route. Gold uses numeric aliases. History uses candidate CIDs that count only after the original roster was read back and all members acknowledged it.

Roster frame `S7GROST\1` (`native/crossplay_group_roster.h`):

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 8 | magic |
| 8 | 16 | room |
| 24 | 4 | generation |
| 28 | 32 | content digest |
| 60 | 1 | member count |
| 61 | per member | peer 16, edition 1, map slot 1, name length 1, name up to 64 printable ASCII, castle digest 32 |

The host comes first, the others follow in map-slot order. A gap is a computer player or an unused seat.

| Wait | Limit |
| --- | ---: |
| Hello / receipt / own native lobby / roster | 90 s / 60 s / 120 s / 30 s |
| Answer of a room member | 30 s |
| One acknowledgement barrier (own challenge and purpose: admission, setup, NEO, world, save, reload) | 10 s |

## Preparation rows

The game keeps 25 rows with the lobby players. All later steps read or write these rows. Source: `native/crossplay_ai_preparation_source.h`.

| | Gold | Ubisoft | Steam |
| --- | --- | --- | --- |
| Manager pointer | `0x10f834c` | `0x13a5218` | `0x13a2300` |
| Manager vtable | `0xf51af0` | `0x113ae54` | `0x113939c` |
| Getters | `0x5b2d50`, `0x5b2830`, `0x5b2950` | `0x5473a0`, `0x546cc0`, `0x546e90` | `0x5469f0`, `0x546310`, `0x5464e0` |
| Row size | `0x5c4` | `0x5a8` | `0x5a8` |
| Player count offset | `0x9078` | `0x8db8` | `0x8db8` |
| Buffer stride | `0xd4` | `0xc4` | `0xc4` |
| Getter / writer row pointer in the buffer | `+0xa0` / `+0xa4` | `+0x94` / `+0x98` | `+0x94` / `+0x98` |

The setup is double buffered: `manager[4]` is a mode flag, buffer = manager + ((flag-1)&1) * stride. Read only while getter and writer rows are the same. The History container is `0x8dc0` = 36,288 bytes.

| Row offset | Field |
| ---: | --- |
| `+0x18` | ProfileName, a reference into the local profile catalogue |
| `+0x1c` | name, 16-byte CString (data, capacity, length, extra) |
| `+0x2c` | colour |
| `+0x58` | start position |
| `+0x5c` | network slot |
| `+0x60` | controller: 1 unassigned, 2 prepared, 3 claimed |
| `+0x64` | kind: 1 human, 2 computer, 4 neutral or closed |
| `+0x68` | team |
| `+0x6c`, `+0x70` | difficulty, peaceful |
| `+0x55c` | castle |

`+0x18` was first taken for a participant identity. That was wrong: a value from the other engine made Gold's original serializer raise its CBase exception.

| Row operation | Gold | Ubisoft | Steam |
| --- | --- | --- | --- |
| Prepare | `0x9dfec0` (config EDX, row EAX) | `0x5869a0` | `0x586460` |
| Claim | `0x9dff10` (config ECX, row AL, one stack argument, callee cleans) | `0x586a10` | `0x5864d0` |
| Release a player who left | `0x9dff50` | `0x586a50` | not listed here |
| Set profile reference | `0x5b1f90` | `0x546440` | `0x545a90` |
| Set name | CString copy `0x415ef0` (also `0x416590`, reserve `0x415f50`) | `0x546450` | `0x545aa0` |
| Slot / kind of a closed row | `0x5a8e00` / `0x5b2000` (value ECX, row EAX) | | |

The History functions are `__thiscall`. The release does not clear the name, and neither does closing the seat.

Other objects:

| Object | Gold | Ubisoft | Steam |
| --- | --- | --- | --- |
| Backend pointer; session = backend `+0xa4c` | | `0x1379e14` | `0x1376f04` |
| Session vtable (own CID `+0x20`, host CID `+0x24`) | | `0x113fe90` | `0x113e3ac` |
| Transport send | `0xa4e430` | `0xedb300` | `0xeda9f0` |
| Its three observed calls | `0xa4e4ad`, `0xa4e4c1`, `0xa4e487` | `0xedb3ec`, `0xedb3fe`, `0xedb352` | `0xedaadc`, `0xedaaee`, `0xedaa42` |

Profile catalogue: from the global object (`0x10f835c` in Gold, `0x13a5214` in Ubisoft, `0x13a2304` in Steam) at `+0x188` in Gold and `+0x148` in History; its table is at `+0xa6c` and `+0x9e8`. Session cache: map `+0x24`, save `+0x34`, slots `+0x44` (slot data at `+0x48` in Gold), resident save stream `+0x1c`; 8 slots of `0x18` bytes.

## Session configuration

Class `0xbcffb9e9`, type `7|25<<16`. Codec: `native/crossplay_session_config.h`.

| Part | Content |
| --- | --- |
| 0..12 | class, type, sender CID, byte 1 |
| 13.. | map, then save: `Str_`, length with the final 0, text |
| next 4 | slot count, always 8 |
| 8 x 11 bytes | Ready `+0`, slot number `+1`, privacy `+5`, station CID `+6`, state `+10` |

| State | Meaning |
| ---: | --- |
| 0, 1, 5 | not taken; Ready 0, slot number `0xffffffff` |
| 2 | closed; Ready 1 |
| 3, 4 with a station | human |
| 4 without a station | computer player; Ready 1 |

Only the sender and the station CIDs are translated. Ready, privacy, state and map stay byte for byte. History shows station 0 and host Ready 0 in its own cache after it consumed the event; only the observed host Ready is projected into that view.

- Steam's host constructor is `0x83fd90`: output in ECX, five stack words that the callee cleans (unused, source, map, save, slots).
- **History takes the map from this event but not the seats.** Each seat goes through `CChangePlayerSlotEvent` (class `0xd32e9949`, type `7|55<<16`; 54 open, 55 closed, 57 computer), one at a time. The branch for an open seat is at U `0x841201`, S `0x840fd1`.
- Gold's configuration consumer closes seats itself, before any single "closed" event. It therefore has its own receipt (`crossplay_closed_config_receipt.h`).
- The answer to a configuration must arrive within 10 s: `S7RCFG\0\1` offer, `S7RCFG\1\1` applied, `S7RCFG\2\1` committed.

## Choices of the host

**NEO Logistics.** The frame `S7NSEL\0\1` (120 bytes) binds the peers, the feature mask, a revision, on/off, the content digest and a hash of the configuration with CIDs and human Ready normalised. The choice is frozen after a guest is Ready. Before the world starts, `S7NEOA\0\1` (152 bytes) confirms it again. Mixed rooms use mask 115 (51 in rc4.23-dev.1, 19 before NEO7); peers with different masks do not start:

| Feature | Bit | Mixed room |
| --- | ---: | --- |
| FIFO | 1 | yes |
| Intent | 2 | yes |
| Distance | 4 | no |
| Pickup | 8 | no |
| Priority commands | 16 | yes |
| Scarce goods | 32 | yes |

**Scarce goods** (`crossplay_logistics_scarce.h`, shared rule in `neo_scarce_goods.h`). When a finished good was found for a workyard that lacks other goods as well, the request steps back while a request of the same player for the same good belongs to a workyard that lacks less. After 3,000 turns it no longer steps back. A mark set by hand decides first. The rule applies to every player of the match, reads the world only and uses the marks and the turn of the shared ledger, so every edition answers the same.

| Place | Gold | Ubisoft | Steam |
| --- | --- | --- | --- |
| after the own storehouse | call at `0x94942E` | call at `0x7A7D57` | call at `0x7A7B27` |
| after all other finished goods | in our local choice (`gold_startup.cpp`) | `0x7A7DCD` | `0x7A7B9D` |

Gold calls its first place only for requests with a parent. Requests without one are searched in `LocalTaskChoice`, which asks the rule there too. The hooks go in with the other NEO hooks of the room and are taken out when a late-bound room is left (`Step::Scarce` in `crossplay_room_hooks.h`).

**Colour, team, position.** The host's native lobby is the truth. It sends `S7ROPTN\1` with 8 seats of three values; a guest sends its wish as `S7ROPTN\2`. The neutral team travels as `S7NTEAM\1`.

**Names and profiles.** History treats a human row without a name as an open seat and keeps START disabled, so the remote name is set from the admitted participant. The original Confirmed consumer overwrites the guest's profile reference. The adapter records the choice before that and restores it with the original setter within 10 s. The host sends the catalogue *names* (`S7HPROF\1`, for example "Default"), and the receiver must find exactly one existing entry.

**Match settings.** A flags value and a template are applied. A template that is not empty has not been seen in a mixed game.

## Computer players and closed seats

- A computer player may sit on any seat from 2 on, also between two humans (`native/crossplay_room_ai.h`).
- The original profile event has class `0x1056e082`, type `7|57<<16`, 21 bytes. In History it only sets the seat state. It does not fill the row: without more work History keeps an unassigned slot, the default difficulty and another profile.
- `S7AIPRF\1` and `S7AIPRE\1` carry slot, profile, difficulty, peaceful and a digest of the original name and profile definition. The receiver checks that digest against its own catalogue before it writes the row.
- Gold: the row must already have the native computer kind before the original Lua profile method copies name and home team.
- **Closed seat = slot number, controller 1, kind 4, empty name.** The values the host's rows still hold for closed seats travel as `S7RSEAT\1`.
- START moves closed seats to a team that no player uses. Guests must get that team too. Otherwise the ally lists, and with them the setup root, differ.
- If the closed rows are missing, `LogTaskCount` is 122 instead of 130 and the match drifts in turn 1.

## Ready

Class `0x42102439`, type `7|29<<16`, 13 bytes.

1. A guest's event is only a wish. The host's original consumer decides.
2. The host reads its result back and sends it as `S7RSTAT\1` (50 bytes; revision at 44, host at 48, guest at 49).
3. Only this observed state reaches the guests.

A guest's Ready changes only that guest: its cache entry and its row. Host cache 1 with host row 0 is normal.

**Gold as guest needs a hold.** Gold's SDK keeps its own slot 1 and toggles a private Boolean, so the bit it sends (0 to 1 or 1 to 0) says nothing and is dropped. Hold sites are `0xaa8198` (toggle, inside `0xaa80e0`) and `0xaa8272` (clear, inside `0xaa81c0`). A clear that follows the player's own option change, continuation `0xaa8277`, is not a click.

**Gold as host** clears its own Ready at every colour, team or position event of another player (`0xa536d0`, `0xaa81c0`). `RestoreRoomHostReady` puts it back.

Measured with a Gold guest at a History host: host result after 32 ms, Gold readback after 31 ms, from click to readback 312 ms.

## Start

Class `0x8bf00ae9`, type `7|7<<16`, 21 bytes; vtable Gold `0xf555e4`, U `0x113f2d8`, S `0x113d7f8`.

1. **Hold.** The host's original START runs; its send is held and the event copied. In History this is the call at U `0xec801d` in `0xec7f70`, S `0xec770d` in `0xec7660` (method body 208 bytes, site bytes `8b 50 14 ff d2`, callee cleans 20 bytes). In Gold only the send of a fresh start is replaced. A second START during the hold is dropped.
2. **Offer again.** The original START closes open seats before it sends, so the configuration has changed. The host offers the closed roster and the teams again.
3. **Setup root.** Both engines can write the complete setup. The host sends it as `S7ROOT\0\1`: header 92 bytes, blocks of 16 KiB, at most 128 KiB. The guest's own writer must give the same bytes. `S7RROK\0\1` says "applied", `S7RROK\1\1` "committed". The root is compared once more at the commit.
4. **Checkpoint and barrier.** `S7CKPT\0\1` (120 bytes) binds one short interval, then `S7WRED\0\1` (ready) and `S7WQUE\0\1` (queued), 112 bytes each.
5. **Dispatch.** The original start event enters each native queue once. "Queued" means that the local send returned. It does not mean that the world is loaded.

| Wait | Limit |
| --- | ---: |
| Held start, setup, barrier | 10 s each |
| From queued to started | 30 s |
| Loading the world | 10 min |

**One flag may differ.** Some maps (Twin Peaks, Throne of Tandria) set a flag in the host's map screen: root `+0x58` in History, `+0x64` in Gold. The room configuration does not carry it. The guest serializes its root with both values and keeps the one whose digest the host announced (`crossplay_room_root_flag.h`). Any other difference ends the room.

**A menu has a world, too.** With the 3D menu the replay clock already runs in the menu. The NEO ledger must wait until the clock is back at turn 1, or at the saved turn. With the simple menu (`-noMapInMainMenu`) the clock stands on 1. The arithmetic corrections and NEO act only in the owned match world (`NeoWorldReady`), also when NEO is off.

## Events in the running world

One ordered inbox per member. A turn end must never overtake a command. Sequences run per sender and kind. Only CIDs change; turn and checksum stay bit for bit.

| Frame | Class | Type | Native bytes |
| --- | --- | --- | --- |
| `S7LPROG\1` loading progress | `0xe1d414c9` | `7\|10<<16` | 17 |
| `S7TBAT\0\1` turn batch | `0x02729889` | `7\|9<<16`, inner `7\|8<<16` | 21 + 29 x n, n up to 64 |
| `S7DTUR\0\1` desync turn | `0xe972b5a9` | `7\|12<<16` | 17 |
| `S7LTUR\0\1` last turn known of a leaver | `0x073a06f9` | `7\|16<<16` | 21 |
| `S7BUIL\0\1` building | inner `0x63a02a69` | `7\|11<<16` | 47 |
| `S7ROAD\0\1` street | inner `0x0bf3c089` | `7\|11<<16` | 47 |
| `S7PRIO\0\1` priority | inner `0x18904619` | `7\|11<<16` | 35 |
| `S7LOGC\0\1` every other command | `0xdda00d09` | `7\|11<<16` | 23 to 16,384 |

For `S7LOGC` the receiver decodes the command, writes it again and demands the same bytes. The comment "rooms of one edition only" in the priority and command codecs is out of date: storehouse orders between Gold and History worked in a mixed lab run.

### A guest leaves the running match

The original game takes a leaver out of the match and gives his seat to an AI, in every copy at the end of the same turn. A room does the same:

1. The broker (`OpenRoomBroker._drop`) closes only the leaver's connection and sends the others frame kind 7 with his slot, after his last event. The room stays open, also when only the host remains. When the host leaves, the room ends as before.
2. The channel puts the departure into the ordered inbox and refuses anything later from that slot.
3. The adapter lets his last turns be taken in (250 ms without a change), then hands the original "participant removed" event to the started session (`RoomLobbyAdmission::Depart`).
4. The game answers with `CLastKnownTurnInfoOnPlayerLeaveEvent`: the last turn this copy has from him. `native/crossplay_leave_turn_codec.h` carries it to the others. Only the sender's connection id changes on the way; the leaver is named by his place on the map, and a member may only name somebody who has left.
5. When all remaining copies have named the same turn, each takes him out at that turn. The turn update then sees a capital whose human owner is inactive and creates the AI.

All copies must have received the same turns of the leaver. The broker sends his frames to all members in one order, so this holds unless a member's own connection breaks as well. If two copies name different turns, the game asks for the missing ones with events that have no codec: the match then stops, it does not diverge.

Before he goes, a game also names the last turns it knows of itself and of everybody else. The adapter takes these messages and ignores them: only a turn about somebody who has left counts.

**The leaver's player row** (offsets in the row of `0x5c4` bytes) differs by host, seen in saves of real rooms:

| Host | Kind `+0x64` | Controller `+0x60` | Player number `+0x5c` | Profile `+0x18` |
| --- | --- | --- | --- | --- |
| Steam | 2 (AI) | 3 (person) | his seat | the account of the one who left |
| Gold | 2 (AI) | 1 (AI) | -1 | an AI profile (29 in the save examined) |

Gold does this in `0x9dff50` as soon as he is gone, so for a few turns the row is a person (kind 1) without a number. Gold's check before every turn (`NetworkLocalReadyAllowed`) therefore accepts both forms, but only on the seat of somebody who has left. It used to end the process. When it refuses now, `native-status.txt` gets a line `crossplay-gold-turn-refused-n…` with the number of the check and the row.

**Saving afterwards** works. The save lists the seat as an AI, a guest cannot take it, and every copy accepts both forms (`crossplay_saved_ai.h`, `crossplay_saved_players.h`).

**Played** on 2026-12-28 and 29, three editions and one AI on one PC over loopback, Twin Peaks:

| Host | Who leaves | Result for the rest |
| --- | --- | --- |
| Steam | Gold, seat 3 | AI on the seat after 2 s, 1,802 turns, equal checksums |
| Gold | Ubisoft, seat 3 | AI after 2 to 3 s, equal checksums; save at turn 915, new room, load, on to turn 1,648 |
| Steam | Gold, seat 3 | the same with save and load, turn 919 to 1,672 |
| Ubisoft | Steam, then Gold | AI on both seats, the host alone plays on to turn 3,437 |

Not played: somebody leaves while the match is still loading, two leave at the same moment, a connection that breaks instead of a menu exit, two PCs.


## History as host, Gold as guest

This is the reversed role. It needed these extra parts, all of them in the shared code now:

- the closed-seat receipt of Gold's own configuration consumer;
- the name and profile handling above;
- the Ready hold, so an old Gold build cannot be the guest;
- a start hold in History instead of in Gold;
- for a saved match a different rule for requests, see "Requests after loading".

**Leaving.** The Storm session's metadata update can run after the SDK session is gone. That ends in a pure virtual call or a null access. `crossplay_history_sdk_cleanup.h` skips the update only when the SDK session is really absent. Steam: call `0xed1e33`, wrapper `0xed1e20` (30 bytes), method `0xed61a0` (335 bytes), context getter `0xed6c40`, context `0x1376f04`. Order: retire the observers, original leave, shutdown.
Tried without success: a direct shutdown, leaving out the presence update, treating the context as an object with a vtable (its first word is none).

**A guest leaves a running match.** Gold's Ready observer must still recognise the authenticated rows while the world is torn down, but only read. Before that change Gold failed, because its original Ready call was refused after the native room had ended.

## Save transfer

The transferred stream is the uncompressed `SaveGame.s7` member, not the archive. The guest stores it as `Savegames/MPSave`. Host slots: `s1000` received, `s1001` autosave, `s1002` to `s1009` manual.

**Checkpoint:** digests of content, setup, file and NEO state (32 each), logic turn, replay turn (= logic turn + 1), size (80 bytes to 64 MiB), features, on/off. It is 148 bytes long and sits at offset 40 of the 196-byte context header, after magic, local and remote ID. The sequence follows at 188, the length or value at 192.

| Frame | Native class, subtype | Purpose |
| --- | --- | --- |
| `S7RSAV\0\1` | | room offer: this save, this roster |
| `S7RREQ\0\1` | `0x433d4ea9`, `0x23` | request, 13 bytes |
| `S7RINF\0\1` | `0xa3872159`, `0x25` | file information |
| `S7RFIL\0\2` | `0x7e56fc59`, `0x24` | file block; native header 25 bytes, length at 13, total at 17 |
| `S7RCRD\0\1` | | credit for the sender |
| `S7RNEO\0\1` | | saved NEO state, blocks up to 32 KiB |
| `S7RADM\0\1` | | admission: 1 prepared, 2 queued |
| `S7RSRDY\1` | | Ready of a saved room: 1 request, 2 observed, 3 room observed, 4 room applied |
| `S7RSTA\0\2` | | start |

| File event | Gold | Ubisoft | Steam |
| --- | --- | --- | --- |
| Vtable | `0xf4e1e8` | `0x114de08` | `0x114c3ac` |
| Destructor | `0x99c100` | `0x849f30` | `0x849d00` |
| Clone | `0x99c0a0` | `0x849ee0` | `0x849cb0` |

- **Double free.** A clone of the file event shares its payload pointer. If both objects are destroyed, the game ends with `0xc0000374`. The queued clone keeps the allocation; the pointer in the factory object is cleared before it is destroyed. `tools/gold/verify_resume_ownership.py` checks clone and destructor against private images.
- **Speed.** Gold sends blocks of 8 KiB, History of 1 KiB (about 3,000 against 23,683 packets for the same world). A room now captures the whole native queue, merges small pieces up to 8 KiB and allows 256 packets without credit; the pair path allows 32. A guest waited 80 to 95 s before and about 1 s after.
- A credit only paces the transport. It is not a receipt of the game.
- The resident stream is hashed after the transfer and once more at the start.
- A transfer that stands still for 120 s ends the room. Ready after the transfer has no time limit. The work per 20 ms tick is limited to 8 ms.
- The NEO state is parsed as data. Lua from a save is never executed. The host's file is leased without writers while it is read (`crossplay_resume_source.h`).

## Loading a saved match

**Who sits where.** `crossplay_saved_players.h` reads the 25 saved rows (prefix version 8). Kind 1 with controller 3 is a human. The table ends with one row of kind 8 per seat of the map: 21 to 24 for four seats, 17 to 24 for eight. A person gets the seat with the same name, everybody else the first free one. The offer appears only when all human seats of the save are taken. Teams, computer profiles, difficulty and "peaceful" come from the save, not from lobby defaults. Gold shows saved computer players as state 4 with Ready 1.

**Start.** `SessionStarted` can arrive without a save name. The menu script then asks the native context and calls `StartMPSaveGame` with the slot number. Otherwise a fresh map starts.

**Requests after loading.** After loading, Gold resets `CRequestTask` (vtable `0xf4c684`) in both passes of its logistics postload: 107 calls for 93 tasks in the examined save. History leaves this class out. The result was a different checksum in turn 0 (100 tasks in Gold, 126 in History, 26 of them saved requests of group 9). `crossplay_gold_resume_postload.h` keeps the saved request, only for tasks that match the save, only at these sites:

| Gold site | Purpose |
| --- | --- |
| `0x94688a` | end of the task serializer: remember the saved request |
| `0x8ad730` | start of a logic turn: compare the world with the save before any step of the turn. Up to rc4.21-dev.4 this happened at `0x901300`, up to rc4.21 at `0x901280`; earlier steps of the same turn can already move a task on, and a correct save then ended the room |
| `0x949a90` | the "reset?" predicate |
| `0x91b971` | original reset; only for a guest of a History host |

Follow the class, not the task state: states 0, 1 and 6 were seen first, more later. With a History host, Gold checks the original reset (state 6 to 1, wait to 0) instead of preventing it.

Task record: state `+4`, ID `+8`, base `+0xc`, cached `+0x10`, priority `+0x14`, wait `+0x18`, group `+0x1c`, bucket `+0x20`, parent `+0x24`, flags `+0x28`, birth `+0x2c`, last `+0x30`, player `+0x34`.

Tried without success: importing only the wait counters or the base state. Fifteen construction tasks had wait 0 in Gold, 13 of them were positive in History. After the import two checksums were equal, then the random stream differed at turn 2.

**Gold's loading screen stays open.** `GetMapDataBySavegame` returned nil, the weather code read `MapPath`, `head` stayed undefined and `hud.update` failed. The Gold profile builder now falls back to `MapSetup.GetMapPath()`.

**A lobby with a save after a loaded match.** The game's setup (`+0x34`) keeps the name of the save of the match before until `neo_lobby.lua` calls `ChangeSavegame`, and that waits for our state `selection-available`. `PumpRoomSaved` took the old name for a wrong save and ends the room as soon as the first guest joins (`crossplay-fail` with `m1418` at the host). Open in all versions, only a restart of the game helps. Branch `claude/save-lobby-after-match` lets it wait: a Ubisoft host then goes on with the save (787 equal turns), a Gold host gets as far as Ready and is refused by the last loop of `PumpRoomSavedReadyHost`, because a seat of a person is not Ready in the setup. Skipping the event for guests whose mark is already set did not help; next to look at is the host's own seat. In the lab: `room8.py --only wpfirst,oldsave`.

**Next match after a loaded one.** `boot.lua` keeps `boot_saveGameSlot`. Without `clear_last_start` (`tools/gold/mixed_interface.py`) and `ForgetSave` the next fresh match would load the old save.

## Recognising a failure

`native-status.txt` in the profile holds the last states of the adapter (`native/crossplay_diag.h`).

| Entry | Meaning |
| --- | --- |
| `m<number>` | source line that refused; base 2000 root, 4000 world, 6000 Ready, 8000 capture file |
| `crossplay-teams-refused-k<code>` | 1 phase, 2 not Ready, 3 lobby is not the offered roster, 4 offer hash, 5 routes, 6 lobby, 7 rows, 8 person row, 9 seats, 10 computer row, 11 closed row, 12 team, 13 changed while reading |
| `crossplay-tick-max<ms>-slow<n>` | longest adapter tick, number of slow ticks |
| `crossplay-room-restarted-m<line>-s<n>` | the room was synchronized again; `s` says whether START was lost |
| Exit code `0xe05370a1` | a guard of the Gold adapter refused the start |
| Exit code `0xe0537021` | the lab or launcher ended the process on purpose |

A rejected step must end the room with a message. A guest that was left alone after a rejected setup root crashed about 48 s later at U `0x00cb92be` in the message dispatch; that crash is a consequence, not the cause. Other traps: a console command may be at most 80 characters long.

## What was measured, and what is open

One PC, loopback, Monhaim Valley, turns of 100 ms, original replay checksums, no mismatch:

| Case | Equal checksums |
| --- | --- |
| Gold host with Steam / with Ubisoft, fresh, NEO on, two computer players | 2,854 / 3,412 |
| NEO7: Steam host with Ubisoft and Gold, one computer player / after save and reload | 6,239 / 1,672 |
| NEO7: Gold host with Ubisoft, two computer players / after save and reload | 20,104 / 1,512 |
| rc4.23-dev.1: Steam host with Gold, two computer players, NEO7 | 24,017 |
| rc4.23-dev.1: Gold host with Ubisoft and Steam, NEO7 / after save and reload | 6,135 / 1,756 |
| 6 seats, WP_Two Mesas: Ubisoft host with Steam and Gold / Steam host after a guest left and after a reload | 600 / 1,209 |
| 8 seats, WP_Four Volcanoes: Steam host with five computer players / Gold host with four, after save and reload | 600 / 1,126 |
| rc4.23-dev.2, 8 seats with the five WePlay AIs, NEO on: Ubisoft host with Gold and Steam / after save and reload | 3,140 / 1,024 |
| Same without NEO: Steam host / after save and reload | 4,038 / 412 |
| Same without NEO: Gold host / after save and reload | 1,339 / 534 |
| A save made with the AI pack before goes on, Gold host | 908 |
| Same pairs after a reload | 440 / 477 |
| Same pairs, second reload | 1,824 / 2,220 |
| Three editions and one computer player, Steam host: fresh / with saving / reload | 207 / 252 / 357 |
| Same, Ubisoft host: with saving / reload | 522 / 885 |
| Same, Gold host, reload of turn 168 | 352 |

The world stream of these saves was 24,251,006 bytes. The two reload runs with a History host were ended by the lab's time limit, so they prove nothing about leaving the game. Later runs with real rooms had each edition as host, three people and a computer player, save and load with each host, and a match of 3,349 turns with a Gold guest; all replays were equal.

Open:

- a Gold match with other editions over the Internet and over two PCs in a LAN;
- many maps and long matches;
- a saved priority mark in the full save and reload path of a mixed room;
- distance and pickup rules of NEO in mixed rooms (switched off by the mask);
- match templates that are not empty.
