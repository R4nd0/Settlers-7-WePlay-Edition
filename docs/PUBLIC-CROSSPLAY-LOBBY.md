# Public crossplay lobby: plan (2026-12-07)

Owner requirement: "Crossplay muss immer möglich sein". A public lobby must
admit Gold, Ubisoft History and Steam History players, with any of them as
host, up to four humans plus AI, NEO-Logistics chosen when the map is created,
and save, rejoin and reload.

This is a plan. Implemented so far: the room fixes, the lobby gateway and
seat protocol (`tools/installer/crossplay_lobby.py`, qualified on loopback),
directory publishing (`crossplay_directory.py`), the backend actions
`lobby-create`/`lobby-join` (`crossplay_lobby_service.py`) and the launcher
waiting room. Released in rc4.18-dev.5 (Development, sequence 58). The live
directory was checked; EasyTier between separate machines was not (see
"Phase status").

## Decision 2026-12-08: crossplay is the only Internet path

After the two-PC test the owner decided: "Crossplay is the one and only option
and needs to work universal". In the launcher after rc4.18:

- **Öffentliches Spiel anbieten** always creates a crossplay lobby
  (`lobby-create`); there is no mode choice and no edition-only public game.
- The **Privat im Internet** tab and the private-invitation card are removed.
- A lobby starts with two to eight members (four until rc4.23-dev.1; [EIGHT-PLAYERS-PLAN](EIGHT-PLAYERS-PLAN.md)) of any editions (History + History,
  Gold + Gold included). The "at least one Gold and one History player" rule was
  policy only (`crossplay_lobby.startable`, `crossplay_room.LocalRoom`) and is
  gone; `CrossplayRoomBroker` and the native adapters never required it.
- `directory-list` marks only crossplay lobbies compatible; an edition-only
  listing from an older release shows as "Different WePlay version".
- The backend actions `internet-create`, `internet-join`, `directory-join`
  and Discord publishing for lobbies are no longer reachable from the launcher.

## Where the product stands (rc4.18-dev.4)

Found while running T9 on 2026-12-07:

| Path | Editions | Host | How players meet |
| --- | --- | --- | --- |
| Public lobby (`internet-create`, `directory-list`/`directory-join`) | one History edition only | that edition | public directory |
| Network crossplay (`crossplay-create`/`crossplay-join`) | Gold + one History edition | Gold only | private invitation |
| Mixed room (`crossplay_room.LocalRoom`) | all three, 2 to 8 members | any | loopback on one PC (lab, T5) |

- The directory compares `content_id` with the joiner's own `network_id`.
  Ubisoft History (`69bb83cc…`) and Steam History (`d87fe2d0…`) differ, so a
  Steam player sees an Ubisoft lobby as incompatible. Gold is refused outright
  (`gold_single_player_only`).
- The network pair (`crossplay_host.Host`, `CrossplayBroker`) allows exactly
  two launches, Gold host plus one History guest, and `HostGateway` accepts one
  overlay peer.
- The native room mode already does what the lobby needs. T5 qualifies all
  three editions, each as host, three humans plus one AI, save, new room and
  reload, with matching checksums. It runs only through a loopback broker.
- The room broker (`CrossplayRoomBroker`) authenticates each member by key and
  local source address `127.0.0.<slot+1>`. The room binding fixes, before the
  games start: member count, slots, host slot, map path, map slots and
  capacity. Members cannot join a running room.
- The production contract already says remote transport must end at the
  local broker and adds no remote native sockets. This plan keeps that.

The release skill's T9 (public lobby with three editions) therefore tested a
feature that does not exist. T5 covers crossplay only on one PC.

## Target

1. The host creates a public lobby in the launcher and chooses the map.
2. Gold, Ubisoft History and Steam History players see it in the directory as
   joinable and join it. Each launcher shows a waiting room with the members
   and their editions.
3. The host starts. All launchers start their games with the room binding.
   The host sets NEO-Logistics and the AI in the game lobby, as in the room
   mode today (`SendRoomLobbyNeo`).
4. Save via the game menu, everyone leaves, the host offers the lobby again
   with that save, everyone joins again, reload, continued play.

## Design

### Room over EasyTier

- The host runs `CrossplayRoomBroker` on loopback, as `LocalRoom` does.
- New multi-peer host gateway. It replaces the one-peer `HostGateway` for
  rooms. It accepts one tunnel per admitted overlay peer and connects each to
  the broker from that seat's address `127.0.0.<slot+1>`, so the broker's
  existing address and key checks stay unchanged.
- Each guest keeps the existing `EasyTierGateway`. Its game connects to a
  local port that tunnels to the host.
- Platform services stay local to each player: a Gold member runs its own Gold
  auth/config service with its seat key, a History member runs
  `HistorySessionService`, as `LocalRoom` does per player today.
- The host's own game and any local seats use loopback directly.

### Waiting room and seat protocol (new, launcher level)

The room binding must be complete before any game starts, so the launchers
gather first:

- After EasyTier connects, a guest's launcher opens a small authenticated
  control connection to the host's launcher. The connection runs over the
  overlay and is bound to the room session. The guest sends its edition, its
  name and its catalog digest for that edition.
- The host assigns a slot and a seat key, keeps the roster and pushes it to
  every member, so every launcher shows the same waiting room.
- On Start the host freezes the roster, creates the broker with one launch
  per member, and sends each member its room binding (slot, host slot,
  generation, map, map slots, capacity, key, identity). Everyone launches.
- Bounds: at most 4 humans, one seat per member, timeouts, and leave or kick
  before Start. A failed member aborts the start for everyone with a clear
  message.
- Reload uses the same waiting room: the host picks the save, the map and
  slots come from it, and the room gets a new generation.

### Directory

- A crossplay lobby is published with `content_id` = the crossplay catalog
  digest (the same for all editions), not an edition's `network_id`.
- `directory_list` / `directory_join` treat a row as joinable when its
  `content_id` equals the joiner's catalog digest and the package has
  `crossplay_mixed`. Gold is allowed in this path only.
- The join delivery carries the room invitation (EasyTier room plus session);
  the seat is assigned later in the waiting room, so the join request needs
  no edition.
- No change to the directory worker or its schema. Checked in
  `tools/discord-worker/src/directory.mjs`: it treats `content_id` as an
  opaque 64-hex value (host publish and join request) and only requires
  network revision 7 and a release label. If a field must be added after
  all, the worker deploy needs the owner (Wrangler device code).
- Old clients see a crossplay lobby as incompatible: its content ID is none of
  their network IDs. That is the existing, clear behavior.

### Launcher

- "Public Internet" card: create, browse and join for all editions, Gold
  included. Map choice for the host, from the maps the catalog admits for
  rooms.
- Waiting room: members, editions, Start button for the host, Leave for
  everyone, and progress through EasyTier, seat and launch.
- The existing same-edition public lobby stays as fallback until the
  crossplay lobby passes T9, then the card creates crossplay lobbies only.

## Phases

| Phase | Content | Done when |
| --- | --- | --- |
| P0 | Multi-peer host gateway and fixed-seat room over EasyTier, scripted (no directory, no UI). Host on the PC, one guest in Windows Sandbox, one local seat on the host. | Three editions, each as host once, matching checksums, save, new room, reload. Native room mode untouched. |
| P1 | Waiting room and seat protocol in the backend, private invitation code first. | Unit tests for roster, seats, Start and abort; P0 run through it. |
| P2 | Directory publish and join for crossplay lobbies, Gold allowed. | Lobby listed, joinable by all three editions, gone after close. |
| P3 | Launcher UI: card, map choice, waiting room, Start, reload flow. | Self-test; manual run through the UI. |
| P4 | T9 as defined, release as a Development build, then Stable after the usual gates. | T9 passes with NEO-Logistics on. |

## P0 findings (loopback room, History and Gold, 2026-12-07/08)

Observed in the lab copies, loopback only, no EasyTier yet:

- Room logic stays generic: any host edition, any mix of humans, CPUs,
  open and closed seats. The room mirrors the order a LAN host uses and
  reuses the guarded helpers of the two-human closed-slot bridge.
- The original Start closes every open seat (open to closed, Ready, own
  slot). The host now commits that closed roster again (offer, receipts,
  commit), synchronizes the teams again and recaptures the root. Guests get
  the neutral preparation identity for each closed seat. A History guest
  receives the original slot-closed event (subtype 55), because its
  configuration handler does not take over seats.
- Live play passed four layouts: History or Gold as host, seats 3/4 both
  closed or CPU plus closed. 227 to 370 matching turns, no mismatch.
- A saved game stores a closed seat as kind 4, controller 1, index = seat.
  The saved-AI reader accepts that row, and a CPU in any seat of the room.
- Save transfer: the original sender produces resident-stream packets at the
  lobby's frame rate (256 packets/s focused, a 4.4 MB save is ~23,800
  packets). Under CPU load, capture alone took 263 s. A fixed 240 s budget
  per guest therefore failed. Now the first guest gets each packet as soon
  as it is captured. A transfer fails only after 120 s without progress.
  Waiting for Ready after the transfer has no deadline.
- A guest may withdraw Ready after the teams were committed, until the host's
  Start is held. The host reopens the teams for the new roster, as before
  the commit.
- Gold as host: save via the game menu, new room, reload. The 4.5 MB save
  reached the History guest in 2,997 packets (~25 s), 1,100 matching turns.
- Lobby gateway on loopback (2026-12-08): two launcher processes, the host
  with `LobbyHost` and the room broker, the guest with `LobbyGuest` and its
  `SeatGateway`. The guest's game reaches the broker only through the
  gateway. A loopback stand-in replaces the overlay (as in
  `tests/test_crossplay_lobby.py`); EasyTier was not part of the run.
  - Gold host, History guest, CPU in seat 3 added after the guest's Ready:
    996 matching turns, save via the game menu.
  - New lobby, round 1: the Gold host loads the save, 539 matching turns.
    The same waiting room reopened (generation 2), both games relaunched,
    the save loaded again: 402 matching turns.
  - History host, Gold guest, CPU in seat 3: 405 matching turns.
  - No mismatch, no diagnostic error, every game exited with code 0.
- NEO-Logistics in rooms. A History host chooses NEO on the map screen,
  before the first room offer, as in a LAN session. The room refused that
  choice: NEO's hooks were installed only when the roster bound, and staging
  needed a complete room configuration. The checkbox showed ticked and the
  lobby said "AUS". The map screen now installs the hooks (same idempotent
  install) and stages the choice while no room offer exists. Observed:
  - History host, NEO on the map screen, CPU in seat 3: lobby "AN", NEO
    active in the world, 415 matching turns.
  - Gold host, NEO in the Gold lobby, CPU in seat 3: History guest "AN",
    821 matching turns, save; reload through a new lobby restored NEO on the
    guest, 418 matching turns.
- CPU seats: a room took only one CPU. It now keeps a set of CPU seats
  (`1u<<slot`, the form the world admission already used) with one choice
  per seat. The host offers each added CPU as its own configuration change,
  and guests apply added seats one at a time. Humans hold the first seats,
  so a four-seat room has CPUs in seats 3 and 4 at most. Observed: History
  host, Gold guest, CPUs in seats 3 and 4, NEO on: 185 matching turns,
  save; reload through a new lobby (24,074 packets) with NEO and both CPUs
  restored, 419 matching turns.
- A second START click while the first Start is held failed the room: the
  start hold treated it as a foreign start. Both start holds (History, Gold)
  now drop a repeated Start; the held one stays the only start.

## Phase status (2026-12-08)

Owner decision (2026-12-07): the two-client crossplay test runs both games on
this PC over loopback, because Windows Sandbox cannot run S7 (GPU-PV fails
D3D9 hardware vertex processing; persists after a reboot). The real lobby
protocol, gateways, broker and games run, but on one network stack.

| Phase | State | Evidence |
| --- | --- | --- |
| P0 | Done on loopback | Room fixes (closed-seat roster, NEO staged on the map screen, repeated START dropped); History and Gold hosts with NEO and reload |
| P1 | Done | Seat protocol and waiting room unit tests; History host + Gold guest through `LobbyService`: 318 turns, reload 331 turns, NEO restored |
| P2 | Done | Live directory with rc4.18-dev.5 packages: row published, Gold listed it as crossplay and compatible, join grant carried the `weplayx2.` invitation, list empty after close |
| P3 | Done | Launcher self-test; waiting room driven through the backend service with two game clients |
| P4 | Development done, Stable open | rc4.18-dev.5 published with T5 (three editions, each host, reload: Steam 108, Gold 133, Ubisoft 76 matching turns). T9 over EasyTier between two machines waived by the owner for this build; needs the second PC. Stable needs the owner's approval |

## P2/P3 status (2026-12-08)

Implemented, synthetic tests only:

- Directory: a hosted lobby publishes one row with the catalog digest as
  content ID (`LobbyReporter`, `LobbyListing`). The row follows the waiting
  room: open with free seats, full, or started while a room runs. The join
  grant carries the lobby invitation (`weplayx2.`); `join_lobby` accepts only
  a grant whose catalog digest matches. `directory-list` marks such rows
  `crossplay` and lists them as joinable for every edition, Gold included;
  Gold sees no other rows. `game_directory.join`/`HostBroker` take the
  invitation parser as a parameter; the worker is unchanged.
- Backend: `lobby-create` (name, map from `ROOM_MAPS`, mode, optional public
  listing) and `lobby-join` (private invitation through the private channel,
  or a directory `game_id`). One service thread owns the lobby; the request
  thread launches the game for each Start and returns to the waiting room
  after the match. Waiting-room commands (`start`, `kick:N`) reach the backend
  as a `State/lobby-<operation>` file, like the existing cancel request;
  Leave is the cancel request. Roster changes arrive as `lobby` events.
- Launcher: the Internet tab's "Crossplay (all editions)" route lets any
  edition create (map choice, optional public listing) or join (`weplayx2.`
  invitation). The waiting room shows members, editions and map; the creator
  starts the match. Gold shows the public lobby tab when the package has the
  directory; crossplay rows there open the same waiting room. The older
  Gold-host pair (`crossplay-create`/`crossplay-join`) stays in the backend
  but is no longer offered in the launcher.
- Observed with games (lab copies, loopback overlay stand-in, no EasyTier,
  no directory): two launcher processes drove `LobbyHost`/`LobbyGuest`
  through `LobbyService`, the backend's threading model. History host, Gold
  guest. Round 1: NEO on the map screen, CPU in seat 3, 318 matching turns,
  both games exited with code 0, both waiting rooms reopened. Round 2
  (generation 2): the host loaded a save, 24,074 packets, NEO restored on
  the guest, 331 matching turns, no mismatch, exits 0.
- Maps: Monhaim Valley is the only map verified in a room so far; the other
  four entries of `ROOM_MAPS` are standard four-player skirmish maps that
  still need a room run.

## Testing

- Unit tests per component: multi-peer gateway, seat protocol, directory
  compatibility, request validation. The offline suite stays green.
- One PC runs only one Windows Sandbox. Options for a third remote client:
  - a local seat on the host PC (covers the editions, but that seat does not
    cross EasyTier);
  - a Hyper-V VM;
  - the second PC.
  T9 must say which one was used.
- NEO-Logistics on in every run (owner request 2026-12-07).
- The release skill's T9 description gets updated to this design.

## Risks and open questions

- Real network latency and loss in room mode: so far only loopback is
  qualified. Watch checksums, the start barrier and file transfer of the save.
- Whether the host may change the map in the game lobby in room mode. The
  binding fixes it today, so the plan chooses it in the launcher.
- Several EasyTier peers through relays: timeouts and the existing overlap
  checks (`check_overlap`).
- Firewall and UAC prompts per member, as for the existing internet paths.
- Discord publishing of crossplay lobbies is out of scope for the first
  version.
