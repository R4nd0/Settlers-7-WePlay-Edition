# LAN and Internet connections

How the PCs find each other and which way the game data takes. For players: [LAN](../LAN-PLAYERS.md) ·
[LAN (Deutsch)](../LAN-SPIELER.md). Current state: "Play on LAN" connects copies of the same History edition directly.
WePlay Online connects all editions through a room of the launcher, over EasyTier
([PUBLIC-CROSSPLAY-LOBBY.md](../PUBLIC-CROSSPLAY-LOBBY.md), [OPEN-ROOMS-PLAN.md](../OPEN-ROOMS-PLAN.md)).

## Ports

| Port | Use | Where |
| --- | --- | --- |
| TCP 9110 | configuration and LAN control | coordinator |
| UDP 9111 | login and session service (PRUDP) | coordinator |
| UDP 9112 | LAN search; can be changed in the launcher, must be the same on all PCs | every PC |
| UDP 3074, 6200, 9103 | the game's own match traffic (Storm) | every PC |
| TCP 9113 | room gateway of a WePlay Online lobby | host, EasyTier address |
| UDP 9114 | announcement of a lobby in the LAN list; built, not used by the product | host |
| TCP 9115 | Map Forge variants between the PCs of "Play on LAN" ([why](SAVED-GAMES.md#multiplayer-map-variants)) | every PC, LAN address |
| TCP/UDP 11010 | outer connection of EasyTier; UDP also uses other ports for NAT | every PC in a room |

## Automatic LAN

### Finding the group

One PC runs the **coordinator** (hub): discovery, control service and session service. It does not have to be the host of
the match. `lan_autoconnect.discover_preferred` looks for one, otherwise the PC starts its own.

- Search: UDP broadcast on the private adapters with a fresh nonce; the source address of the answer counts. Each find is
  then asked for its state over HTTP (0.65 s, four at a time, at most 32). No address range is scanned.
- An active coordinator wins over an idle one. Between idle ones the lowest address wins, on every PC the same.
- Two searches in a row must agree, four tries at most. So two PCs that start together do not build two groups.
- Two active groups, a full group, another version or a found but unreachable coordinator end with a message. A second
  group is never started in silence.
- An idle coordinator stops after one minute, at the latest after 24 hours. If its PC goes, the group is gone; there is no
  move to another PC.
- A normal start ("Start S7") needs a coordinator for its own game too. That one is private (`WePlay S7`) and answers nobody
  else; the one of a LAN start is called `WePlay LAN`.

Several IPv4 addresses on one adapter are refused, because the source address cannot be chosen safely.

### Admission

Control format `s7-lobby-control-v1` under `/public/lobby/v1/`:

| Request | Use |
| --- | --- |
| GET `status` | number of members, content ID |
| POST `admit` | enter or renew, with the same content ID |
| GET `peers` | exact addresses and lease |
| POST `leave` | give up the own place |

At most eight addresses, one game each. The place is renewed every 3 s and ends after 15 s. The launcher writes the
addresses to a file in `LocalData`; the adapter reads it on a helper thread and allows only these peers. A failed renewal
never extends the permission. If Windows locks the file for a moment, it is read again as long as the last permission holds.

Things to know when changing it:

- The adapter's import guard is no firewall. It allows loopback and the listed peers only; IPv6 is not supported.
- `gethostname` and a bind to "any address" are turned to the LAN address, otherwise the game announces loopback.
- A finished **send** does not go through `WSAGetOverlappedResult`. The game reuses the same request without asking; only the
  kernel's final status counts. A receive must still pass the source check.
- An embedded Python has no script directory in its path. The hub adds its own; a normal Python hides this error.

LAN never turns the developer mode on. All multiplayer matches in the LAN are public; the "private" box is off, because
private ones are not in the list.

### Two peer transport

`--lan-address <own> --lan-peer <other>` allows exactly two private addresses, without coordinator. It is the older lab way;
the launcher uses `--lan-lobby`.

### Windows Firewall

Rules `S7LAN-<copy>-<0..3>-TCP/UDP` for the game, .NET, Python and the launcher's Python: every network profile, only from the
local subnet, no fixed port. They are made before the start with the rights of the launcher, so that Windows asks nothing
during the game. The full table, also for the rules of a room (`S7ET-...`), is in
[CROSSPLAY-USABILITY-PLAN.md](../CROSSPLAY-USABILITY-PLAN.md), "No Windows prompt while the game runs". The old script
`Configure-LAN-Firewall.ps1` makes rules for private networks only.

## LAN research: why the game's own LAN mode cannot be used

The History Edition still has a LAN filter and LAN flags. That is not a working LAN mode:

| Operation | Address | Finding |
| --- | --- | --- |
| Matchmaking | `EDAC10` | makes an online and a LAN object |
| Search | `EDA320` | true takes LAN (+10), false takes online (+0C) |
| Join from Lua | `84F050` | the LAN flag is argument **3** |
| Join in LAN | `EF8E00` (vtable `11411A4`, +24) | `mov al,1; ret 4`: reports success and does nothing |
| Create in LAN | `EF8F70`, `ED62D0` | still wants online login (`ED7230`) and NAT (`ED7270`) |

So a LAN match of WePlay is an **online** match of the game with a service in the LAN. A visible LAN menu or a function that
returns success proves nothing. Archive for these findings: `Interface.bba`, SHA-256
`766ae21ef06709309a68fb5bb792b0fd56373c668f02140122eef181917b0b94`.

Starting a copied executable of the original made Ubisoft Connect start the installed one instead. The probe in
[tools/research](../../tools/research/README.md) therefore checks path and hash of the process.

## Message driven network pump

**Fault.** Seen on rc4.14 (Ubisoft, two people, late in the match): the game froze until the mouse moved; after about five
seconds the other player saw a blocking player. Units jumped.

**Cause.** The local platform reports "offline" (`UPLAY_USER_IsInOfflineMode` = 1). The main loop then skips the original
network update:

| Address | What it does |
| --- | --- |
| `EC7565`..`EC75AC` | for **each window message** calls `4C8010`, which calls `UPLAY_Update` |
| `EC7632` | **each frame** asks for offline (`4C7CE0`) |
| `EC763C` | offline: skips `52B360`, `ECA140`, `ED7950` (network update, `ED3BA0`, `CBC710`) |

More addresses of this loop: [PROTOCOL-ADDRESSES.md](PROTOCOL-ADDRESSES.md#network-pump).

WePlay ran the network from `UPLAY_Update` only. Without mouse or keys there are no messages, so no turns and no ACKs.
Early in a match the player clicks all the time and hides it.

**Fix.** `QueryOfflineModeAndPumpFrame` replaces the question at `EC7632` (Steam `EC6D22`; bytes `8B 50 28 FF D2`). It returns the
original answer and, if that is offline, runs `PumpOfflineBootstrap` once per frame. The pump keeps its checks for thread
and re-entry. Gold has another platform bridge and is not affected.

**Ruled out: too much load.** The save of the report ran at 9.99 turns/s without any input; one turn cost about 2.8 ms of a
100 ms budget. In its replay 44,112 turns took 77.8 minutes, 9.45 turns/s: stalls, not load.

**Test rule.** A multiplayer test must also run without mouse and keyboard.

## Network content: who may play together

`compatibility.json` lists all files of a copy. Two different checks use it:

- `verify()`: every file of the own copy is as installed.
- `network_id()`: do two copies match for playing? SHA-256 over the format `s7-play-content-v3`, the protocol label
  (`NETWORK_PROTOCOL`) and the hashes of the files under `Base/`.

Left out of the network ID on purpose:

- `base/support/vc_redist.x64.exe` and `vc_redist.x86.exe`: never used in a match, and not all installations have them.
- `base/bin/d3d9.dll` and `dxvk.conf`, but only when both have the pinned hashes and the profile is
  `dxvk-3.1.1-d3d9-60-v1`. **Graphics are the matter of each PC.** Before that, a guest had to take the host's
  renderer, and a PC without a suitable GPU could not join (`renderer_unsupported`).

An unknown proxy DLL or a changed file stays in the ID. Older IDs are not accepted. Change `NETWORK_PROTOCOL` when service or
room messages change. Rooms of WePlay Online compare a catalogue digest that is the same for all editions; the network ID
differs between Ubisoft and Steam.

A match with DXVK on the host and Windows D3D9 on the guest had 451 common turn checksums, all equal (one PC).

## Internet options: why EasyTier

The wish was: no server of our own, no account, part of the launcher.

| Option | Verdict |
| --- | --- |
| **EasyTier** (LGPL 3) | chosen. A helper program, Windows, direct connection or relay, no account. Sockets of the game stay as they are |
| ZeroTier | needs its own installation and an account that approves each PC; broadcast works. libzt has its own sockets and would not carry the game |
| Radmin VPN | free, but addresses 26.x, which our checks for private addresses refuse |
| Tailscale | no Ethernet broadcast, addresses 100.64.x are refused too |
| Hamachi | five PCs, addresses 25.x |
| SoftEther | good, but somebody must run a server |
| n2n | needs a reachable supernode |
| libjuice, rustp2p | libraries: discovery, control, service and game sockets would all need a bridge, plus encryption |

"Without a server" still means: public nodes help to find each other and, if NAT forbids a direct way, pass on the
encrypted data. A direct way between any two home networks cannot be promised.

If another network is ever allowed: check adapter, membership and the exact peer in Python, C# and the adapter alike. Never
allow a whole range such as 26.0.0.0/8.

## EasyTier security

Runtime: pinned EasyTier 2.6.4 with our patches and without Npcap
([build and patches](../../tools/easytier/README.md)). Each file is checked by hash before use.

**Consent.** Nothing connects before the player has agreed. The launcher asks once for each version of the text and keeps
the answer; it can be taken back in Settings, Network.

**What the tunnel lets through** (`easytier_runtime.room_acl`). In, out and forward are closed by default; forward has no
exception.

| Kind of room | Open |
| --- | --- |
| WePlay Online lobby | TCP 9113 to the host, nothing else |
| old edition room (`internet-create`, no longer offered by the launcher) | UDP 3074, 6200, 9103, 9111, 9112 in the room; TCP 9110 to the coordinator |

- Only the room's own /24 and the own exact address. Off: IPv6, exit node, DNS, UPnP, KCP, QUIC, SOCKS.
- Our patch refuses broken and **fragmented** IPv4 packets. A filter on ports cannot judge a later fragment.
- Encryption AES-GCM. The management port is on loopback at a random port.
- The firewall rule for the EasyTier core has TCP 11010, but any UDP port, because NAT needs changing ports.
- Leaving the room removes adapter and rules.

A test with a real adapter and a sender without any filter reached the open ports and none of the closed ones (also not
SMB and RDP).

**Limits.** The room secret is a key: who has it is in. A single guest cannot be thrown out of the network; close the room
and open a new one. The filter does not protect against faults in the game itself or against flooding.

## Internet readiness

**Fault.** The public node of an old release was gone (its name no longer resolved). The host had a working adapter with
nobody else in it, and the launcher called that "ready". No guest could ever come in.

**Rules since then:**

- The address of the public node is a fixed number in `internet_room.PUBLIC_BOOTSTRAP`, taken from the relay list of EasyTier.
  It is a community service and may vanish. Change it there; old invitations keep the old one.
- A host is ready only when the connector reports `CONNECTED` = 0 (1 is disconnected, 2 connecting). An unknown state or a
  wrong address counts as not ready. Failure: `internet_relay_unavailable`.
- A guest is ready only when the host is in its peer list.
- A direct room does not use public nodes and does not switch to a relay in silence.

An own adapter with an address says nothing about the connection.

## Network reliability

Two faults of the local service, lost early requests and login from a foreign thread, are explained in
[PROTOCOL.md](PROTOCOL.md#two-faults-that-must-not-come-back). In short: an ACK may only go out when the message is really
taken in, and nothing of the game is touched outside its own thread.

Neither of them was the cause of a desync. Desyncs came from different start data of the simulation
([SAVED-GAMES.md](SAVED-GAMES.md)).

## QUIC assessment

Looked at in November 2026, from sources only, nothing measured. Result: **stay with UDP over EasyTier.**

- The game already has reliable and unreliable messages over UDP. A reliable QUIC stream around it would hold back later
  packets behind a lost one, and the inner repeats would stay.
- Only QUIC DATAGRAM would fit. It cannot split packets, so the size limit has to be handled.
- EasyTier's `enable_quic_proxy` is for TCP in the tunnel. Its `quic://` transport is a stream. Our build has no QUIC at all.
- `System.Net.Quic` needs Windows 11 or Server 2022; we support Windows 10.
- Replacing the game's own protocol would mean rebuilding order, repeats and saves in closed x86 code.

If a measured problem comes up: put DATAGRAM **outside** around the unchanged game, and compare the 95 and 99 percent
latency, loss, CPU, save transfer and long matches with the present way.

## In-game invitations

The lobby button "Invite" called the Ubisoft overlay, which does not exist here. `tools/game-directory/host_invitation.lua`
replaces it and the friend invitation:

| Mode | Button |
| --- | --- |
| LAN | explains that the others press "Play on LAN" and join |
| private or public edition room, creator | asks the launcher to show the code; the launcher no longer offers such rooms |
| guest | says that the creator invites |
| otherwise | says that there are no invitations here |

Bridge (`ingame_invitation.py`): the launcher writes `invitation-ui-v1.txt` with mode and a nonce; the click creates
`invitation-open-v1.txt` with that nonce only. No code or room secret is ever in these files. Clicks within two seconds
count once.

## Labs

- [tools/lan_lab](../../tools/lan_lab/README.md): several LAN players on one PC over loopback. Never add an address to a real
  adapter: on a DHCP adapter it switches DHCP off and cuts the connection.
- `diagnose_lan.py` and `LAN-Status.cmd` in `tools/installer`: state of a LAN copy.

## Open

- LAN between two separate PCs has to be tried by hand; the lab does not touch firewall and adapters.
- Direct and relayed Internet matches, the packet size and delay on real lines are not measured.
- The coordinator cannot move to another PC.
