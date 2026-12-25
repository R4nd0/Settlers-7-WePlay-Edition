# Gold transport, login and sessions

Gold 1.12.1396 uses an older Quazal transport (PRUDP, RMC, RendezVous, NetZ) than the History Editions. WePlay answers its login, session list and NAT requests with a small local service on `127.0.0.1`; the original game code does the rest.
Current state: WePlay rooms use this service for every Gold player. The path between the PCs and between editions is described in [MIXED-ROOMS.md](MIXED-ROOMS.md), the event and world bridge in [HISTORY-BRIDGE.md](HISTORY-BRIDGE.md).
Builds, hashes and startup: [EDITION.md](EDITION.md).

Addresses: **VA** = address at base `0x400000`, **RVA** = VA - `0x400000`. All numbers on the wire are little-endian.

## Overview

| Part | File |
| --- | --- |
| Login, tickets, packets, RPC dispatch | `tools/gold/login_server.py` |
| Online configuration over HTTP | `tools/gold/account_config.py` |
| Profile in memory | `tools/gold/account_profile.py` |
| Session records | `tools/gold/gathering_codec.py`, `local_gatherings.py` |
| Probe relay | `tools/gold/nat_traversal.py` |
| Service of one room player | `tools/gold/gold_session.py` |
| Laboratory service for 2 to 8 players | `tools/gold/peer_server.py` |
| Native side | `native/gold_local_login.inc`, `gold_account_login.inc`, `gold_participant.inc`, `gold_network_session.inc`, `gold_independent_session.inc`, `gold_late_bind.inc` |
| Read-only decoders | `Source/GoldPrudpPacketDecoder.cs`, `GoldPrudpChecksum.cs`, `GoldRmcRequestDecoder.cs` |

Rules that hold for all parts:

- Original results are never faked: no invented login success, ping, participant, Ready, turn or checksum.
- No vendor account, ticket or profile is read. Reports hold counters and field sizes only, never payloads, names, keys or addresses.
- The Gold codec and the History codec have no fallback to each other.
- RC4, the checksums and the packet signature are compatibility requirements of the protocol. They are not security.

## Packet format

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 2 | source and destination virtual port; client to server `3F 31`, server to client `31 3F` |
| 2 | 1 | type (low 3 bits) and flags (high 5 bits) |
| 3 | 1 | session |
| 4 | 4 | packet signature |
| 8 | 2 | sequence |
| 10 | 4 | connection signature, only SYN and CONNECT |
| 10 | 1 | fragment index, only DATA; 0 = last or only part |
| next | 2 | payload length, only with flag `0x40` |
| next | n | payload |
| last | 1 | checksum |

Types: 0 SYN, 1 CONNECT, 2 DATA, 3 DISCONNECT, 4 PING. An ACK has flag `0x08`. Used flag values: SYN and PING `0x20`; CONNECT, DATA and DISCONNECT `0x30`, for CONNECT and DATA also `0x70` with a length. Extension `0x80` is not mapped and is refused.

**Checksum** (one byte, RVA `0x8456E0`): add all complete 32-bit words with 32-bit wrap, add the four bytes of that sum, the remaining bytes and the stream seed, modulo 256. A plain byte sum gives other results after an overflow. The seed is the byte sum of the access key modulo 256; it is 3 for WePlay's own key `WePlayGoldLoopback`. A vendor server's key and seed are unknown.

**Payload:** RC4 with a fixed SDK key; the state restarts for every packet. The first byte after decryption is 0 for plain data, otherwise zlib data follows.

**Bounds of the service:** 2,048 bytes per datagram, 65,536 per message, 64 fragments, 10 seconds to complete a message, 8 connections, 120 seconds idle life, 900 bytes per reply part, 8 retries starting at 0.25 seconds. Decrypt and decompress every packet before you join fragments. An ACK must match sequence and fragment before a retry is cancelled. A repeated request gets the stored reply and is not executed again.

The original packet writer is at RVA `0x91D1F0`.

### RMC envelope

| Message | Layout after the 4-byte body length |
| --- | --- |
| Request | protocol with bit `0x80`, call id u32, method u32, arguments |
| Reply | protocol, `01`, call id u32, method with bit `0x8000`, results |
| Error | protocol, `00`, error u32 (`0x80010002` = refused), call id u32 |

The original stream constructor and scalar readers are at RVA `0x8648A0`, `0x861990`, `0x82A900`, `0x82A9A0`.

Strings: u16 length including the final zero, then the bytes. In session records, length 0 is a null string and differs from an empty string. In memory a Gold `QString` is one pointer to UTF-16 text, unlike History's strings.

## Login

1. The game fetches the online configuration with HTTP GET from `/OnlineConfigService.svc/GetOnlineConfig?onlineConfigID=WePlayGoldLoopback&target=client`. The JSON reply holds `SandboxUrl` with the address of the login port.
2. Login port: SYN, CONNECT, then protocol 10 method 2 (LoginEx) with the launch name and secret, then 10/3 (RequestTicket).
3. Session port: SYN, CONNECT with the ticket. The client proves the session key; the service returns the client's number plus 1.
4. Protocol 11 method 1 registers the connection and returns the connection id and the player's address.

A good login ends with account state 6, call context state 2 and result `0x00010001`. A wrong secret ends with account state 0, context state 3 and result `0x80010001`.

Traps found on the way:

- The prepared executable passes option 0 to CURL because the unlock changed the method choice. The adapter restores HTTPGET, only for its own configuration request, and replaces the old Host header.
- The offline unlock inverted the Lua `IsLoggedIn` result. The adapter restores the original conversion at RVA `0x690C0E`.
- The title option (117/3) is one opaque byte, not a boolean. Refusing values above 1 made the profile start fail now and then.
- Opening Multiplayer sets the global network flag while the menu still uses the local message handler. The local guard must accept this for a logged-in account, otherwise it stops the game.

### Profile calls

| Call | Meaning |
| --- | --- |
| 111/2, 111/5 | read and store the profile with castle data |
| 111/7, 111/8 | store and read progress |
| 111/9 | five option maps, returned empty |
| 117/1, 117/3 | titles (empty list) and title option |
| 118/1 | gamer card |

The profile lives only in the memory of the service. Progress is not evaluated, no titles are earned and no old profile is imported.

### Native addresses for login (RVA)

| RVA | Role |
| --- | --- |
| `0xCF83DC` | pointer to the network main object (vtable `0xB55600`); services at +`0x10`, session at +`0x14` |
| `0xB56BBC` | vtable of the RendezVous service; the RendezVous object (vtable `0xAEC274`) is at +`8` |
| `0xB5705C` | account vtable; state at +`0x50`, backend at +`0x18`, context at +`0x54`; Login method `0x658520` |
| `0xAE96A0` | call context vtable, size `0x78`; state at +`0xC`, result at +`0x34` |
| `0x847E50` | SDK login, asynchronous; result slot for the backend |
| `0x6580DA` | account call to that login, redirected |
| `0x655CFB`, `0x82BB80` | access key call site and setter |
| `0x84A963`, `0x89880D` | configuration host and URI |
| `0x82A57A`, `0x82A5AA`, `0x860C7F`, `0x860F5C` | HTTP request, headers, header append, method |
| `0x658162` | extension client initialisation; needs the same key |
| `0x68674D`, `0x687BEC` | creation of the local player, target `0x652610` |

The account runs one automatic login per process. A logout is not known for this build. For later rooms see [Late binding](#late-binding-to-a-room).

### Player name

Gold overwrites later edits of the preparation record with the player's own metadata. The name must therefore be supplied when the original player object is created, at the two call sites above. The adapter does this only for an empty name, on the owner thread and for the principal of the RendezVous client context (RendezVous +`0x78`, principal at +`8`). The protocol client of account management is a different object and must not be used.

### Laboratory login builds

`build_gold.ps1 -LocalLogin` only tests the SDK login. `-AccountLogin` redirects the account manager's own login. Both exclude `-PlatformIndependent`. They read these variables:

| Variable | Value |
| --- | --- |
| `WEPLAY_GOLD_LOCAL_NAME` | 1 to 64 printable ASCII characters |
| `WEPLAY_GOLD_LOCAL_SECRET` | new 64-character lowercase hex value for every launch; the adapter removes it from the environment |
| `WEPLAY_GOLD_LOCAL_PORT`, `WEPLAY_GOLD_CONFIG_PORT` | login port and configuration port |
| `WEPLAY_GOLD_LOCAL_STATUS` | optional file with numeric state |
| `WEPLAY_GOLD_LOOPBACK_SLOT` | `2` to `9`, see [Loopback slots](#loopback-slots) |
| `WEPLAY_GOLD_LOCAL_MULTIPLAYER=1` | two-player simulation; needs a slot |
| `WEPLAY_GOLD_LOCAL_PEER_LEAVE=1` | continue after the other player left; needs the previous switch |

```console
python tools/gold/login_server.py --ready-file <file> --report-file <file> --duration 600 --account-mode --session-mode
python tools/gold/peer_server.py --ready-file <file> --report-file <file> --duration 600
python tests/gold_login_tests.py
python tests/gold_account_tests.py
python tests/gold_peer_tests.py
```

`peer_server.py` takes `WEPLAY_GOLD_LOCAL_PEERS`, a JSON array of `{"name", "secret", "loopback_slot"}`. Names and secrets must differ. The ready file contains the ports. A service runs at most 600 seconds; in one test the service expired during a mixed lobby and the History client ended with an access violation (cause not proven).

## Sessions and discovery

| Call | Meaning | Rule |
| --- | --- | --- |
| 21/1 | register a session, returns its id | one live record per connection; host field is cleared |
| 21/2 | delete | owner only |
| 21/4 | update title fields | owner that is participating host; the base record must be unchanged |
| 21/11, 21/12 | join and leave the own session | owner only; another player is refused |
| 21/40 | claim host | after joining |
| 21/16 | host addresses of a session | published sessions only |
| 21/17 | predefined `S7Multiplayer` groups | empty list |
| 21/21 | read a record | own record or a published one |
| 121/1 | session list: offset, count, version 16 | at most 20 entries |
| 121/2 | sessions by id list, version 16 | at most 20 different ids |
| 121/5 | recent sessions, kind 5 | empty list |
| 11/3 | addresses of a principal: selector 0, principal | flag byte, then address list; published hosts only |
| 3/1, 3/2 | start of NAT probes | see [Probes](#probes) |

A record is **published** only while its owner is connected and registered, participates and is host, and the session is `InLobby`, version 16, has 2 to 4 slots, at least one open and no private slot, and has both hashes and a map.

Registration belongs to the exact connection. A repeated packet, another connection with the same name, or ids inside the request give no rights. Disconnect and expiry remove the record; ids are not reused.

Gold leaves with 21/12 and may register the next map without deleting the old record. The service therefore replaces a **released** record of the same owner after the new one was fully checked. Without this, the second lobby in one process failed with a server error.

The host check at VA `0xA89360` compares the host field (`Gathering` +`0xC`) with the player's principal. Only 21/40 sets it.

### Session record

Class name, u32 outer length, u32 inner length, then the body. Both lengths are required; the inner one comes from the stream finalisation at VA `0xC646D0`. Classes: `DynamicGathering`, `S7Session`, `S7SessionMM`.

| Order | Fields |
| --- | --- |
| Base | u32 id, u32, u32 host principal, u16, u16, u32 x 4, string description |
| Session | strings `ApplHash`, `DataHash`, `LobbyState` |
| | u32 `MaxSlots`, `OpenSlots`, `AISlots`, `PrivateSlots` |
| | string `Map` |
| | bool `Teams`, `FixedPositions`, `TemplateLoaded` |
| | u32 `Version`, `TemplateId`; bool `Coop` |
| `S7SessionMM` | one more u32 |

The unnamed base fields are not identified. The names come from the game's own attribute setter; they say nothing about equal content between editions.

## Player addresses and RVCID

| Use | Address |
| --- | --- |
| Session server, from LoginEx | `prudps:/address=...;port=...;CID=1;PID=1;sid=1;stream=3;type=2` |
| Registered player | `prudp:/address=...;port=...;CID=1;PID=<principal>;RVCID=<connection id>;sid=15;stream=3;type=3` |

- The scheme matters: the first NAT step (VA `0xC97F40`) handles `prudp` only, not `prudps`.
- `RVCID` is the connection id issued by the service. Gold reads exactly this key (VA `0xC32E50`) and refuses an address without it (VA `0xC97EB0`). `CID` and `PID` do not replace it.
- The service builds the address from the authenticated connection and its observed source. It never copies an address from a request.

What a missing piece looked like in the game:

| Symptom | Cause |
| --- | --- |
| Session read, but no row in the browser | no `RVCID`, or a `prudps` player address |
| Search ends after about 2 seconds without a row | the probe got no answer |
| Row visible, "Session no longer exists" on joining | 21/21 did not allow reading a foreign published record |
| "Cannot create new session" | port 9103 was already in use, see [Loopback slots](#loopback-slots) |
| Start refused with one human and an AI | normal: the original game wants a second human |

### Loopback slots

Several Gold processes on `127.0.0.1` collide on the fixed UDP ports 9100 and 9103. A lost bind also leaves a default socket key that the game cannot find, and its send queue then drops packets. Each process therefore gets its own address `127.0.0.2` to `127.0.0.9`. Port numbers and packet bytes stay the same. The slot is fixed once the network guard has started, except for late binding. The service accepts a player only from its own slot address.

### Probes

The game sends 3/1 with a list of target addresses. The service checks that every target is a live published host, then sends 3/2 with the requester's registered address to it. The game itself sends and answers the UDP probes. Attribute order in an address may change; the values must match. A probe job lives 5 seconds, at most 32 exist.

## Late binding to a room

A plain Gold start tries one login, fails at the original configuration address and returns to account state 0. For a room chosen later in the game, the adapter installs the same patches as a room launch while the account is idle, and calls the original Login method. The account keeps its name; only the room participant takes the room name.

After leaving, the login cannot be undone. It is kept ("parked") and reused by the next room of the same process. This works only while the launcher keeps the same local service with the same two ports. The design is in the [open rooms plan](../OPEN-ROOMS-PLAN.md).

## Two Gold players: simulation guard

The original network Ready call is let through only for a session that is the game's own, authenticated and complete. Otherwise the process ends with `0xE05370A1`.

| RVA or offset | Meaning |
| --- | --- |
| session vtable `0xB569BC` | +`0xC` local slot, +`0x10` state (2), +`0x30` mode (2 = manual lobby), +`0x3C` and +`0x40` handles |
| `0xCF834C` | game setup (vtable `0xB51AF0`), mode byte at +`4`, row reference at +`0xA4` + mode x `0xD4` |
| player row | size `0x5C4`; +`0x5C` network slot, +`0x60` state (3), +`0x64` kind (1 human, 2 computer) |
| `0xCF83F0` | world (vtable `0xB32A50`), turn at +`0x2C` |

Observed on one PC, DXVK, Monhaim Valley:

- Login, session list with 1 ms ping, join, Ready, loading and running world worked with two Gold clients. A finished house of the host appeared at the guest.
- 2,769 checksums of type 1 for turns 0 to 2,768 were equal on both clients. Other checksum types were not compared.
- When the host leaves, Gold changes its row from kind 1 to kind 2. The strict two-human guard then ended the guest. With the peer-leave switch the guest played on and was last checked at turn 1,391. A returning player or another world is refused in this laboratory mode.

## Ready state

The Ready event has class `0x42102439` and type 29. The same event means different things: History's guest leaves the slot and Ready fields uninitialised when it toggles, so they must not be read or sent.

| Frame | Layout |
| --- | --- |
| Request `S7READY` + `01` | 8 bytes magic, 16 sender id, 16 receiver id, u32 length 13, then class, type, guest connection id, `01` |
| State `S7RSTAT` + `01` | 50 bytes: 8 magic, 16 sender id, 16 receiver id, u32 length 6, u32 revision, host byte, guest byte |

- The guest sends only the wish to toggle. The Gold host's original code decides.
- The host then sends the state that it really has, read under the original configuration lock. Revisions must follow without a gap.
- The guest shows Ready through its own original event constructors and setters. The next toggle waits for the real change.
- Automatic lobby mode 3 is excluded; only manual mode 2 is used.
- Before the state frame existed, the Gold side changed while History's display stayed at 0.

The two-player frames are defined in `native/crossplay_ready.h` and `crossplay_ready_state.h`.

The host's lobby configuration is event class `0xBCFFB9E9`, type 25: map path, save path, eight slots of 11 bytes. Only connection ids are translated; Ready, private, AI, open and closed states keep their values (`native/crossplay_session_config.h`).

## Events and checksums on the wire

Each event starts with two u32 values and an async byte.

| Event | Rest of the payload |
| --- | --- |
| `CEndOfTurnEvent` | five u32, 29 bytes in total |
| `CGameStartEvent` | tag `Str_`, u32 length, path with final zero; length 0 without a path |

`CEndOfTurnBatchEvent` and `CLogicStateEvent` have variable content; examples are in `tests/fixtures/gold-native-event-payloads.json`. The original writers of Gold, Ubisoft History and Steam History produce the same bytes for these events, and every reader accepts the end-of-turn bytes of the others. This was shown in an emulator with synthetic values. It does not cover all commands.

## Local event observer

`native/crossplay_gold_local_observer.h` reports events that Gold sends only to itself (mode 0), such as the fresh start and neutral slot changes. Observers of outgoing network calls miss them. The event is always forwarded.

| VA | Role |
| --- | --- |
| `0xA4E430` | original event sender, 225 bytes, all checked before installation |
| `0xA4E4CF` | patch site, 10 bytes (lock call); execution continues at `0xA4E4D9` |
| `0x10F83DC` | network main pointer; manager vtable `0xF566CC` |

- A broadcast enters the same local branch at its second instruction. The hook therefore sits in the common branch, not at the mode-0 entry.
- Install the outgoing observer first and release it last. Only its own three replaced calls are accepted as known changes.
- The callback must not keep the event pointer. The hook belongs to one session and fails closed when the session changes.
- Registers, flags, x87/SSE state and `LastError` are restored around the callback.

## Fresh start hold

`native/crossplay_gold_start_hold.h` catches the original start event before Gold loads the world. Without it Gold would start before the other editions agreed.

| VA | Role |
| --- | --- |
| `0xA35EB0` | calling function, 254 bytes, all checked before installation |
| `0xA35F64` | patch site, 6 bytes (`89 5C 24 34 FF D2`); execution continues at `0xA35F6A` |

- The hook checks thread, session, sender, event type, host and an empty save path. The callback copies the event; the caller destroys it afterwards.
- The held event is never sent later. `Release` only restores the six bytes. `Rearm` drops the held start so that the next click is caught again.
- Clicking Start changes the setup: Gold closes open seats (state 2, Ready 1, own slot number) and sends neutral team changes. An agreement made before the click is not valid for the start; compare the setup again afterwards.

## Checks without the game

These tools run original code or compiled fixtures in an x86 emulator. They need `pefile`, Unicorn and your own executable, and write a new file below `work/`. They never call game code in Windows.

| Tool in `tools/gold` | Checks |
| --- | --- |
| `emulate_checksum.py`, `emulate_packet_headers.py` | checksum and packet header; arguments: executable, output |
| `emulate_gatherings.py` | session record writer; arguments: executable, output |
| `emulate_event_payloads.py`, `emulate_event_receivers.py` | event bytes; `--gold`, `--ubisoft`, `--steam-analysis`, output |
| `verify_gold_local_observer.py`, `verify_gold_start_hold.py` | hooks; `--gold`, `--thunk-executable`, output |

```powershell
python tools/gold/verify_gold_start_hold.py --gold <original-gold-exe> --thunk-executable work/<build>/crossplay_gold_start_hold_tests.exe work/<build>/start-hold.json
```

`native/build_crossplay.ps1` builds the fixtures. Do not start the fixed fixture images on Windows. If their addresses are occupied, the Windows version reports an exclusion, which is not a pass. The emulator covers neither C++ exceptions nor a complete installation of a hook.

## Open points

- The unnamed fields of the session record and most dynamic attributes are unknown.
- Reconnecting to a running match, a logout of the Gold account and evaluation of profile progress do not exist here.
