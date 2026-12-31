# Gold and History engine bridge: setup, start and turns

How the adapters let the Gold engine and the two History engines share one session: native events, player setup, setup root, start, loading and turn batches.
Current state: the parts below are compiled into the normal adapters (`native/crossplay_production_runtime.cpp`) and are used by rooms with several editions. They began as laboratory parts, so many header comments still say "opt-in" or "excluded from ordinary adapters".
Related: [movement, positions, NEO and world evidence](HISTORY-WORLD.md), [rooms with several editions](MIXED-ROOMS.md), [Gold Edition](EDITION.md).

Where a finding was only checked on a modeled CPU or with synthetic data, the text says so. "Pair" means two real game processes on one PC over loopback. All addresses are virtual addresses at image base `0x400000`.

## Rules of the bridge

- **Only original events.** The bridge carries bytes that the original writer of one engine made, and the other engine reads them with its original factory and reader. It never makes up Ready, progress, acknowledgements, turns or checksums.
- **Deliver like this:** decode with the original factory, consume the whole input, write again and compare byte for byte, send the clone with the original send method in mode 0 (local queue only), destroy only the own temporary object.
- **Only the routing number changes.** The connection ID (CID) of the sender is translated into the namespace of the receiver. All other fields stay bit-exact.
- **Queued is not consumed.** A successful enqueue says nothing about the effect. Wait for the native postcondition (cache, preparation row, world), with a deadline.
- **Same class ID does not mean same meaning.** Example: the Ready toggle has the same class and layout in both engines but another consumer rule (see [Ready](#ready)).
- **Guards first.** Every path checks executable hash, code bytes of the methods (FNV-1a 64), object tables, owner thread and session before the first native call. History addresses are never valid for Gold, and Ubisoft addresses never for Steam. Offsets between the images are not constant.
- **One attempt.** After an enqueue attempt, successful or not, the same event is not sent again.
- Local fingerprints that contain pointers detect changes in one process only. They are never compared between editions.
- Equal serialized setup does not prove equal game content. The content check is separate.

## Supported executables

| Edition | Channel number | Size | SHA-256 |
| --- | ---: | ---: | --- |
| Gold, prepared | 1 | 14,141,768 | `76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab` |
| Ubisoft History | 2 | 17,333,680 | `4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f` |
| Steam History | 3 | 17,459,856 | `8349ae6523dfb5c54feaaa61370ec65708d2cde6d1063c1c9cfbe030b2aab410` |

The Steam file is packed on disk. Offline checks need an unpacked analysis image; the encrypted file bytes are no fixture. Steam History **data** on the Ubisoft executable is not a test of the Steam executable. Several early pairs were of that kind.

## Calling conventions

The largest trap of the port: Gold passes arguments in registers where History uses `thiscall`.

| Function | Gold | History (both) |
| --- | --- | --- |
| Setup root writer/reader | `EAX`=root, `ESI`=visitor, stack=version, `ret 4` | `thiscall(root, visitor, version)`, `ret 8` |
| Root constructor, destructor | `stdcall(target)`, `ret 4` | `thiscall(target)`, no stack argument |
| Whole preparation writer | `EAX`=visitor, stack=preparation, version, `ret 8` | `thiscall(preparation, visitor, version)`, `ret 8` |
| Player row writer | `ECX`=base of all rows, `EDI`=visitor, stack=slot, version, `ret 8` | `thiscall(base, visitor, slot, version)`, `ret 12` |
| Participant event constructor | custom `ESI`/`EDX` | `thiscall` |
| Stream constructor, visitor calls | `EAX`; `ESI`/`EDI` | `thiscall` |
| File system Open | `ECX`=this, two stack arguments, `ret 8` | the same |

The row writer reads only the low byte of the slot word. The upper bytes may hold garbage.

### Binary writer needs 528 bytes

The binary **writer** visitor has a 16-byte header and then 128 stream positions: a scope entry writes at `+0x10 + 4*depth`, the depth limit is 128. The storage must be 528 bytes (`0x210`). The **reader** needs only 16 bytes. An early version reserved 16 bytes for the writer and overwrote its own stack; it showed up as a failed method guard after a write that looked successful (capture stage 309). `tools/gold/audit_binary_writer_storage.py` checks it.

## Address table

| Object | Gold | Ubisoft History | Steam History |
| --- | --- | --- | --- |
| Main object pointer / table | `0x10f83dc` / `0xf55600` | `0x13a5210` / `0x113f2c0` | `0x13a230c` / `0x113d7ec` |
| Transport table | `0xf566cc` | `0x11404f0` | `0x113ea18` |
| Original send method (mode 0 = local) | `0xa4e430` | `0xedb300` | `0xeda9f0` |
| Session table | `0xf569bc` | `0x11403fc` | `0x113e924` |
| Setup manager pointer / type | `0x10f834c` / `0xf51af0` | `0x13a5218` / `0x113ae54` | `0x13a2300` / `0x113939c` |
| Manager buffer stride / root size | `0xd4` / `0xa0` | `0xc4` / `0x90` | `0xc4` / `0x90` |
| Global profile pointer (catalogues) | `0x10f835c` | `0x13a5214` | `0x13a2304` |
| Setup root writer (`0x90` bytes) | `0x9ce7b0` | `0x5f5790` | `0x5f52f0` |
| Root constructor / destructor | `0x9cdfe0` / `0x9ce110` | `0x5f4f20` / `0x5f5040` | `0x5f4a80` / `0x5f4ba0` |
| Global rules writer | `0x9cf3f0` | `0x5f6490` | `0x5f5ff0` |
| Template player writer | `0x9ce840` | `0x5f5820` | `0x5f5380` |
| Whole preparation writer | `0x520a20` | `0x58e910` | `0x58e3d0` |
| Player row writer | `0x520d50` | `0x58eb90` | `0x58e650` |
| Castle writer | `0x5273a0` | `0x586b90` | `0x586650` |
| Player row size | `0x5c4` (1,476) | `0x5a8` (1,448) | `0x5a8` |
| Participant Added / Confirmed constructor | `0xa50370` / `0xaa6fe0` | `0x656f50` / `0x690c20` | `0x656b30` / `0x690800` |
| Participant event table | `0xf56238` | `0x113f2f4` | `0x113d814` |
| Game start event table | `0xf555e4` | `0x113f2d8` | `0x113d7f8` |
| Turn batch / nested turn table | `0xf5581c` / `0xf55800` | `0x113f510` / `0x113f564` | `0x113da30` / `0x113da14` |
| Load progress event table | `0xf55838` | `0x113f52c` | `0x113d9dc` |
| Chat event table | `0xf4e834` | `0x1140a18` | `0x113ef5c` |
| Session configuration event table | `0xf4e0c0` | `0x114dd0c` | `0x114c238` |
| Slot change event table | `0xf4df88` | `0x1140488` | `0x113e9cc` |
| Color / Team event tables | `0xf4dfdc` / `0xf4dfa4` | `0x11408ac` / `0x1140970` | `0x113ee0c` / `0x113edf0` |
| Native clock pointer | `0x10f83f0` | `0x13a5200` | `0x13a22e8` |

History only:

| Object | Ubisoft | Steam |
| --- | --- | --- |
| Backend session pointer / table | `0x1379e14` / `0x113fe90` | `0x1376f04` / `0x113e3ac` |
| Backend host-CID setter / role getter | `0x65e8b0` / `0xecbb00` | `0x65e490` / `0xecb1f0` |
| Preparation claim, two methods | `0x5869a0`, `0x586a10` | `0x586460`, `0x5864d0` |
| Color setter (13 bytes) | `0x546430` | `0x545a80` |
| Profile / affiliation (`+0x30`) / kind / name setter | `0x546440` / `0x546470` / `0x546480` / `0x546450` | `0x545a90` / `0x545ac0` / `0x545ad0` / `0x545aa0` |
| Difficulty / peaceful / network slot setter | `0x5862a0` / `0x5862b0` / `0x5862e0` | `0x585d60` / `0x585d70` / `0x585da0` |
| CString assign helper | `0x4e29f0` | `0x4e2880` |
| AI profile callback (`0x17f` bytes) | `0x5494b0` | `0x548b00` |

The complete lists with lengths and hashes are in the headers (`crossplay_setup_root_*.h`, `crossplay_*_codec.h`, `crossplay_closed_slot_pins.h`). The code is the source for new pins.

## Channel

The launcher runs a broker on loopback (`tools/installer/crossplay_broker.py`; for rooms `crossplay_room_broker.py`). The adapter connects with `native/crossplay_channel.cpp`. The adapter only knows `127.0.0.1`; LAN and EasyTier end at the broker.

| Part | Pair format (`WPX1`) |
| --- | --- |
| Header, little-endian | Python `struct` `<4sHH16sQBBHI`, 40 bytes: magic, version, kind (1 Hello, 2 Connected, 3 Event), session 16 bytes, sequence, source slot, target slot, reserved 0, payload length |
| End | HMAC-SHA256 (32 bytes) over header and payload |
| Key | each client has its own; client to broker uses the key of the source, broker to client the key of the target |
| Limits | payload 65,536 bytes, 8 MiB per direction, 4,096 queued messages |

Rooms use `WPX2` with up to 8 members; see [MIXED-ROOMS](MIXED-ROOMS.md).

- Sequences start at 1 in each direction. A session and its keys cannot be used again after an authenticated member has left.
- At end of stream, complete authenticated records are still delivered; a truncated one is refused. The broker reports one refused record or a `ConnectionResetError` at a normal close. That is not a desync.
- `State::Connected` only means that both sides are authenticated. It says nothing about a native player, Ready or a world.
- `TCP_NODELAY` is set and read back. Winsock may answer with one byte instead of four; both are accepted when the value is exactly 1.
- On Windows a tunnel socket is bound to its interface with `IP_UNICAST_IF`: set in network byte order, read in host order. If the interface is missing, the gateway fails; it never falls back to the physical card (`tools/gold/easytier_gateway.py`, TCP port 9113 in the room ACL, only with `EasyTier(..., crossplay=True)`).

Identities: Gold has numeric IDs, History has GUIDs. The broker gives each side an alias of its own type. These are adapter identities, not accounts. Never cast one into the other, and do not assume a byte order between a runtime UUID, the Storm peer GUID, `ProfileID` and the `principal` of a row. They are different fields.

## Frames inside the channel

All integers are little-endian. Unless noted, a frame begins with an 8-byte magic, the 16-byte ID of the sender and the 16-byte ID of the receiver. A frame with a wrong ID, length or order is refused and the receiver output is cleared.

| Magic (last byte = version) | Content | Layout after the IDs | Total |
| --- | --- | --- | ---: |
| `S7LOBBY\x03` | roster admission | 60-byte header; CIDs, principal, name, complete castle | variable |
| `S7XBOOT\x02` | host choices before the lobby | `u32` saved kind, map length, flags, template length; map, template | 56 + text |
| `S7SCFG\0\x01` | session configuration event | `u32` length; event | 44 + n |
| `S7READY\x01` | Ready toggle of the guest | `u32` 13; event header only | 57 |
| `S7RSTAT\x01` | Ready state seen at the host | `u32` 6, `u32` revision, host byte, guest byte | 50 |
| `S7POPT\0\x01` | Color or Team | `u32` revision, `u32` length; event | 48 + 21 or 18 |
| `S7NSLOT\x01` | closed slot | `u32` revision 1 or 2; event | 61 |
| `S7NTEAM\x01` | neutral team of a closed slot | `u32` revision; event | 62 |
| `S7AIPRF\x01` | AI profile event | `u32` revision; event | 65 |
| `S7AIPRE\x01` | AI preparation record | `u32` revision, slot, profile, difficulty, peaceful; catalogue digest 32 | 92 |
| `S7SSIGN\x01` | rule signature (diagnostic) | `u32` rules bytes, players bytes; digest 32 | 80 |
| `S7CKPT\0\x01` | setup checkpoint | `u32` kind 1-3, revision, two lengths; digest 32, two 16-byte nonces | 120 |
| `S7ROOT\0\x01` | piece of the setup root | `u32` revision, format, total, offset, length; SHA-256 of the whole | 92 + n |
| `S7STAR\0\x01` | start event | `u32` revision; setup digest 32; event | 97 |
| `S7WRED\0\x01`, `S7WQUE\0\x01` | start receipts: agreed, queued | `u32` revision; setup digest, content digest; `u32` role | 112 |
| `S7LPROG\x01` | load progress | `u32` sequence, `u32` 17; event | 65 |
| `S7TBAT\0\x01` | turn batch | `u32` sequence, `u32` length; event | 48 + n |
| `S7DTUR\0\x01` | desync detection turn | `u32` sequence, `u32` 17; event | 65 |
| `S7BUIL\0\x01`, `S7ROAD\0\x01`, `S7PRIO\0\x01`, `S7LOGC\0\x01` | player commands | `u32` sequence, `u32` length; event | 48 + n |
| `S7CAST\0\x01` | complete castle (nested) | cosmetic castle, then the second string | variable |
| `S7CHAT\0\x01` | lobby chat | `u32` length; event | 44 + n |

## Native events

Every event starts with class `u32`, type `u32`, sender CID `u32`, asynchronous flag byte (13 bytes). The type is `subtype << 16 | 7`. It is **independent of the factory class ID**; a default-constructed object does not show the real subtype. Two early receivers failed because the type was guessed.

| Event | Class | Subtype | Fields after the 13 bytes |
| --- | --- | ---: | --- |
| `CPlayerConnectionEvent` | - | 2 Added, 3 Confirmed, 4 Leaving, 44 Removed | the payload writer leaves out local-only flags and participant data, so relaying the payload alone is not enough |
| `CGameStartEvent` | `0x8bf00ae9` | 7 | save path; empty for a fresh game (`Str_` + `u32` 0), 21 bytes in all |
| End of turn (nested) | - | 8 | see [Turn batches](#turn-batches) |
| `CEndOfTurnBatchEvent` | `0x02729889` | 9 | `u32` scalar, `u32` count, items |
| `CLoadProgressEvent` | `0xe1d414c9` | 10 | `float` 0..100; 17 bytes |
| `CLogicStateEvent` | `0xdda00d09` | 11 | a nested player command, `u32` source slot, flag |
| `CDesyncDetectionTurnEvent` | `0xe972b5a9` | 12 | `u32` turn; `0xffffffff` is a native sentinel; 17 bytes |
| `CChatEvent` | `0x8f9bc6a9` | 20 | two strings and trailing fields; printable ASCII to 1,024 characters |
| `CSessionConfigEvent` | `0xbcffb9e9` | 25 | map string, save string, `u32` 8, eight slots of 11 bytes |
| `CToggleReadyStateEvent` | `0x42102439` | 29 | slot, state (only used by Gold) |
| `CPlayerTeamChangedEvent` | `0xc773eae9` | 30 | `u32` slot, team byte 1-4; 18 bytes |
| `CPlayerStartPositionChangedEvent` | `0x0ea630cc` | 49 | `u32` slot, castle byte; 18 bytes |
| `CPlayerColorChangedEvent` | `0x0be2024e` | 50 | `u32` slot, `u32` color 2-7; 21 bytes |
| `CChangePlayerSlotEvent` | `0xd32e9949` | 55 | `u32` slot; 17 bytes |
| `CChangeAIPlayerProfileIDEvent` | `0x1056e082` | 57 | `u32` slot, `u32` profile; 21 bytes |

A configuration slot record is: Ready byte, slot `u32`, privacy byte, station `u32`, state byte. State values: 0 and 5 unused, 1 open, 2 closed, 3 human, 4 CPU.

## Admission and roster

1. Both clients create their own single-member lobby with the original functions.
2. `crossplay_admission.cpp` captures CID, principal, name and castle on the owner thread and exchanges Hello, Assign, Applied and Commit.
3. Each side builds original Added and Confirmed events for the other player and queues them locally.
4. Both wait until the original consumers show the exact roster with slots and roles in the same session: `RosterBound`. That is a member list, not a shared setup.

Rules that came from faults:

- **A principal of 0 stays 0.** The original preparation setter then falls back to the slot number. Protocol version 1 replaced it by the slot, and the two engines got different player IDs.
- **CID 0 is valid in History.** Only `0xffffffff` is "missing". A check for nonzero came from Gold and refused valid History players.
- **Both castle strings must travel.** The old cosmetic castle format carries only the first string (`Name`). Version 2 lost the second (`Type`), and rows 1, 3 and 4 differed. Version 3 uses `S7CAST`. Any code that rebuilds a castle before admission must use the complete value too.
- Gold finds the slot of a remote player through `CSessionConfig` with the station ID. A slot number inside the event does not replace that lookup.
- Castles are rebuilt in the target engine: Gold castle `0x50` bytes, History `0x48` with a table pointer. Never copy the memory.
- History's old backend still thinks it is host after the roster change. `crossplay_history_role.h` calls the original host-CID setter; the original role getter must then say guest.
- A History guest claims its own row (slot 2 in a pair) with the original claim, identity and name methods and then queues its own Confirmed event (`crossplay_history_claim.h`).
- The History string buffers can lie above 2 GB after a played match. Pointer checks may only refuse ranges that wrap around.

### Session configuration

History's consumer of the configuration event (subtype 25) **adopts only the map**. It does not copy the slot list or the Ready vector. So slots need subtype 55, Ready needs the Confirmed event, and the received configuration must be compared field by field with the cache afterwards. History keeps zero placeholders for the stations; the comparison uses the same routing translation as the source.

### Loading the host's map on a History guest

Fault: the guest loaded its own start map again, because the script read `Network.GetMap()` in the frame of the enqueue. The consumer only changes the cache in the next frame.

Order that works:

1. Queue the configuration; keep the guest page closed.
2. Wait until the real cache shows the host's map (`crossplay_session_map_observer.h`, 10 seconds, same thread, session and cache).
3. Save owned Confirmed events and castles, because the map load rebuilds the preparation.
4. Set the backend room map with the original string setter, call the original loader once.
5. Restore the admitted rows, queue local clones, check in the next frame, then open the original guest page.

The map load also **replaces the native session object**. Every pointer captured at admission is stale after it. Bind the session again after the map check and before the start.

### Ready

- Guest to host: only the event header is taken. History leaves the slot and state fields of its toggle event uninitialised and toggles by sender. Gold expects an explicit slot and state. The receiver reads the present state under the original configuration lock and builds the Gold form.
- Host to guest: the host sends the two observed values with a rising revision. The guest applies them with original Confirmed events and the preparation setters and then checks cache and row.
- Only one translated toggle may wait at a time.
- **Deadlock to avoid:** the last closed-slot configuration waited for equal Ready fields, while the Ready path waited for "configuration received". Ready must be allowed during that one pending configuration.

### Color, Team, position

These are notices of the host, not requests of a guest. Team is applied by the original consumer. History's Color and position consumers only redraw the lobby, so the original setter must be called on the owned row too. For castle positions see [HISTORY-WORLD](HISTORY-WORLD.md#castle-positions).

### Closed slots

- Unused positions 3 and 4 need subtype 55, one event each, the second only after the first has reached the cache. The consumer sets closed, Ready, own slot number, and clears privacy, station and participant.
- Afterwards the row still has an old AI name and a human type. Three original setters clear the name, set the network slot and set type 4 (neutral) (`crossplay_closed_preparation.h`).
- History may still show the row as "Freies Feld". The cache decides, not the label.
- A guard over the complete dispatch function failed because WePlay's own resume change lies in another branch. Guard the exact path of the branch, not the whole function.

## Player rows and symbol registry

A preparation has 25 rows, then a `Slots` byte, then two linked lists `ActivePlayers` and `InactivePlayers`.

| Part, from the row base | Gold | History |
| --- | --- | --- |
| Symbol table (registry pointer at `+0x18`) | `0x9024` | `0x8d68` |
| `Slots` byte | `0x9078` | `0x8db8` |
| Active / inactive list header | `0x9080` / `0x908c` | `0x8dbc` / `0x8dc4` |

| Row field | Gold | History |
| --- | --- | --- |
| DefaultProfileID, ProfileID, PlayerName, PlayerColorID | `0`, `0x18`, `0x1c`, `0x2c` | same |
| PortraitIndex, Active, Immediate | `0x30`, `0x38`, `0x39` | same |
| MagicBuildLimit, MagicBuildUsed | `0x3c`, `0x40` | same |
| PopulationLimit, Population, PopulationPeak | `0x44`, `0x48`, `0x4c` | same |
| CastleID (2 words), SlotID (castle position), NetworkSlot | `0x50`, `0x58`, `0x5c` | same |
| State (3 = human present), kind (1 human, 4 neutral) | `0x60`, `0x64` | same |
| TeamID, difficulty, Peaceful | `0x68`, `0x6c`, `0x70` | same |
| PrestigePoints, PrestigeLevelPeak | `0x4fc`, `0x504` | `0x4f0`, `0x4f8` |
| KilledSoldiers, DestroyedFortifications, RecentAttackTurn | `0x508`, `0x50c`, `0x510` | `0x4fc`, `0x500`, `0x504` |
| AverageEcoEfficiency, FreeTools, Necromancy | `0x514`, `0x518`, `0x519` | `0x508`, `0x50c`, `0x50d` |
| TradeBoardSlot, CurrentExpedition | `0x51c`, `0x520` | `0x510`, `0x514` |
| NearestTradePost, OwnedTradePostCount | `0x538`, `0x540` | `0x528`, `0x530` |
| VictoryPointCount, VictoryPointChangeTurn | `0x54c`, `0x550` | `0x53c`, `0x540` |
| Untouchable vector (one byte per player) | `0x558` | `0x544` |
| Lost | `0x564` | `0x550` |
| Allies list | `0x56c` | `0x554` |
| Castle: Name, Type | `0x574`, `0x584` | `0x560`, `0x570` |

- Gold's byte `+0x71` is padding, not a Ready flag.
- Strings are 16 bytes: pointer, capacity, length, extra. Gold vectors and lists have an extra debug pointer in front, which explains most shifts.
- The field list with all names is in `tests/fixtures/gold-native-active-player-fields.json`.
- Rows 21 to 24 keep **ally lists with 26 entries**, including repeated values, although there are only 25 rows. This was read in both running engines. The old limit of 25 refused every real lobby. The limit is now 128 per list; keep order and repeats, never remove duplicates. Why the repeats exist is not known.
- Format 8 rows were equal in all 25 positions in a real pair after the castle and closed-row corrections. The diagnostic limit for all data that hangs on the rows is 128 KiB (a real lobby had about 13 KB).

### Symbol registry

Colors and other names are symbols. The registry header has four words in all three engines:

| Offset | Meaning |
| --- | --- |
| `+0x00` | pointer to the array of entries |
| `+0x04` | allocator (pool) pointer: do not follow, **not** a capacity |
| `+0x08` | count |
| `+0x0c` | capacity |

An early guard took `+0x04` for the capacity. Its own test data had the same mistake, so the test passed and every real registry would have been refused. A running lobby had 8 entries and capacity 64. Entry 0 is a real nonempty symbol of nine bytes, equal in both engines; an empty entry 0 exists only in synthetic data.

## Setup root

The setup root (`CrossplaySetupRootWriter`) is the complete start setup: global rules, optional random seed and the active preparation. This is what both engines must agree on before a world starts.

| Item | Value |
| --- | --- |
| Address of the root | manager + `((mode - 1) & 1) * stride + 0x34`, mode = byte at manager `+4` |
| Root format 1 | without seed |
| Root format 2 | plus the seed, 4 bytes more. Used for the agreement |
| Preparation inside the root | **always version 1**, whatever the root format is |
| Seed | Gold `+0x64`, History `+0x58`. The format 2 writer stores the same value back, so the field must be writable |
| Pointers to rows, selector, configuration | Gold `+0x68`, `+0x6c`, `+0x70`; History `+0x5c`, `+0x60`, `+0x64` |
| Strings | `+0x04`, `+0x14`, `+0x24` |
| Victory rules vector, stride `0x44` | Gold `+0x38`, History `+0x34` |
| Sector rules vector | Gold `+0x58` stride `0x18`, History `+0x4c` stride `0x14` |
| Placements inside a sector, stride 8 | Gold `+0x0c`, History `+0x08` |
| Sector name registry | Gold catalogue `+0x1c`, History catalogue `+0x20` |
| Size in real pairs | 33,211 and 33,215 bytes with two humans, 33,250 and 33,252 with two AI players |
| Preparation version 1 alone | 31,059 bytes in a real pair |

Earlier diagnostics that compared preparation **version 8** did not test the format of the start.

Behaviour of the original code that looks like an error but is not:

- The writer drops victory rules of type 3: two rules in, one rule out.
- A placement quantity is a `u16`. History leaves two bytes of padding in memory; they are not in the stream.
- The version 1 reader creates a new 25-byte zero vector `Untouchable` for each row, so source values are lost on purpose.
- At the end of the list read, the engine rebuilds an item-state cache from the first two lists (write sites Gold `0x520141`, `0x520164`; Ubisoft `0x58e3bf`, `0x58e3e3`; Steam `0x58de7f`, `0x58dea3`).
- The original catalogue lookup probes until it finds an empty hash bucket and has no limit. The dependency check therefore demands at least one empty bucket before the writer may run.

### Capture, transfer, reader

1. **Capture** (`crossplay_setup_root_capture.h`): check owner, rows, rules and code; run the original writer; check everything again. A failure clears the output. Stages 400-415 name the failed check. It is a momentary picture, not a lock.
2. **Transfer** (`crossplay_setup_root_stream.h`): at most 131,072 bytes in pieces of 16,384. The receiver is bound to a descriptor from its **own** capture. It shows no partial data and can be consumed once.
3. **Compare** the received bytes with a new local capture.
4. **Read** (`crossplay_setup_root_reader.h`): the original constructor builds a separate root, the original reader reads format 2 into it, the original writer writes it back. Input fully consumed, equal bytes, intact guard bytes. The original destructor removes it.

The received object **never replaces the active root**. Real pairs passed this in Gold with Ubisoft History and in Gold with the original Steam executable. Freedom from memory leaks was not proved.

**Hash observer trap.** The laboratory once traced random numbers with patches at 54 + 2 places. Two of them (`0x4f2206`, `0x4f22ab`) were not random number code but part of the CString hash, so History refused its own capture (stage 410). They are gone from `LabResumeRngPatches`. If stage 410 comes back, look for a patch inside a guarded function before you touch the guard.

### Checkpoint and rule signature

- The rule signature runs the global rules writer and the **template** player writer (2,152 and 41 bytes on default Monhaim). It does not contain the active roster, Color or slot states. Equal signatures did not notice open against closed slots. It is a diagnostic, not an agreement.
- The checkpoint exchanges offer, acknowledgement and confirmation with two fresh 128-bit nonces, in ten seconds, and captures again before each step. `Sent` may be called only after the channel took the frame.
- Any later change of the setup makes earlier agreements invalid.

### Content

`tools/gold/content_audit.py SPEC.json OUT.json` compares archives by entry name, size and SHA-256 without writing to them. The specification names 2 to 8 profiles with the same scopes (archive path, outer SHA-256, optional prefix). The output must be a new file under `work/`.

Compared were the Gold graphics build and the two History interfaces of that time:

| Scope | Entries | Different |
| --- | ---: | ---: |
| Monhaim map `Maps/Skirmish/s04_m06_Monhaim_Valley/` | 15 | 0 |
| `Interface.bba` | 284 | 58 |
| `Shr.bba` | 733 | 13 |

Gold also loads the otherwise identical `global/start.lua` explicitly, so the startup order of scripts is different. No difference is treated as harmless without a check. In normal use the catalogue is the authority: `tools/installer/crossplay_content.py`, `format` = `weplay-crossplay-content-v1`, `native_protocol` 1, `neo_features` 115 (51 in rc4.23-dev.1, 19 before NEO7), `editions` 1, 2, 3 with sorted `files` (`id`, `sha256`), canonical JSON (`ensure_ascii`, `sort_keys`, separators `,` and `:`, no BOM, no newline at the end). Its SHA-256 is the shared content ID, and only values in `APPROVED_DIGESTS` are accepted.

Request logs of the file system do not prove that a file was read: the native callback runs before the lookup. `crossplay_resource_open_bridge.h` is a forwarding part without an installed observer.

## Start

`crossplay_fresh_start_barrier.h` starts both worlds once.

1. Both send `S7WRED` with revision, setup digest, content digest and role.
2. The host sends its captured original start event (21 bytes).
3. The guest changes the host CID and calls its original local send once, then sends `S7WQUE`.
4. Only then the host makes its own single attempt. All of it has ten seconds.

- Before the start the original host page may still close slots or send team notices. The start stays held until these have arrived and the root agrees.
- **World events can arrive before the start receipt.** A real pair showed an end-of-turn batch overtaking the guest's queue receipt. `CanBufferWorldEvents` allows buffering in that interval, not delivery. The receiver keeps frames up to ten seconds until the native started state is true.
- The start is captured from the original button action, including the callback that closes the slots.
- **Engine mode flag.** Gold starts multiplayer with a native flag 1, History with 0. It is input 39 of the 42 inputs of the first type 1 checksum, so finished turn 0 already differed (Gold 3041482119, History 2998908545) although all earlier inputs were equal. `crossplay_shared_engine_mode.h` calls Gold's original zero setter before the start and refuses later changes. On leaving a room the old value 1 is restored.

| Engine mode | Gold | Ubisoft | Steam |
| --- | --- | --- | --- |
| Flag byte | `0x10e5b79` | `0x1378e48` | `0x1375f29` |
| Getter / setter | `0x41c2e0` / `0x41c2d0` | `0x4e7a80` / `0x4e7a70` | `0x4e7820` / `0x4e7810` |

- After the world start Gold stayed at turn 0 until its local core, advance and transport search were connected for this session too. That bridge exists for [local simulation](EDITION.md) and must also run in a room.

## Loading

- Load progress is sent on unchanged, bit for bit (even negative zero). A value of 1.0 is not a Ready and not a finished load.
- `CaptureLobby` demands native phase 1, `CaptureStartedSession` phase 2. Use the second one for progress, turns and commands.
- **Gold's loading picture stayed over a running world.** `game.started` was true, but `startGame` stopped in `gameChatMessages.create`, because `globalChat.hide` was missing in the replaced online page. So `system.setUpdateFunctions` never ran. The replacement must have the complete interface (`QUIET_GLOBAL_CHAT` in the Gold menu builder). Never hide the loading widget by force; it hides the broken start.
- The loading script also needs a guard for the optional candle part, which was destroyed twice. That alone did not cure the fault.
- A turning world therefore does not prove a complete Gold screen. Check the HUD and a click on the castle.

## AI players

The AI profile event reaches the session configuration of History and selects CPU there. It does **not** fill the preparation row: slot, kind, difficulty and profile stay wrong. Two steps are needed:

1. `S7AIPRF`: the original event for slots 3 and 4, in order. The host's Ready and CPU configuration must reach the guest first; the receiver waits up to five seconds for the real Ready cache.
2. `S7AIPRE`: slot, profile (1-255), difficulty (0-2), peaceful flag, and SHA-256 of the AI definition (name, profile, affiliation). The receiver compares that digest with its own catalogue. Then seven original functions set kind, profile, name, affiliation, network slot, difficulty and peaceful. All other bytes of all 25 rows must stay the same.

- The profile events of a pair pin slot 3 to revision 1 and slot 4 to revision 2. Rooms allow a CPU on any seat but the host's (2-4).
- A new map can put an AI on the seat of the future guest. The host must see the human guest before it prepares AI players.
- Monhaim reports 4 slots, 9 AI profiles and CPU state 4.
- AI slots never get a closed-slot event. The start agreement uses its own flag for the AI setup.

With two AI players the first desync appeared at finished turn 1278. Its cause was movement precision, see [HISTORY-WORLD](HISTORY-WORLD.md#path-search-and-movement-precision).

## Turn batches

`CEndOfTurnBatchEvent`: 21 bytes, then `count` items of 29 bytes, at most 64 items.

| Offset | Batch | | Offset | Item |
| --- | --- | --- | --- | --- |
| 0 | class `0x02729889` | | 0 | type `0x00080007` |
| 4 | type `0x00090007` | | 4 | sender CID |
| 8 | sender CID | | 8 | flag |
| 12 | flag | | 9 | five opaque `u32` |
| 13 | scalar | | | |
| 17 | count | | | |

- Outer and nested CIDs are translated. Everything else, turn and checksum included, stays opaque.
- In the native item object, `+0x10` is `CRCTypes`, `+0x14` `CRCValues` and `+0x18` `TurnFinished`. An early diagnostic had these names in a wrong order. Its "equal scalars" said nothing about equal checksums.
- A clear desync flag in memory is no proof of equal checksums either. Compare the type 1 checksum per finished turn.
- The detection-turn event must be carried too. Without it a mismatch stays hidden: both games stand at turn 1 and no error appears.
- On a desync Gold writes a new `DESYNCSAVE.s7s` in the profile. A test must expect that file and must not count it as damage.

### Player commands

A command is a `CLogicStateEvent` with one nested command: 13 bytes header, nested class, type and player byte (9 bytes), its fields, then source slot `u32` and a flag. Limit 16,384 bytes.

| Command | Nested class | Nested type | Fields | Wire |
| --- | --- | --- | --- | ---: |
| Place building | `0x63a02a69` | `0x00040002` | x, y, orientation (`float` bits), building type, category (storehouse 260, 14) | 47 |
| Place road | `0x0bf3c089` | `0x000b0002` | street type (normal 1), four coordinates | 47 |
| Task priority | `0x18904619` | `0x00160002` | task ID, relative task ID | 35 |
| Anything else | opaque | opaque | `S7LOGC`: accepted only if the original reader rebuilds the same bytes | to 16,384 |

- **All commands must travel.** Rooms before rc4.18-dev.21 forwarded only priority commands. A building then ran on the sender alone and the worlds split.
- **One queue for all world events.** Commands, turn batches, progress and detection turns share one bounded inbox (`crossplay_world_event_queue.h`). A later end-of-turn must never overtake a command.

## Launch contract

The launcher starts the game with environment values. Two contracts exist in `native/crossplay_production_launch.cpp`: the pair contract `WEPLAY_CROSSPLAY_V1` and the room contract `WEPLAY_CROSSPLAY_ROOM_V2`. Both at once are an error. With neither, the game starts normally. A wrong or incomplete value stops the start; it never falls back to another mode silently.

| `WEPLAY_CROSSPLAY_V1` + | Value |
| --- | --- |
| (nothing) | `1` |
| `_ROLE`, `_PEER` | `host` or `guest`; edition number of the other side |
| `_PORT` | TCP port of the local broker |
| `_SESSION`, `_KEY`, `_CONTENT` | 16, 32 and 32 nonzero bytes, lowercase hexadecimal |
| `_IDENTITY` | 16 bytes. Gold: `u32` from 1 to `0x7fffffff`, then 12 zero bytes. History: any nonzero value |
| `_NAME` | 1 to 64 printable ASCII characters |
| `_PROFILE` | absolute profile directory; must equal the one of the adapter |
| `_GOLD_AUTH_PORT`, `_GOLD_CONFIG_PORT` | required for Gold, forbidden for History |

The room contract has the same common fields plus `SLOT`, `HOST_SLOT`, `GENERATION`, `MAP_SLOTS`, `MAP`, `CAPACITY`.

- Gold needs its own local login and configuration service in every role. The password is `HMAC-SHA256(key, "S7X-GOLD-LOCAL-AUTH-1" + session)` in lowercase hexadecimal, so the channel key itself is never used as a password.
- History needs its local startup service and a fresh `LocalData/s7-local-runtime.ini` before `UPLAY_Start` (five-minute limit).
- Keys, tickets and ports live only in the process. They are not written to disk or reports.

### Script queries

`G.UI.WriteToConsole('weplay-crossplay-v1:<command>')` is read-only. Unknown commands and values that are not there yet return `false`; an old adapter returns `nil`.

| Command | Answer |
| --- | --- |
| `mode` | `host`, `guest`, `solo` |
| `phase` | `pending`, `local-lobby`, `connecting`, `admitting`, `roster-bound`, `closed`, `failed`; `setup-bound` only for display |
| `bootstrap-map`, `bootstrap-flags`, `bootstrap-template` | host choices from the first frame. Flags `0`-`7`: 1 positions, 2 teams, 4 coop. Empty template is a valid answer |
| `applied-flags`, `applied-template` | the values that really stand in the native cache |

NEO selection has its own names, `weplay-crossplay-neo-v1:` (`capabilities`, `stage:0`, `stage:1`, `network-state`, `selection`). `weplay-neo-v1:` goes unchanged to History's own NEO.

### Creating the lobby by script

- Login is not enough. `SessionCreate` returned false (`local-session-create-not-ready`) until the original browser had reported `notifyDiscoveryEnded` and was idle. An empty finished list is fine.
- Gold's `SessionCreate` has seven arguments, History's eight: `SessionCreate(map, false, false, 2, positions, teams, templateOrNil, coop)`. The `2` is an original interface value, not the number of players.
- Both `loadSetupMapConfig` and `SessionCreate` are jobs that yield. Do not put them into `pcall` or `xpcall`. Starting them inside the main-state update stalled at "creating" in both editions. The driver must be owned by the frame loop, not by a menu page.
- A map template may be empty, a relative name, or `\Download\Template`. Absolute paths and `..` are refused. Nonempty templates were not tested in a mixed lobby in these notes.

## Resume of a saved game

- The host picks the save in the original menu. The adapter takes the token and the map from the native configuration and finds the file in the same profile's `Savegames` directory. The file is locked against change while it is used.
- `CrossplayResumeSource::CaptureSelected` derives clocks, file digest and NEO state from the file itself. The setup origin is `SHA256("S7XSAVE\x01" + SHA-256 of the archive + map name)`.
- The NEO state must be restored before the first scheduler step.
- `CrossplayGoldResume::Install` is a narrow exception for Gold requests after load: saved request states 0, 1 and 6 only, at the two callers with return addresses `0x902dce` and `0x902ea6`. It refuses a changed state instead of writing it back.

The room flow for saves is in [MIXED-ROOMS](MIXED-ROOMS.md).

## Offline checks

The scripts run original code on a modeled x86 CPU. They need private copies of the three analysis images and the fixed-base test programs of `native/build_crossplay.ps1 -OutputDirectory work/<new folder>`. Results go to a new path under `work/`. No game is started.

| Script in `tools/gold` | Checks |
| --- | --- |
| `emulate_setup_root_writer.py`, `emulate_setup_root_reader.py` (`--nonempty-rules`, `--populated-players`, `--long-allies`, `--thunk-executable`) | setup root write, read, write |
| `emulate_preparation_writer.py`, `emulate_active_players.py` | preparation and rows, formats 1-9 |
| `emulate_symbol_registry.py` | registry header |
| `emulate_setup_signature.py`, `emulate_participant_events.py`, `emulate_game_start.py` | rule signature, participant and start events |
| `verify_turn_batch_readers.py`, `verify_load_progress.py`, `verify_desync_turn_readers.py`, `verify_build_command.py` (`--kind storehouse` or `road`) | event readers across editions |
| `verify_closed_slots.py`, `verify_position_guards.py`, `verify_player_option_guards.py`, `verify_history_role_guards.py`, `verify_codec_guards.py` | code guards and setters |
| `verify_shared_engine_mode.py`, `verify_resource_open_bridge.py` | engine mode, Open forwarding |

The fixed-base programs are only for the emulator. On Windows run the `_runtime_tests.exe` variants, because a system DLL can occupy the fixed address. Test programs need an `asInvoker` manifest, or Windows asks for administrator rights because of words like "setup" in the name.

A passed emulator check proves format and calling convention, not a running game. Heap, streams, locks and `VirtualQuery` are modeled.

## Open

- Memory freedom of the independent root reader is not proved.
- Why rows 21-24 hold 26 allies is not known.
- Automatic tests need the real game window; a start without renderer was never reached.
- Templates that are not empty: only the rules of the frame are checked here.
