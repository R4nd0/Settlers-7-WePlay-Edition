# One-click Join and play-from-the-game: plan (2026-12-08)

Status: plan, nothing implemented. Owner direction of 2026-12-08:

> The player has the launcher, sees the open lobby, clicks Join and that
> actually starts the game for him. Also there is an in-game "WePlay" thing,
> we want to use this, too. In theory, I don't even want all these different
> launch options – just start S7 and then decide inside the game whether solo,
> LAN or WePlay. The launcher's lobby is additional.

Builds on [PUBLIC-CROSSPLAY-LOBBY.md](PUBLIC-CROSSPLAY-LOBBY.md) (crossplay
is the only Internet path, any edition mix) and
[MIXED-ROOMS.md](gold/MIXED-ROOMS.md#room-and-transport) (room transport
and native admission).

## What the player sees (target)

| Where | Action | Result |
| --- | --- | --- |
| Launcher | **Start S7** (one main button) | S7 opens to its main menu. Solo, LAN or WePlay is chosen in the game. |
| Launcher, lobby list (extra) | **Join** on an open lobby | S7 starts and the player is in the host's game lobby. Nothing else to click. |
| In game, Multiplayer | **WePlay Online** | Lists the open crossplay lobbies, with **Join** and **Create lobby**. |
| In game, WePlay Online | **Join** | The player is in the host's game lobby. |
| In game, WePlay Online | **Create lobby** | The host's game lobby opens and is listed for everyone. |
| Host's game lobby | Ready, AI, NEO, save, **Start** | As in any original multiplayer lobby. No launcher waiting room. |

The game lobby is the waiting room. Players can join until the host starts
the match. Leaving before the start frees the seat.

## What stands in the way today

1. **The room is fixed before S7 starts.** The launcher builds a
   `RoomBinding` per player (slot, host slot, map, capacity, generation, keys)
   and hands it to the game in its environment at process start
   (`platform_standalone.launch(crossplay=…)`,
   `WEPLAY_CROSSPLAY_ROOM_V2`). The broker (`CrossplayRoomBroker`) takes the
   full list of launches in its constructor and sends the roster only after
   every expected member has authenticated. Nobody can join later.
2. **Every game starts at the host's launcher Start.** `LobbyService` waits for
   Start, then all launchers start S7 together (`next_start`). This is the
   launcher waiting room the owner finds complicated.
3. **The in-game WePlay Online browser uses the old path.** Its Join
   (`tools/game-directory/session_list.lua`) closes S7, the launcher restarts
   it in the host's EasyTier room and the player still picks the LAN game by
   hand. It lists edition-only games, not crossplay lobbies.
4. **Native admission expects the whole roster at once.**
   `RoomLobbyAdmission` exchanges participant metadata after all members are
   present and needs agreement on the map slots before enqueuing member events.

## Plan

Each phase ends with a test gate. Report observed game behaviour separately
from synthetic results, as always.

### Phase 1 – Open rooms (the base; largest part)

Goal: a room starts with the host alone. Members join and leave while the
host's game is in its lobby, until the host starts the match.

- **Broker:** start with the host's launch only. Accept a new member
  (fresh key, next free transport slot) while the room is in the lobby state;
  close admission at the native match start. Send roster changes
  (member added / member left) to every member as a new event kind. Keep all
  existing bounds, authentication and per-member keys.
- **Binding:** a joiner's `RoomBinding` is created at Join time from the
  current roster (its own slot, host slot, map, capacity, generation). The
  host's binding no longer implies the final member count.
- **Native adapters (Gold, Ubisoft History, Steam History):** turn the
  one-shot admission into incremental admission. On "member added": run the
  original participant event for that member, its acknowledgement barrier and
  roster readback, and place it in the next free human map slot. On "member
  left" before the start: the original leave event, seat freed. The started
  roster stays fixed exactly as today (turn routing, CRC, save are unchanged).
- **Lobby service:** `LobbyHost` starts the host's S7 when the lobby is
  created. `LobbyGuest` starts the guest's S7 right after Join. The launcher
  Start button and `next_start` round trip go away; the in-game Start is the
  only Start.
- **Reload:** the host loads the save in the game lobby; players who are in the
  room get the save as today. A new room generation is only needed after the
  match ends.

Gate: unit tests for broker and lobby; loopback lab (T5 style) with late
joins in every order – each edition as host, guests arriving one by one, a
guest leaving and another taking the seat, then save and reload with matching
checksums.

### Phase 2 – One-click Join in the launcher

- Join in the lobby list = EasyTier consent (first time) → join the lobby →
  S7 starts in the host's game lobby. No waiting-room screen; the launcher
  shows only progress and a Leave button while S7 runs.
- **Öffentliches Spiel anbieten** = create the lobby and start the host's S7
  straight into its game lobby.

Gate: launcher self-test; T9 over EasyTier (host on this PC, guest in Windows
Sandbox or the second PC).

### Phase 3 – WePlay Online in the game

- The existing in-game **WePlay Online** button lists crossplay lobbies
  (same rules as the launcher list: only crossplay rows are joinable).
- **Join** and **Create lobby** in the game call the launcher backend over the
  existing local bridge (fixed commands, nonce, rate limit; no secrets in Lua).
- Remove the old "restart, then pick the LAN game" text and path.

Two ways to get the joining S7 into the room (decision needed, see below):

- **3a – Restart (smaller):** the game closes and the launcher starts it
  again straight into the host's lobby (one loading screen; no manual steps).
- **3b – Late binding (bigger):** the running S7 receives its room binding
  from the launcher through the local bridge instead of the environment, so
  no restart. Needs the adapters to set up the room transport after process
  start, under the same image/ABI guards.

Gate: in-game join and create on each edition, observed in the game.

### Phase 4 – Launcher reduced to "Start S7"

- Home page: one main **Start S7** button. The Solo/LAN/Internet cards go away;
  LAN and WePlay are chosen in the game's Multiplayer menu.
- The lobby list stays as an extra tab. Graphics, updates and help stay.
- LAN: the game's own LAN browser needs the LAN room (`lan_hub`) running.
  Either start it with every **Start S7**, or start it from an in-game LAN
  entry through the bridge. Decide after phase 3.

Gate: launcher self-test, T4 upgrade test, release tests per the release skill.

### Clean-up after phase 4

Remove the backend actions that are no longer reachable: `internet-create`,
`internet-join`, `directory-join`, Discord publishing of lobbies, the launcher
waiting-room UI and the old in-game restart path.

## Risks

- **Native incremental admission** is the hard part. Each edition's original
  lobby must accept a participant event while it already has members, with the
  same guards as today. It needs fresh lab evidence on all three editions.
- **EasyTier consent and UAC** at the first Join cannot be skipped; it stays
  one dialog per copy.
- **Late leave and rejoin** during the lobby must not leave stale native
  routes. The started roster must still be exactly the native one.
- **Release gates:** T5 and T9 must be rerun with late joins; the existing
  "all members at once" evidence does not cover it.

## Owner decisions (2026-12-08)

1. In-game Join works **without a restart** (option 3b, late binding).
2. The map is chosen in the **in-game lobby** only; the launcher no longer asks
   for a map when offering a lobby.
3. **LAN is always started** with **Start S7**.
4. Order: left to the developer; see "Order of work" below.

## Order of work

Late binding comes first. Every other phase depends on it: with LAN always
started and the mode chosen in the game, every S7 starts the same way and
joins a room later. One-click Join from the launcher then becomes "start S7,
then bind it", the same path as an in-game Join.

| Step | Content | Gate |
| --- | --- | --- |
| A | Late binding spike on one edition (Ubisoft History): S7 started in LAN mode joins an existing fixed room from its main menu, without a restart | Observed in game: the client reaches the host's lobby of a loopback room and plays with matching checksums |
| B | Late binding for Steam History and Gold | Same, per edition, each as guest and as host |
| C | Open rooms (phase 1 above) on top of late binding | Loopback lab with late joins and leaves, save and reload |
| D | In-game WePlay Online: list, Join, Create lobby (phase 3) | In-game join and create on each edition |
| E | Launcher: **Start S7** (with LAN), lobby list Join = start S7 and bind (phases 2 and 4) | Self-test, T4, T5, T9 |

## Step A: what late binding has to change

Facts from the current adapter (`native/standalone_entry.cpp`,
`native/crossplay_production_launch.cpp`, `native/gold_startup.cpp`,
`native/runtime_config.cpp`):

- The DLL entry gate reads the room handoff from the environment once
  (`PrepareLaunch` → `ReadLaunch`, `WEPLAY_CROSSPLAY_ROOM_V2_*`) and fixes the
  mode for the whole process (`CurrentLaunch()->mixed`, `IsRoom()`).
- Mode-dependent setup runs before the game's own entry point:
  - History: per-copy instance isolation (`IsolateHistoryRoomInstance`), the
    offline bootstrap's `mixed_crossplay` flag, and either the LAN network
    guard or the room's loopback guard.
  - Gold: `IndependentSessionPrepare` patches, `ConfigureGoldLoopbackGuard`,
    `LocalLoginInstall`.
  - Both: `PrepareRuntime` for the room runtime, after the UI console bridge
    is installed.
- The room transport (`Channel::StartRoom`), native admission and turn
  routing already run after startup, from the original lobby.

Design for late binding:

1. **One startup for every launch.** The entry gate always installs what a room
   needs, dormant: instance isolation, the room runtime, the participant-event
   bindings and the UI console bridge. LAN stays active as it is today.
2. **Binding over the bridge.** The launcher delivers the room binding (the
   same fields as `WEPLAY_CROSSPLAY_ROOM_V2_*`) through the existing local
   console bridge, after a fixed request from the game (nonce, fixed command,
   size limits; no secrets visible to Lua). `ReadLaunch` gets a second source;
   the parser and validation (`ParseRoom`) stay the same.
3. **Switch only in the main menu.** Binding is accepted only while no native
   session exists (`SessionIsInSession` false). On binding: stop LAN discovery
   and its guard, switch the network guard to the room's loopback rule, start
   the room runtime, then open the original session browser.
4. **Way back.** Leaving the room returns to the main menu and restores LAN
   mode, without a restart.

Unknowns the spike must answer, in this order:

- Can the original online/login layer (offline bootstrap) switch from LAN to
  the mixed-crossplay configuration while the game runs? If it cannot, the
  bootstrap must start in a mode that serves both, or the spike fails.
- Can the network guard be swapped at runtime without a window where the game
  could reach other addresses?
- Does Gold's local login (`LocalLoginInstall`) need to run before the game's
  entry point, or can it run later?

If the spike shows that one edition cannot switch without a restart, the plan
stops there and goes back to the owner: either a restart for that edition
(option 3a) or deeper native work.

## Step A findings (code reading, 2026-12-08)

Answers to the three spike questions for History, from the adapter sources:

1. **Bootstrap (LAN vs room).** The offline bootstrap installs the same local
   platform in LAN and in room mode. The only difference that matters for a
   room is the LAN NEO map patches: they are installed in LAN
   (`install_history_neo = local_connect_probe && !mixed_crossplay`) and hook the
   same original comparator addresses (0x782ee0, 0x78f380, 0x782280, ...) that
   the room's own NEO policy hooks on demand. They are released with the
   original bytes when the room binds (`ReleaseLanNeoPatches`) and restored if
   the room fails to start (`RestoreLanNeoPatches`).
2. **Network guard.** No swap is needed. The LAN guard already allows loopback
   (the room transport runs on 127.0.0.x), so a LAN process is a superset of a
   room process. The room channel uses its own sockets, not the game's guarded
   ones. LAN stays active while in a room, as decided (LAN always started).
3. **Gold local login** is not touched in this slice (Gold comes in step B).

Also found:

- The UI console bridge (`weplay-crossplay-v1:<command>`) is installed in every
  launch, not only rooms. Commands are capped at 80 characters, so the room
  secrets cannot travel through it. The launcher writes them to
  `<profile>/weplay-room-handoff.v2` (same fields and limits as the environment
  handoff) and the game takes them with the short command `bind-room`.
- The room Lua (`tools/gold/mixed_*.lua`) already reads the mode from the
  console at run time, so the in-game UI follows a late bind.
- The room's one-time instance rename (`IsolateHistoryRoomInstance`) exists for
  several copies on one PC in the lab. It is not applied on a late bind.
- Not solved yet: the room binding still fixes member count, map and map slots.
  Open rooms (step C) and the in-game map choice have to relax that.

### Implemented in the first slice

- `ParseRoomHandoffText` (native): the environment handoff as text, same keys
  and limits, exact key set, Gold ports only for Gold.
- `BindRoomFromText` / `BindRoomFromFile` / `UnbindRoom` (native context): bind
  once, on the owner thread, only a process that started unmixed; the file is
  deleted when read, valid or not; at most 4096 bytes; no reparse points.
- `LateBindRoom` (native runtime) and the console command `bind-room`:
  bind, swap the LAN/solo NEO hooks for the room's own NEO hooks (NEO works in both, public lobbies included), start the room runtime; on any failure
  the launch is unbound and the LAN patches are restored.
- `RoomBinding.handoff_text` / `write_handoff` (launcher): the same fields as
  the environment, written exclusively to the profile folder.
- Tests: `crossplay_late_bind_tests.cpp` (108 checks) in
  `build_crossplay_production.ps1`; `test_crossplay_session.py`.

### Not done yet (this slice)

- A run in the game: a History client started in LAN mode that binds a room
  from its main menu, joins a host and plays with matching checksums.
- NEO in a late-bound room (owner, 2026-12-08: NEO is not LAN-exclusive and must work in public lobbies): host and guest choose NEO in the in-game lobby, the room's NEO hooks install after the bind, and the match plays with matching checksums, as the rooms started with a handoff already do.
- The in-game session browser flow after the bind (the room Lua pages are
  created when the browser opens, so the bind must happen before it).

### Lab result 1 (2026-12-08): late bind reaches the room (observed in the game)

Two History lab copies on this PC (Steam History host with the room handoff in
its environment; Ubisoft History guest started as a plain game), both with the
new adapter (hash d6e3950e8cf3..., lab-pinned only). The guest reached its main
menu, the launcher side wrote `weplay-room-handoff.v2` and sent `bind-room`
through the lab Lua bridge:

- Guest mode before: `solo`. `bind-room` answered `1`; the handoff file was
  gone (read once, deleted); guest mode after: `room-guest`.
- The room broker listed both members as authenticated; guest and host both
  reported phase `connecting`, which is where a normally started room waits
  for the in-game lobby. No rejections. Both games exited with code 0.
- Not yet shown: session creation by the host, the guest joining it, NEO, a
  played match with matching checksums, and a Gold member.
- Lab-only shortcuts, not product behaviour: the adapter hash was admitted by
  patching the pin lists and the catalog adapter check in the lab script; the
  per-copy graphics profile check was skipped because the swapped adapter does
  not match its manifests. A release needs the hash as a real pin
  (`platform_standalone`, `crossplay_content.renderer_adapter`).

### Lab result 2 (2026-12-08): the room menu follows after a main-menu return

The room's routing kernel (`mixed_main.lua`) reads the mode once, when the main
menu is created. A process that was solo at that moment never gets it, even
after a successful bind (the guest stayed on its main menu). The game's own
`state.returnToMainMenu()` rebuilds the menu scripts without a restart. In the
lab, on the late-bound Ubisoft guest:

- `bind-room` then `state.returnToMainMenu()`: mode `room-guest`, the guest
  opened its prepared lobby page by itself (start/AI/chat widgets) and the
  runtime phase went `admitting`. No restart.
- Product consequence: after a successful `bind-room`, the in-game Lua calls
  `state.returnToMainMenu()` (only from the main menu or session browser, never
  in a session).
- `debug.getupvalue` is not available in the game's Lua, so the host's map
  choice in the creation page cannot be scripted that way. The host lobby
  (create session, Monhaim map, guest admission, NEO, a played match) is
  therefore still open and needs the click-based acceptance driver or a new
  scripted map choice.

Lab setup (not in the repository): `lab/late_bind.py` in the xp-only lab folder
(two History copies, new adapter, lab-only pin patches); network scope rules
for the two lab copies are still installed and must be removed with
`platform_standalone.configure(root, 'remove')` when the lab ends.

### Lab result 3 (2026-12-11): scripted match with a late-bound guest, with and without NEO

Same two History copies (Steam host with the room handoff, Ubisoft guest started
as a plain game and bound later), same lab-pinned adapter. Everything below was
driven through the Lua bridge and the console commands, no mouse or OCR:

1. Guest: `bind-room`, then `state.returnToMainMenu()`; it opened its prepared
   lobby page by itself.
2. Host: browser, Create session. The creation page picks its map from its own
   list, which cannot be scripted (no `debug.getupvalue`). The lab wraps
   `Network.SessionCreate` and `map.loadSetupMapConfig` in the host's Lua so
   they get the room map (`room-map` console command); then OK. The host
   created the session on Monhaim Valley and went to `roster-bound` with the
   guest in the lobby. (Lab shortcut only; in the product the host picks the map
   in the game lobby by hand.)
3. Guest READY, host START.
4. Plain match: both clients ran 2,207 finished turns each, identical turn by
   turn within one turn of sampling, 0 CRC mismatches, 0 diagnostic errors;
   both exited with code 0.
5. NEO match: the host staged NEO on the lobby (`weplay-crossplay-neo-v1:stage:1`,
   answered `1`); host and guest both reported NEO selected after the start;
   about 1,470 finished turns on both, 0 CRC mismatches, 0 diagnostic errors;
   both exited with code 0.

So a History client that started without a room joins a room later, reaches the
bound roster, starts a match and plays it, with and without NEO, without a
restart. The per-turn summary reports `common_finished_turns: 0` because it
counts three sources; the per-source counts are the evidence.

Still open for step A: the same with Steam History as the late guest and with a
Gold member (step B), a save and reload in a late-bound room, and the host side
of a late bind (the host also starting as a plain game).

## Status after the autonomous run (2026-12-11)

Done and verified:

| Plan item | State |
| --- | --- |
| Step A, History late bind | Native bind, console command, handoff file, LAN-NEO swap; Ubisoft and Steam as late guest each played a scripted match with NEO (about 950 to 1,470 turns, 0 CRC mismatches, exit 0). Lab only until the adapter hash is a release pin. |
| Lua: take the room after a plain start | `mixed_main.lua` polls `bind-room` once a second outside sessions (History only) and calls `state.returnToMainMenu()` when bound. Lupa tests pass. Reaches players only with the next package build (new archive hash). |
| Phase 3, in-game list | The in-game WePlay list now enables crossplay lobbies only (other rows: "Andere WePlay-Version"); the chosen lobby closes S7 and the launcher joins it (`directory_game_id` hand-over restored, self-test covers it). |
| Crossplay-only launcher | Done earlier (branch `claude/public-crossplay-only`). |

Not done, with the reason:

- **Step B, Gold late bind:** done natively, see "Gold late bind: result" at the end (real Gold in the lab, 2026-12-11).
- **Step C, open rooms.** Native admission (`RoomLobbyAdmission`) and the WPX2
  broker take the complete roster, map and map slots at start. Growing a roster
  in a live lobby means incremental admission in all three adapters. Two
  cheaper variants came out of the lab work and are worth deciding between:
  1. *Reserved seats:* the host fixes the number of humans (2 to 4) when the
     lobby is created; joiners take free seats, start S7 at once and sit in their
     prepared lobby until every seat is taken (the broker only sends the roster
     when all members are authenticated, so this needs only Python: free a seat
     when a member leaves before the roster is sent, per-seat keys up front).
  2. *Map before guests:* the map is part of the binding. With the host picking
     the map in the game lobby, the host's pick has to reach the launcher first
     (the lab does it by wrapping `Network.SessionCreate` in Lua), so guests bind
     after the host's session exists; the host would also bind late.
  Broker part of variant 1 is in: `CrossplayRoomBroker(open_seats=True)` frees a
  seat when its holder leaves before the complete roster went out and retires
  the room only after that (loopback test in `crossplay_room_broker_tests.py`).
  Still missing: the lobby service that creates the broker with all seats up
  front, hands a free seat to each joiner, and starts S7 at Join.
- **Step D, in-game Create lobby and an in-game Join without closing S7.** The
  in-game Join still closes S7 and the launcher joins; the no-restart Join needs
  steps B and C plus a launcher-to-game request channel.
- **Step E, launcher reduced to Start S7 with LAN always started.** Not started:
  it only makes sense once Join no longer restarts S7, and starting LAN for every
  solo player adds a Windows network rule prompt that needs a decision.
- **Release pins.** The new History adapter hash, the changed archive (Lua) and
  the catalog adapter list are release-time pins; the lab patched them locally.

### Lab result 4 (2026-12-11): a guest joins after the host's lobby exists and S7 starts at the join

Open seats (commit e5b6ad3): the room and the host's launch exist when the lobby is
created; a joiner gets a free seat and its start message at once. Lab with the
two History copies, using `OpenRoomBroker` directly (no launcher UI):

- The Steam host started with the room handoff, created its session on the room
  map (members `[1]`, phase `connecting`, in session), and waited.
- 5 seconds later a seat was assigned and the Ubisoft guest's S7 started with
  its room handoff (no late bind needed). The broker sent the roster as soon as
  the guest authenticated, the host went to `roster-bound` within about 8
  seconds, no rejections, and stayed there for the 60 seconds observed.
- Lab limit: injecting the Lua bridge into a room guest after the roster went
  out ended the room (host `failed`) in three runs (injection 12, 24 and 45
  seconds after the guest start), while an uninjected guest stayed stable. So
  READY and START could not be scripted in this scenario; the match itself was
  shown earlier with a late-bound guest (results 2 and 3), which injects before
  the room forms. The cause of the injection sensitivity is not investigated.

Status of Step C: variant 1 (reserved seats) is implemented in the backend and
the launcher (seats chosen at creation, joiners start S7 at once, the match is
started in the game when all seats are in). Not covered: a guest leaving and a
new one taking the seat with real games (unit tests only), more than two humans
in the lab, Gold, and saves/reload in an open-seat room (a reload is a new lobby).

### Final status of the autonomous run (2026-12-11)

| Step | State |
| --- | --- |
| A, History late bind | Done in the lab (Ubisoft and Steam as late guest, plain and NEO matches). Release needs the adapter pin, the archive hash and the catalog entry. |
| B, Gold late bind | Done (lab, real Gold): a plain Gold start takes a room through `bind-room`; see the result section. Launcher side for Gold (in-game choice, service name) open. |
| C, open rooms | Done as reserved seats: the host fixes 2 to 4 human seats, the room and the host's S7 exist from the start, joiners take a free seat and start S7 at once, the match is started in the game when all seats are in. Unit tests plus lab result 4. |
| D, in-game list | The in-game list shows and joins crossplay lobbies only. Join still closes S7 and the launcher joins (the new seat starts S7 straight into the lobby); a no-restart in-game Join and an in-game Create lobby are not done. |
| E, Start S7 | The home card now reads "Start S7" and starts History LAN-capable (LAN is always on); LAN, WePlay Online and solo are chosen in the game. The separate LAN and Internet cards remain as shortcuts to the launcher's lists. |

Open: Gold (B), the no-restart in-game Join, an in-game Create lobby, the
host's map choice in the game lobby for the binding (today the launcher's map
choice is enforced in the host's Lua), release pins, and three-edition runs of
the open-seat flow (T5/T9) once a package with the new adapter and archive exists.

### In-game Join without a restart (2026-12-11, built, dormant until release)

- **In-game list:** `session_list.lua` asks the adapter (`weplay-crossplay-v1:late-bound`); an
  adapter that carries bind-room keeps S7 running after the join request,
  shows "joining", and reports a failure after 120 seconds. Other adapters keep
  the restart flow.
- **Backend:** `crossplay_late_join.LateJoin` (thread in the play operation of a
  LAN-started History game) takes the chosen lobby from the directory bridge,
  waits for the launcher's consent (`directory_switch` with `late`, answer
  `late-join:yes|no` through the operation's command file), joins the lobby over
  the overlay, receives its open seat at once, attaches the running game to the
  seat's runtime and writes the room handoff file. The game's menu scripts then
  bind it and return to the main menu in room mode (lab results 2 to 4).
- **Launcher:** shows the consent dialog for the running game and answers the
  operation (`Receive` of `directory_switch` with `late`); self-tested.
- **Gate:** `platform_standalone.LATE_BIND_ADAPTERS` is empty. The release that
  ships the bind-room adapter (and the menu scripts that poll for the room) adds
  its hash; until then nothing of this runs and the restart flow stays.
- **Not verified in the game:** the overlay and directory steps run only against
  mocks (unit tests); the bind and the room were shown in the lab with a
  hand-made handoff.

### Gold and the late bind

With open seats a joining Gold player's S7 starts at the join with its room handoff in
the environment, so Gold already gets "Join starts S7 straight into the lobby" and
"Create lobby" from the launcher without any late bind. A late bind is only needed to
join or create from inside a running game, and Gold has no in-game WePlay list; the
Gold adapter therefore keeps its startup-time room patches and the restart-free Join
applies to History only (Ubisoft and Steam). A Gold member in an open-seat room was
prepared in the lab (copy and pins) but not run: the network-scope step needs an
approved UAC prompt.

### Release pin withdrawn (2026-12-11)

The adapter pin added in bab44af was reverted. A control build showed the hash is not
a valid release pin: building `develop` with the same flags on this machine gave
`e56254bc...` for History and `2a85f65d...` for Gold, not the pinned
`45c7db61...` and `f432e1f2...`. The pins come from the release pipeline's builds (a
different toolchain or flags), so a hash from a local build would fail the package
build. `LATE_BIND_ADAPTERS` stays empty. The release that stages the adapter built
by the normal pipeline adds that hash to `HISTORY_PINS`, `LATE_BIND_ADAPTERS`, the
session lists and `renderer_adapter`, and rebuilds the Gold pin as well: the shared
bind code changes the Gold adapter too. Until then the restart-free in-game Join and
Create lobby stay dormant and the restart flow applies.

### Release pin restored (2026-12-11)

The withdrawal above was too cautious. The release pipeline does not rebuild adapters:
`stage_release.py --history-adapter <dll>` stages a given DLL and asserts that its hash
equals the pin, so a pin taken from a build is the normal workflow (the earlier
`adapter-build-*` folders are such builds). The control builds only show that this
machine's toolchain no longer reproduces the old release hashes, which does not matter
for a staged DLL. The pin `HISTORY_LATE_BIND` (`d6e3950e...70a4`) is back, with the
built file kept at `adapter-build-latebind/uplay_r1_loader.dll` next to the lab
folders; the release stages that file (two builds from the same source gave the same
hash). The Gold adapter does not need a new pin: the Gold protocol is unchanged and
Gold has no late bind, so the release keeps the base's Gold adapter (omit
`--gold-adapter`). The Lua archive hash comes from the package build.

### Real package check (2026-12-11): what the release still has to bump

A package staged from this branch with the pinned adapter (`stage_release`-style, History
adapter taken from `adapter-build-latebind/`) passes `install.package_manifest`, the
catalog check and `check_package.py`. A real launcher install of a History copy from it
then fails at the first archive pin, as expected: `tools/game-directory/session_list.lua`
changed, so every archive hash after the game-directory step changes. Measured on the
copy (hash entering each step with the new script): NEO step `6985b22a...cec2`,
Mittsommer step `99b16d98...90fe`, mixed UI step `666b8f16...0ae9`. The release has to
recompute the chain, as in docs/WEPLAY-AIS-RELEASE.md: `neo-logistics/interface_patch.py`
SOURCE, `midsummer/interface_patch.py` SOURCES, `gold/mixed_interface.py`
HISTORY_MIDSUMMER, the `build_package.py` constants, `install.BOARD_RECOVERY_*`, the AI
pack interface pins, and then approve the new crossplay catalog digest after the
three-edition acceptance (T5, T9). I did not commit a partial bump (it would leave
the chain inconsistent); the numbers above are the first three links.

### History archive pin chain bumped (2026-12-11)

The note above is superseded: the History chain is now recomputed and committed.
Measured on a real install run (inputs and outputs per step):

| Step | Input | Output |
| --- | --- | --- |
| game directory | c5d5816a... | 6985b22a... |
| NEO | 6985b22a... | 99b16d98... |
| Mittsommer | 99b16d98... | 666b8f16... |
| mixed UI | 666b8f16... | 38a6c28f... (`BOARD_RECOVERY_SOURCE`) |
| board recovery | 38a6c28f... | 99bcbbba... (`BOARD_RECOVERY_ARCHIVE`) |
| AI pack | 99bcbbba... | 2962a7cc... (final `patched_archive_sha256`) |

Updated: NEO `SOURCE`, Mittsommer `SOURCES` (old inputs kept), `HISTORY_MIDSUMMER`, the
`build_package.py` constants, `BOARD_RECOVERY_SOURCE` and `BOARD_RECOVERY_ARCHIVE`, and
the AI pack interface pin (`ai-pack-pins.json`, old entries kept). The legacy
board-recovery constant is unchanged (it only serves packages that carry their own
installer). Python suite: the same 10 failures as on develop, none new.

Left for the release: the package's crossplay catalog lists the final History
`Interface.bba`, so a staged package fails `crossplay_content_changed` until the
catalog is regenerated; its new digest must be added to `APPROVED_DIGESTS` after the
three-edition acceptance (T5/T9, which needs the approved UAC prompt for a Gold
member). I did not add an approval.

### Lab result 5 (2026-12-11): the open-seat lobby service with real games

`LobbyHost(seats=2)` and `LobbyGuest` with the real `LobbyService`, gateway and broker (the
overlay replaced by the loopback test overlay), Steam host and Ubisoft guest copies:

- The host's lobby existed first; its S7 started with the lobby's binding and created its
  session (phase `connecting`).
- The guest launcher joined over the gateway and got seat 2 at once (free seats `[]`),
  then started its S7 with the seat's binding. The roster went out, the host reached
  `admitting` and then `roster-bound` about 8 seconds after the guest's start, and the
  lobby state became `running`. The host exited with code 0; the guest was stopped by
  the script. No rejections.
- Not covered: the real overlay (EasyTier) and directory, a guest leaving and being
  replaced with real games, READY/START (lab bridge limit, see result 4), a Gold member.

### Lab result 6 (2026-12-11): a guest leaves and another takes the seat, real games

Same setup as result 5 with three seats (the host plus two seats, only one guest game
at a time):

- Guest A joined (seat 2, free `[3]`), its game authenticated (members `[1, 2]`, roster
  not sent), then its game was stopped and its launcher left.
- The seat was freed (free seats `[2, 3]`), the roster was not sent, the room was not
  retired and the host stayed in `connecting` (not failed).
- Guest B joined and was given seat 2 again (free `[3]`) and started its game. The check
  after that timed out because the host game was busy loading; the run's clients were
  stopped by hand afterwards. So leave and replace is shown up to the second guest's
  start; its authentication was not observed.

### Open finding from lab result 6 (2026-12-11): the host's room connection disappears

Rerunning the leave-and-replace scenario three times (with the broker membership sampled
every 3 seconds) showed the replacement guest B authenticating as expected (members
`[2]`, seat 3 still free, no rejections, room not retired) while the host's own slot 1 was
missing from the broker's members for the rest of the observation, although the host
process kept running and the room was not retired. Before guest B started, the members were
`[1]` (host present). The host's game bridge also stopped answering ("busy") around the
time guest B's game started. So in this scenario the host's connection to the room broker
is lost while the room is still incomplete; the cause is not found (candidates: the
broker dropping the host's connection on a frame it refuses before the roster, or the host
game stalling while the second guest game loads). A closed room with the same two games
(lab result 5) does not show it. This needs to be understood before a replacement guest is
relied on; leaving before the room is full works (the seat is freed, nothing else breaks).

### Fix for the finding above, and the Gold re-pin (2026-12-11)

Cause: the native channel gave up 60 seconds after its start while waiting for the room's
roster (`crossplay_channel.cpp`, the Authenticating window). A room with open seats that is
still filling lost its host (and any early guest) at that point. A room's Authenticating
wait is now six hours; the launcher ends the wait by closing the room. Lab with real games
(three seats, one guest leaves, another takes the seat): both stayed authenticated past
100 seconds with no rejections, the seat was freed and re-assigned.

The shared channel code is in the Gold adapter too, so Gold was rebuilt and re-pinned:
`platform_standalone.GOLD` is now `09bb744f...3963` (built file kept next to the History
one in `adapter-build-latebind/`), the previous `f432e1f2...` stays accepted as
`GOLD_LOBBY_ROOM` (older copies, session and catalog lists). The History pin moved to
`f2becfcf...3e42`. A release stages both built DLLs. Python suite: the same failures as
on develop (one test, `test_diagnostic_failure_keeps_system_codes...`, failed once in
the full run and passes alone). Not run: a Gold member in a real room (UAC).

### Lab result 7 (2026-12-11): a Gold guest in an open-seat room (UAC approved)

Steam History host (new History adapter) with the room created first, Gold guest (t19 lab
copy with the rebuilt Gold adapter `09bb744f...`, its local login service and graphics
options) joining 7 seconds later with a seat assigned at the join:

- The Gold game started with its room handoff, authenticated at once (members `[1, 2]`),
  the broker sent the roster, no rejections, the host went to `admitting`.
- The host stayed in `admitting` for the 200 seconds observed and never reached
  `roster-bound` (with a History guest it takes about 8 seconds). The Gold guest's menu
  and lobby were not driven (the lab bridge does not count ticks in a Gold copy, see the
  notes of the lab bridge), so it is not known whether the Gold guest reached its
  lobby page by itself. This run therefore shows that a Gold member takes an open seat,
  starts with the new Gold adapter and joins the room transport, not that Gold completes
  admission, NEO or a match. That needs the click-based driver (`crossplay_acceptance.py`)
  with a Gold member, which was not run.

### Lab result 8 (2026-12-11): Gold guest in an open-seat room, admission completes

Result 7 stalled only because the Gold lab copy had no profile (its first-run Profile Manager
was open, so the Gold guest never reached its lobby). With the profile set, the same run
(Steam History host, room first, Gold guest joining with a seat assigned at the join, rebuilt
Gold adapter `09bb744f...`): both clients reached `roster-bound` about 70 s after the guest
start (`both_roster_bound: true`), members `[1, 2]`, no rejections. Still not run: START, a
match and NEO with a Gold member (the lab bridge cannot drive Gold), so T5/T9 with a Gold
member and the catalog digest approval remain open.

### Candidate catalog (2026-12-11)

A lab staging of the current source with both new adapters (History `f2becfcf...`, Gold
`09bb744f...`) and the archive chain applied by `update_interface_chain` produces the crossplay
catalog digest `47e12600f09868ea98383499380b1f43f4730bc2fe8d458e424f2cca47168935`. With
approvals bypassed inside the lab process only, the package stages and its manifest verifies;
`check_package.py` in a normal process fails with `crossplay_catalog_unapproved`, as intended.
Nothing was added to `APPROVED_DIGESTS`. The next steps need the owner: approve this digest (or
a release worktree carries it uncommitted for the run), then T5/T9 with a Gold member.

## Open items and what has to be done (2026-12-11)

Everything below is implemented, tested and pushed except these. Order matters.

1. **Approve the candidate catalog digest (owner).** The new History adapter `f2becfcf...`, the
   new Gold adapter `09bb744f...` and the archive chain give the crossplay catalog digest
   `47e12600f09868ea98383499380b1f43f4730bc2fe8d458e424f2cca47168935`. It is not in
   `crossplay_content.APPROVED_DIGESTS`, so a staged package fails `crossplay_catalog_unapproved`
   in every normal process, including the installed launcher backend. The owner decides whether
   it is carried (uncommitted, in a release worktree) for the acceptance run; it is committed
   only after the run passes. An agent edit of that list was refused by the permission
   classifier, so this is a manual or explicitly authorized step.
2. **Stage and install a package with the new adapters.** `lab/stage_check.py` (lab only, not
   committed) stages `work/latebind-stage/App`; then build Setup (`build_rc2.compile_setup`,
   compiler `work/build-tools/InnoSetup7/ISCC.exe`), T4 upgrade test, repair the three source
   copies (Gold, Ubisoft History, Steam History) through the installed launcher backend.
3. **Three-edition acceptance T5 (and T9) with a Gold member**, each edition as host, per the
   `weplay-release` skill: temporary firewall rules (one UAC click by the owner), about 40
   minutes with the PC untouched, `crossplay_acceptance.py` with `mixed_room_on12.py`. What it
   must show with open seats: START, a match, NEO, save and reload with a Gold member, matching
   checksums. Lab results 7 and 8 only cover a Gold guest taking an open seat and completing
   admission; the lab bridge cannot drive Gold (no ticks), so this needs the click driver.
4. **Only after 3 passes:** commit the digest to `APPROVED_DIGESTS`, recompute and commit the
   Gold interface chain pins if they moved, then a release follows the normal release rules
   (Development first; Stable needs explicit owner approval).
5. **Gold late bind (step B), built.** True late bind works in real Gold (see "Gold late bind: result"). The launcher still has to start the Gold service with the plain identity name and offer the choice (Gold has no in-game WePlay list).
6. **Lab housekeeping:** remove the lab network-scope rules for c1, c2 and c3 when the lab ends
   (`platform_standalone.configure(root,'remove')`, UAC), stop lab clients only after checking
   their paths under `<lab>\xp-only\lab\`, and leave the `work/ai-lab`
   processes alone (other session).

## Gold late bind: findings so far (2026-12-11, owner: Gold needs it)

What History does and Gold does not: the History adapter binds a room late through
`LateBindRoom` (console command `bind-room`, shared production code, also linked into the Gold
adapter) and its Lua kernel restarts the menu in room mode. Gold has no equivalent because every
room-specific Gold patch is installed once at process start, and only when that start already
carries a room (`gold_startup.cpp` ~L627-690):

- `IndependentSessionPrepare` (`gold_independent_session.inc`) needs `mixed`, a host or room,
  `gold_auth_port` and `gold_config_port` >= 1024, validates five code guards, copies the
  player name and the local secret into static buffers and adds the `LocalLoginAccessKey`
  patch at RVA 0x655cfb plus the `AccountLoginPrepare` patches. It refuses to run when
  `local_login_dispatched`, `local_login_backend` or `local_login_context` is already set,
  that is, after the game's own startup login ran.
- `LocalLoginInstall()` starts the owned local login/config service for exactly those ports.
- The world check (`gold_network_session.inc`) then depends on `launch->mixed` and
  `launch->IsRoom()` for `GoldWorldOwnsStartedSession` and `GoldWorldHumanSeats`.

So a plain-started Gold has already completed (or skipped) its account login before any room is
known; binding later means re-running that login against the room's local service in a live
process and then returning the menu to the network entry. That is new reverse engineering of
Gold's account/session constructors (no source, x86, lab can only drive Gold by clicks).

Options:
1. **True late bind (owner's request):** make the five guards and the login patches installable
   at bind time (write them on the game thread while no login is in flight), reset the
   `local_login_*` state, re-dispatch the account login to the room's ports, then return to the
   main menu in room mode. Needs disassembly of the login dispatch path (RVAs near 0x655cfb,
   0x791ff0-0x847e50) and a click-driven lab to verify; no safe estimate yet.
2. **Restart handoff (fallback, small):** Gold's in-game "WePlay" Join asks the launcher, which
   closes that Gold process and starts a fresh one with the room (what works today from the
   launcher: lab results 7 and 8). Not restart-free, but the player action is the same.

Recommendation: ship option 2 first so every edition can Join from inside the game, then do
option 1 as a separate reverse-engineering task.

### Gold late bind: decision and starting anchors (2026-12-11)

Owner decision: true late bind only (no restart handoff). It is a long reverse-engineering task.
Tooling: `pip install --target lab/pylib capstone pefile`; `lab/gdis.py <rva[:n]>...` disassembles
the lab Gold executable (`lab/i/1/c1/Data/Base/_dbg/bin/release/Settlers7R.exe`, image base
0x400000; the native code uses `image + rva`). Do not commit disassembly (AGENTS.md).

Anchors from `gold_account_login.inc` / `gold_independent_session.inc`:
- The account SDK login call site is RVA 0x6580df (`AccountSdkLogin`, return address
  `image+0x6580df`, callee near 0x8482c0); it runs once per process and the patch refuses a
  second dispatch (`local_login_dispatched`).
- The `LocalLoginAccessKey` patch is at `image+0x655cfb` (call to 0xc2bb80).
- Required state at that point: account object vtable `image+0xb5705c`, state field `+0x50`
  (2 at login, 6 when logged in), backend pointer `+0x18`, context `+0x54`.
- First questions to answer with a lab trace of a plain (non-room) Gold start: does the
  original login call run and fail offline, what state is the account left in, and can a second
  login be dispatched cleanly against the room's local service after bind.

## Gold late bind: result (2026-12-11)

Verified in real Gold (lab copy c1, Gold guest) against a History host (c3) with the room broker and the real Gold
login service: Gold started plain (no room), the launcher side wrote `weplay-room-handoff.v2`, the Lua kernel's
`bind-room` poll (`mixed_main.lua`, now for Gold too) took it, the native adapter ran a second account login against the
room's local service (account 0 -> 2 -> 3 -> 5 -> 6), the menu returned to the main menu in room mode and showed the
host's lobby ("Join Match", own row with the display name), READY and the host's START took both clients into the
world (screenshots; both games on the map). This was run with the final adapter hash (`GOLD`, ad7f6aa5...) and with a
trace build before it. Not verified: turn/CRC agreement over a longer match (the open-seat broker has no world
summary), a late bind into an open-seat room with more than two humans, Internet transport (loopback lab only).

What a plain Gold start does (traced): the game calls `Account::Login(false)` at startup (vtable 0xb5705c slot 13,
rva 0x658520). The state machine goes 0 -> 1 -> 2, the original online-config fetch (`OnlineConfigClient`, vtable
0xaec42c, `account+0x24`) fails offline (context state 3, result 0x800a0003, "FetchConfig call failed") and the account
returns to state 0. The SDK login call (0x6580da) is never reached, nothing retries.

How the late bind works (`native/gold_late_bind.inc`, hooks `late_bind_install/uninstall/activate` in
`LateBindRoom`), all on the game thread while the account is idle (state 0, no backend, original Login slot, RendezVous
not logged in):
1. Install the same guarded patches a room start has (`IndependentSessionPrepare`) at runtime, set the access key
   through the original setter (0x82bb80), install the message hook. Undone if the runtime does not start.
2. Take the Gold loopback slot 127.0.0.2 after the guard started (`BindLateGoldLoopbackGuard`): the room's config
   service answers only that source address (without it the config request got HTTP 400, login stayed at 0).
3. Replace the config client's host string (`client+0x20`, client = `*(image+0xccf26c)`) with the room's
   `127.0.0.1:<config port>` through the original QString destructor/constructor (0x794180/0x794120). Without it the
   guarded URI check stops the process (the client resolved the stock host while it was constructed).
4. Call `Account::Login(false)` again. Native code does the rest; nothing is written to account/context/backend fields.
5. The login name must be the plain identity of the process (`WePlayGoldLocal`): the account's name (`+0x3c`) is looked
   up in the game's local profile list in state 3 (0x5d98c0), another name ends in "Login failed ... code 47" and
   state 0. The room participant keeps `launch.name` (`local_participant_name`). So for a late bind the launcher must
   create the Gold service with name `WePlayGoldLocal` and the handoff NAME stays the display name.

Gate: `LATE_BIND_ADAPTERS` now contains the Gold adapter (`GOLD`, built with `build_gold.ps1 -PlatformIndependent
-LocalSimulation -CrossplayRoom`, two builds give the same hash); the previous Gold adapter is `GOLD_ROOM_WAIT`
(accepted for older copies). The in-game launcher flow `crossplay_late_join.Steps` still refuses Gold (editions 2/3
only) and Gold has no in-game WePlay list, so no launcher path starts a Gold late bind yet. The Lua change also moves the
mixed Gold menu archive (`MIXED_MENU_SHA256` in `tools/gold/prepare.py` was already stale after the History poll
commit); it has to be recomputed from the original archive together with the catalog digest (owner step). No digest was
added to `APPROVED_DIGESTS`.

Lab notes: the Lua bridge gets no answers in Gold, so the lab used a lab-only native trigger in the first runs and then
the real Lua poll with a Gold `Interface.bba` carrying the new `mixed_main.lua` block; the Profile Manager screen of the
plain start and READY were clicked with mouse events. Lab scripts are outside the repository (`lab/gold_late_open.py`,
`gold_lua_late.py`, `gold_swap.py`, `lab_cycle.py`). Native tests: `gold_late_bind_tests.inc` (idle/duplicate/refusal
guards, ordered host replacement then one Login call), `gold_late_loopback_tests.cpp` (slot after guard start).

### Gold late join, launcher side (2026-12-11)

Done: `crossplay_late_join.Steps` accepts Gold (editions 1, 2, 3) for joining a lobby and for opening a new one; the
owners (`LobbyGuest`, `LobbyHost`) take `late=True`, and then the local Gold service logs in with the plain identity
`WePlayGoldLocal` (`crossplay_lobby.GOLD_PLAIN_IDENTITY`) while the room keeps the player's display name. Python tests:
`GoldLateIdentityTests` in `tests/test_crossplay_lobby.py`.

Lab with real Gold (late-bound Gold guest in a History host's room, loopback, room broker and real Gold login service,
final adapter hash): without AI and with one AI opponent chosen by the host (Bishop Matheusz) the guest saw the AI row,
READY and START took both clients into the world, 3 players shown. Observed only until the first screens of the map; no
turn/CRC comparison. The EasyTier overlay, UAC and firewall steps of `Steps` were not run in the lab (owner steps); the
`Steps` code itself is covered only by the existing fake-steps tests plus the identity tests.

Choice in the game (built after the owner asked for it, 2026-12-11): a plain Gold start has no Multiplayer entry and
no WePlay list, so the entry is new. The Play dialog of the main menu gets a "WePlay Online" button (only in plain mode,
`mixed_interface.gold_lobby_choice`, inserted into `hud.lua`); it opens the list of `tools/gold/mixed_lobby_choice.lua`
(rows from the launcher's directory snapshot, Join with a confirmation, Create lobby, Back). The Lua reaches the launcher
only through two console commands of the Gold adapter (`weplay-crossplay-v1:directory-read` and `directory-join:<nonce>:<id>`,
`native/crossplay_directory_commands.h`, data root = `<copy>\LocalData`, one 65-byte request file written once, refused
once the process is bound to a room). The launcher side is unchanged: `ingame_directory.Bridge` takes the request and
`LateJoin` (now Gold-capable) joins or creates the lobby and hands the seat over; the plain-mode Lua tick polls `bind-room`.
Verified in real Gold (lab, loopback): main menu -> Play -> WePlay Online shows the snapshot row "LateHost lobby 1/2 Open",
Join -> confirmation -> request file with the right nonce and id -> handoff -> bind -> lobby -> READY/START -> world.
Not verified in the real UI: Create lobby (new lobby for the running game, Gold as host) and the launcher's consent
dialog (EasyTier/UAC steps are owner steps); the lab replaced the launcher by a script that served the snapshot and
consumed the request. Tests: `crossplay_directory_commands_tests.cpp`, the 100-byte command bound in
`crossplay_production_ui_tests.cpp`, `LobbyChoiceTests` (lupa). New adapter pin `GOLD` (535ec7f7...); the late-bind-only
adapter is `GOLD_LATE_BIND` (still accepted and still late-bind capable). This moves the Gold archive digests again
(`hud.lua`, `mixed_main.lua`): `MIXED_MENU_SHA256` and the catalog digest need recomputing from the original archive
(owner step, nothing added to `APPROVED_DIGESTS`).

Python failures (9 in the full run): all of them fail the same way on a clean checkout of `eb0a34c` (git worktree),
that is before the Gold late bind commit (discord bot tests, public startup windows cases, setup artifacts refresh
stage); the clean worktree even fails 20 because ignored package files are absent there.

## One shared lobby list for LAN and public games (owner requirement 2026-12-11)

Target: in every edition (Gold, Ubisoft History, Steam History) the player creating a multiplayer game chooses LAN or
Public on the map page, and every game appears in the one multiplayer lobby the players join from: one list, not one for
LAN and one for public, the kind shown on each row.

Where we are (read from the code, nothing run in the lab for this section):

| | History (Ubisoft, Steam) | Gold |
| --- | --- | --- |
| In-game list | Two lists. The original multiplayer browser lists LAN sessions through the native discovery (its network filter has the `lan` flag, `tools/multiplayer-resume/session_list.lua`); the separate "WePlay Online" page (`tools/game-directory/session_list.lua`) lists public crossplay lobbies from the launcher's directory snapshot. | One list: "WePlay Online" in the Play dialog (`tools/gold/mixed_lobby_choice.lua`), public lobbies only. Gold has no Multiplayer entry and no LAN transport in the product. |
| Create | Map page of the original browser creates a native session (LAN, `SessionCreate(..., filter.lan, ...)`); public games are created with "Create lobby" on the WePlay Online page (late bind) or from the launcher. | "Create lobby" on the WePlay Online page (public only). |
| Join | LAN row: native join. Public row: directory request, launcher joins the overlay, late bind. | Public row only (same request path). |
| LAN/public choice at creation | Not on the map page; two different places. | Not possible (no LAN). |

Met: public games can be created and joined from inside every edition (History page, Gold page); the request, launcher
steps (`LateJoin`) and late bind are edition independent. Missing: (1) one list that shows LAN and public rows together,
(2) LAN or Public chosen on the creation map page, (3) any LAN game for Gold, (4) a kind label on rows.

Why it is not implemented in this release: (1) and (2) change the original History browser and creation pages (Lua in the
archive), (3) needs a Gold LAN transport that does not exist, and none of it can be verified without running real games in
the lab (not allowed without agreement). A half-done list would show rows that cannot be joined.

Proposal (one model for all editions): treat a LAN game as a crossplay lobby whose transport is the LAN instead of the EasyTier
overlay. The launcher already runs both services (LAN coordinator, `network/LAN-AND-INTERNET.md`; directory for public). It publishes one
snapshot with a kind per row (`lan` or `public`, extension of `global-games-v1.txt`: one more field), the in-game list of every
edition (History WePlay page, Gold page) shows it with the kind, and Create asks LAN or Public (a choice in the existing
consent dialog of the launcher, `late-join:yes:<humans>` gets the kind). Join and create use `LateJoin` and the same late bind;
only the lobby's network differs (overlay vs LAN addresses). The original History LAN browser stays reachable for the old way.
Steps when approved: snapshot kind and `Bridge`/`LateJoin` kind handling (Python, tested), LAN-capable `LobbyHost/LobbyGuest`
overlay, Lua kind label and Create choice in both list scripts, then a lab run per edition.

Open design questions for the owner (one sentence each, with my proposal):
1. Should the choice sit on the original History map page (creation page patch) or on the WePlay list's Create step?
   Proposal: on the WePlay list's Create step (same place in all three editions), and the History map page keeps creating
   native LAN sessions as today.
2. Should LAN lobbies of other launchers on the same network appear in the list without internet access?
   Proposal: yes, announced over the existing LAN directory, shown with the kind "LAN".


### Shared lobby list: design and status (2026-12-11, branch `claude/shared-lobby-3f8bd4`)

Owner decisions (2026-12-11): one lobby list for LAN and public; "Create" asks LAN or Public in the launcher; LAN lobbies of
other launchers in the same network appear without Internet; Gold has no LAN today.

Answers to the two open questions: (1) the choice sits on the launcher's Create step (the existing consent dialog flow), the
History map page keeps creating native LAN sessions; (2) yes, LAN lobbies are shown without Internet, labelled "LAN".

**Done and tested (synthetic, no real game run yet)**

- `ingame_directory`: every snapshot line gets a sixth field, the kind (`l` LAN, `p` public). `Bridge(lan_rows=...)` merges
  rows of a LAN source (validated, unexpired, at most 32, errors ignored) with the public directory rows, so LAN rows still show
  when the Internet directory fails. The bridge remembers each shown row's kind and hands the kind of the requested row to
  `LateJoin` (`pending_kind`).
- Lua (`session_list.lua`, `mixed_lobby_choice.lua`): the parser accepts the six-field line and prefixes the row with
  `[LAN]` or `[Public]`; a line without the field (older launcher) still lists. This changes two archive files, so the catalog
  digest moves (owner step below).
- `LateJoin`: consent answer `late-join:yes[:N][:lan|public]`; a join keeps the picked row's kind, a new lobby takes the
  chosen kind; LAN goes to `Steps.open_lan` / `Steps.open_host_lan`. The event `directory_switch` carries `lobby_kind` and
  `lan_create` (true only when `Steps.lan_supported`).
- Launcher (C#): for a new lobby with `lan_create` the player is asked "LAN or Public" (`ChooseLobbyKind`; Yes LAN, No
  Public, Cancel nothing); LAN needs no EasyTier/Internet consent, Public keeps the consent dialog; joining a LAN row asks no
  Internet consent. `Backend.LobbyCommand` accepts the new suffix.
- **Not built:** `Steps.lan_supported` is `False`; `open_lan` / `open_host_lan` raise `lan_lobby_unavailable`, and no LAN source is wired
  into `Bridge`. So today no LAN row exists and the dialog never offers LAN. Nothing is shown that cannot be joined.

**The missing piece: a LAN network for the lobby (smallest realistic way)**

`LobbyHost`/`LobbyGuest` need an `overlay` object only for: `room` (network, coordinator address), `address`, `snapshot()`
(interface + peers), `device_name`, `host`, `crossplay`, tunnel liveness. All of it is checks on the EasyTier tunnel
(`tunnel_alive`, `tunnel_state`, prefix 24, coordinator == own address, interface name). The control gateway listens on the
overlay address (TCP 9113) and the seats' room traffic goes over the same overlay addresses, so a lobby's network is one
address-bound IPv4 /24 plus a liveness check. Smallest path:

1. A `LanOverlay` with the same attributes as the EasyTier overlay but backed by the player's chosen LAN interface
   (`lan_interfaces.enumerate_interfaces`): `address` = interface address, `room.network` = its subnet, no tunnel. Liveness =
   interface still present with the same address. Relax `_host_interface`/`tunnel_state` to accept it (`overlay.kind == 'lan'`),
   keep the preface and control token (a LAN guest still needs the invitation, so a stranger on the LAN cannot take a seat).
2. Announcement: the host launcher answers a bounded LAN lookup (existing `lan_discovery` beacon on UDP 9112, new room format
   `s7-lan-crossplay-v1` carrying id, title, players, capacity, state, content digest, host address, **no** secret). A guest
   launcher lists those as `kind=lan` rows (the `lan_rows` source of the bridge).
3. Join: the guest asks the host launcher over the LAN for the invitation (a small request/response on TCP 9113 before the
   control preface, only for the same catalog digest and only while a seat is free) and then runs the normal `LobbyGuest` over
   the LAN address. Create: `LobbyHost` on the LAN overlay plus the beacon; no directory report.
4. Gold: nothing edition-specific. A Gold seat already runs on the room protocol (late bind); the transport it uses is the
   overlay address of the seat gateway, so a LAN overlay serves Gold exactly like History. This is the "Gold room over the room
   protocol in the LAN" the owner asked about; no native Gold LAN code is needed.
5. Firewall: TCP 9113 and UDP 9112 inbound on the LAN profile (`Configure-LAN-Firewall.ps1` already covers 9110-9112; 9113
   would be added) - an owner/UAC step.

Why not built in this pass: items 1-3 change the lobby gateway checks that the Internet path relies on (a mistake there is a
security regression for public lobbies) and must be proven with two real launchers on two LAN addresses plus a game in each
edition; I did not run real games for this section.

**Owner decision needed (one sentence each)**

1. May the LAN lobby accept a guest without EasyTier/UAC but still with the lobby invitation fetched over the LAN? Proposal:
   yes, the invitation is only handed to a LAN peer for the same catalog digest while a seat is free.
2. May the lobby gateway open TCP 9113 on the LAN profile (firewall rule, UAC)? Proposal: yes, same rule shape as the 9110-9112
   LAN rules, removed with them.

**Catalog digest:** the two Lua changes alter the Gold and History archives (`hud.lua`/`mixed_main.lua` chain via
`mixed_lobby_choice.lua`, History `session_list.lua`). The new digest has to be measured from the original archives by the
owner-approved script and approved by the owner; nothing is added to `APPROVED_DIGESTS` here.

### Shared lobby list: LAN transport built (owner answers 2026-12-11: yes to both decisions)

Owner approved: (1) a LAN guest may fetch the lobby invitation over the LAN, only for the same catalog digest while a seat is
free; (2) the lobby gateway may listen on TCP 9113 on the LAN.

What exists now (`tools/installer/crossplay_lan.py`, `crossplay_lobby.py`, `crossplay_late_join.py`, `desktop_backend.py`):

- `LanOverlay` stands in for the EasyTier overlay (`lan`, `crossplay`, `host`, `address`, `device_name`, `room`, `alive()`,
  `snapshot()`); `LanRoom` is the subnet and the host that coordinates it. `crossplay_lobby` wraps `tunnel_alive` /
  `tunnel_state` / `pin_interface` / the host-interface check: for a LAN overlay they verify the interface is still present
  with the same address and the peer sits in the same subnet and is the coordinator (guest) / any subnet peer but the host
  (host). The EasyTier checks are untouched for every other overlay. Sockets are bound to the LAN address instead of being
  pinned to a tunnel device.
- Invitation: preface kind 3 (`INVITE`, slot 0, token = catalog digest). Only a gateway of a LAN overlay answers it, only with
  the same digest and while `LobbyHost._invite` finds a free seat; the reply is a 2-byte length plus the `weplaylan1.`
  invitation (room id, subnet, host address, control secret, digest), then the connection ends. An Internet overlay never
  serves it. A guest then connects as a normal `LobbyGuest` (control preface with the secret).
- Announcement: UDP broadcast on port 9114 (host: every 3 s, row id/title/seats/state/digest/own address/version, no secret;
  listener: `Listener`, own addresses ignored, rows last 10 s, at most 32, sender address must equal the host field,
  every row passes `game_directory.validate_game`). The listener feeds `Bridge(lan_rows=...)`; rows get the kind `lan`.
  The bridge now also runs without a directory URL, so LAN rows show without Internet.
- `Steps.open_lan` / `open_host_lan` implement join and create; `Steps.lan_supported` is true with a listener and a private
  interface, which makes the backend report `lan_create` and the launcher ask "LAN or Public". A LAN lobby is not reported to
  the public directory.
- Gold: no edition-specific code (the seat runs on the same room protocol and late bind).
- Firewall: no new rule is needed if the player already ran the LAN release of the game copy: `Configure-LAN-Firewall.ps1`
  allows inbound TCP and UDP for `Runtime\python\python.exe` on the Private profile from the local subnet, which covers
  9113 and 9114. If the backend runs from another Python (the app package), that program needs the same rule; not checked.

Limits: a LAN lobby uses one interface (default route first) and its subnet; guests must be in that subnet. Two lobbies of one
host are not supported (one launcher, one lobby).

Tested (synthetic): overlay/invitation/announcement units, the invitation request through a real `LobbyGateway` on loopback,
and a full open-seat lobby (host + guest, `LobbyHost`/`LobbyGuest`) with LAN-flagged overlays on loopback addresses. Observed
on this PC (not a game): UDP broadcast announcement received by the listener on the real LAN address. Not observed: two
launchers on two LAN addresses, a real game in each edition, the Windows firewall behaviour, the launcher dialog in real use.
Lab limit: one PC with one LAN address cannot host two LAN peers; a second machine or a second address (admin step) is needed.

### Seats without a launcher number (2026-12-11; code reading, nothing run in a game)

Owner wish: no seat count in the launcher; the map gives the seats and the host opens or closes seats in the game's lobby.

What the room does today (read from `crossplay_lobby.py`, `crossplay_room_broker.py`):

- A new lobby made from a running game (late bind create) is an open-seat room: `LobbyHost(seats=N)` creates an
  `OpenRoomBroker(seats=N)` and the host's `RoomBinding` at once, with the fixed start map `ROOM_MAPS[0]`
  (`s04_m06_Monhaim_Valley`), `map_slots` for N seats and `capacity = max(roster.capacity, N)`.
- The broker sends the complete roster, and so lets the match begin, only when all N seats hold an authenticated launch
  (`len(members) == count`). A seat that is not taken keeps the room waiting; it is never skipped.
- The closed-seat roster commit (`native/crossplay_room_closed_seat.h`, docs/PUBLIC-CROSSPLAY-LOBBY.md P0) lets the original
  Start close open seats inside the game for a room whose seats are all known to the launcher (the closed room of the
  waiting-room flow, `LobbyHost.start`), not an open-seat room with unfilled seats. It is not shown to work with an open-seat
  broker whose seats are not all taken.

So the requirement "the map decides the seats, the host closes seats in the game" is **not met yet**. The launcher cannot open
four seats and let two humans start: with `seats=4` the roster would never complete. An earlier commit of this branch
(95813d0) defaulted a missing seat count to four; that was wrong for this reason and is reverted: a new lobby without a number
keeps two seats (the pre-existing default), so a two-human game starts. Two human seats is the only layout that is both
number-free and certain to start.

Making the requirement true needs two pieces of work, in the room and adapter, not in the launcher:

1. A signal from the game/adapter to the room: which seats the host closed (or the chosen map's player count), so the
   broker can shrink to the seats actually held and send the roster at the host's Start. The room protocol has no such
   message today.
2. The map: the late-bound host starts on `ROOM_MAPS[0]`; whether a map chosen later on the host's map screen updates
   `map_slots` and `capacity` for guests that already hold seats is not established (NEO staging on the map screen exists, a map
   change for open seats is not described anywhere and was not observed).

Known limit meanwhile (also for LAN lobbies): the directory row and the LAN announcement show the seats the lobby was created
with (`roster.seats`) and the humans present. Seats the host closes in the game appear only when the match starts; the row
does not shrink earlier. A live update would need the same game/adapter-to-room message as point 1.

#### Why the broker alone cannot shrink the room at START (native findings, 2026-12-11)

Checked in the native adapter (`native/crossplay_channel.cpp`, `crossplay_group_roster.h`, `crossplay_admission.cpp`,
`crossplay_production_launch.h`):

- The member count of a room game is fixed when the game binds: `Channel::StartRoom` stores `config.member_count`
  (`MAP_SLOTS` of the handoff; 2 to 8) as `room_count`. The game's authenticated hello carries that count and the broker
  checks it. The roster the broker sends at the end must list exactly those members: `GroupRoster::MatchesRoom` requires
  `expected.members.size() == room.member_count` and one authenticated match per member; admission, the receipts and the
  production runtime loop over `member_count` and use `(1 << member_count) - 1` as the "everybody" mask.
- So a room that was bound for N seats needs N authenticated members; with fewer humans the roster the game receives
  would not match its configured count. The Python room can therefore not "just send a smaller roster at START".
- Closed seats in the existing flow (docs/PUBLIC-CROSSPLAY-LOBBY.md P0) work because the number of humans is known when
  the games bind: `member_count` is the humans, and the game's map has more positions (CPU or closed). That is the case
  the closed-seat commit supports.

What a number-free open room therefore needs (options, none built):

1. **Native shrink:** let a bound room game replace `member_count`, the roster and the "everybody" masks once, at the host's
   Start, before any turn runs (a new adapter message "room shrink: members M, slots ..."; broker sends it to every
   seated game; `StartRoom` state and the admission/roster paths take the new count). A native change across the
   channel, admission and runtime paths: new adapter build, pins, pin chains, catalog digest, native tests, then lab with 2
   and 3 humans at 4 seats. This is the only way to satisfy "the host just starts with open seats left".
2. **Seats from the map before the host binds:** the in-game Create page (Lua, no native change) lets the host pick the
   map first; the lobby is created with that map and its human seats (the map's player count), and the host closes seats
   only by choosing a map with fewer players. The launcher shows no number. The host cannot close a seat of the chosen map in
   the lobby screen afterwards (an unfilled seat still blocks the roster).

Recommendation: option 1 is the real answer to the owner's wording and is a multi-step native project (design, adapter,
tests, pins, lab); option 2 is a small Lua change but only half of the wording. Decision for the owner, one sentence:
build option 1 (native shrink at Start) as its own build after dev.8, or accept option 2 for dev.8?

### Seats from the map (way 2, built for dev.8; way 1 follows as its own build)

Owner decision 2026-12-11: dev.8 takes way 2, a later build takes way 1 (native shrink).

**Way 2 (built).** The in-game Create button now lists the maps first (Gold `mixed_lobby_choice.lua`, History `session_list.lua`;
the same table in both, checked against `crossplay_lobby.ROOM_MAPS` by a test). The second press with a map selected sends the
create request with id `0`x30 + two hex digits (the map index; all zeros is the first map, so older requests stay valid).
`crossplay_late_join.create_index` reads it; `LateJoin` opens the lobby (public or LAN) with that map and `map_seats(map)` human
seats (`LobbyHost(capacity=seats, seats=seats)`); the launcher dialog has no number (a legacy `:N` is ignored for a new
lobby). `ROOM_MAPS` has nine maps now; the four new ones are the two- and three-player skirmish maps present in Gold, Ubisoft
and Steam (`Boiling_Point` 2, `Battle_of_Tanholm` 2, `Amber_Coast` 3, `Fiery_Chasm` 3). Player counts were read from each
map's `Info.xml` (castles) in the Gold, Ubisoft and Steam `Maps.bba`.
Consequences, as they stand: a four-player map needs four humans before the match can begin; a host who wants three humans
picks a three-player map. The host cannot close a seat of the chosen map on the lobby screen; the list row shows the map's seats.
**Unverified:** the native adapter has Monhaim-only checks in its AI-profile, player-option and setup-checkpoint code
(`crossplay_ai_profile.h`, `crossplay_player_option_codec.h`, `crossplay_setup_checkpoint_native.h`); whether rooms on the other
eight maps start and run in real games (Gold and both History editions) has not been observed and must be seen in the lab before
the release (host with full occupation on a 2-, 3- and 4-player map).

**Way 1 (design, not built; after dev.8).** A bound room game must be able to change its member set once, at the host's Start, before
the first turn:

- New room message kind (broker -> every seated game), `shrink`: body `count M (2..N)`, `host_slot`, the M member entries in the
  existing roster layout (slot, edition, identities, projections), `generation` + 1 and the session id; authenticated like
  every room frame. The broker sends it exactly once, when it receives the host's start signal and `M >= 2`; unheld seats are
  closed (their launches dropped, addresses retired). After it, the normal roster (`_connected`) goes out for M members.
- Start signal game -> room: a room event kind the host game emits at the original Start (after the original Start closed the
  open seats), carrying the closed-seat set; the broker checks it against the authenticated members (a seat held by an
  authenticated launch can never be reported closed).
- Native side: `Channel` keeps `room_count`, `RoomSnapshot::member_count`, the admission masks `(1<<member_count)-1` and
  `GroupRoster::MatchesRoom` expectations in one place that `shrink` replaces atomically before `Ready` is processed; every other
  path keeps reading that place. Guests that already hold seats receive `shrink` too and re-derive map slots for the new set
  (`map_slots` for M seats, positions renumbered, closed seats take the neutral preparation identity as in
  `crossplay_room_closed_seat.h`).
- Tests: native unit tests for `shrink` (count 2..N, host stays, bounds, replay, wrong generation/session, after-start refusal),
  the broker's one-shot send, and lab runs with 2 and 3 humans at 4 seats in each host edition. Adapter rebuild, pins, pin
  chains and catalog digest follow the usual release procedure.

### Impact on rc4.18-dev.7: session lock in the in-game join (found 2026-12-11 in the shared-lobby lab)

The in-game join and create from a running plain game (`crossplay_late_join.LateJoin`, commit 8e865ab, first shipped in
rc4.18-dev.7, the only tag containing it) opens the platform service of a History seat with `HistorySessionService`. That service
took the copy's `LocalData/session.lock` with a non-blocking exclusive lock. The launcher already holds the same lock for the plain
History game it started (`play_history` -> `launch_local.run` keeps the lock until the game exits), so the second lock always failed
with `PermissionError [Errno 13]` and the lobby never opened. Observed in the lab with the real start path (Steam copy, plain start
through `launch_local.run`, in-game Create): `late_join_bound` was never reached until the service stopped taking the lock.
Affected in dev.7 (by this cause): Ubisoft and Steam copies started plain from the launcher, creating or joining a lobby from the in-game
list (public and, later, LAN). Not affected: lobbies created or joined from the launcher itself (no plain game holds the lock there), and
the Gold path (a Gold seat uses `gold_service_class`, which does not take this lock; by code reading, not observed here). Earlier
lab runs did not see it because they started the game with `platform_standalone.launch` and not through `launch_local.run`.
Fixed on this branch (`HistorySessionService(hold_lock=False)` for a late join, `crossplay_lobby._local_services`); not part of the
catalog digest. Decision for the owner: whether dev.7 gets a note that the in-game join/create works for Gold only.
Observed after the fix (lab, host only): Steam copy plain start, in-game Create with map index 5 (Boiling Point), `late_join_bound`, the
game in room-host mode, session browser, Create session, lobby screen with START; room view: host member present, zero rejections, no
service failure. Not yet observed: a guest joining (needs the extra LAN address).

### Lab network for two LAN participants on one PC (2026-12-11, after the DHCP incident)

The first lab attempt added a static second address to the owner's WLAN adapter with `New-NetIPAddress`. On a DHCP adapter Windows
then switches DHCP off for that interface: the main address disappeared, only an APIPA address without a default route remained
(`ipconfig /renew`: adapter not enabled for DHCP). That script is removed and the rule "never add static addresses on a DHCP adapter,
never change the owner's network configuration" is in `tools/lan_lab/README.md`.

What the LAN transport really requires (read from `crossplay_lan.py` / `lobby_directory.py`): a `LanInterface` with a private address
(`private_address`: 10/8, 172.16/12, 192.168/16) and a UDP broadcast on the subnet for the announcement; TCP 9113 per address is
a plain bind. Loopback is refused by the address check and has no broadcast. Chosen way (a'): a lab-only mode
(`tools/lan_lab/lan_loopback.py`, `lan_participant.py --loopback`) in which each participant uses its own `127.0.0.N` address, the two
address checks accept loopback in that process only, and the announcement goes by unicast to the other participants' own listen ports.
Covered: gateway on TCP 9113 per address, invitation request, control and seat streams, roster, late bind, the games themselves
(tests: `tests/test_lan_lab_loopback.py`). Not covered: real adapter, broadcast delivery, Windows firewall, a second machine. Options
(b) Windows Sandbox guest with its own adapter and (c) a second machine remain the way to cover those; neither was needed for the
shared-list behaviour.

Verification status of LAN (to be repeated in the release notes): verified in the lab only over loopback addresses (127.0.0.N), not with a
real adapter, UDP broadcast and the Windows firewall (the broadcast was seen once between two sockets of the same PC). The lab exception
lives only in `tools/lan_lab` and the lab process; `tests/test_lan_lab_loopback.py` proves that no product file references it and that a
fresh process refuses loopback, link-local and public addresses in `lobby_directory` and `crossplay_lan`.

#### Lab observation H2 (2026-12-11): late-bound History host + launcher-started History seat, LAN over loopback

Observed in real games (Steam host started plain, in-game Create on Boiling Point; Ubisoft started as a launcher seat; windowed 1024x768):
the seat saw the LAN row (title, 1/2 players), joined, and the host's lobby showed both human players on Boiling Point (capacity 2 =
the map's players); READY (guest) and START (host) were activated. The match did **not** start: the host stayed at the lobby
message "NEO-Logistics: Einstellungen werden abgeglichen", the broker reported `roster_sent` true and 15 relayed frames, then 0 connections
(both games left the broker), the Ubisoft game kept loading, the Steam game never reached the map. A control on Monhaim Valley did not
get past the guest's READY step in the same run (the guest's READY control appeared only about 100 s after its start in this driver), so
the map was not shown to be the cause or not the cause. Not yet known: whether the failure belongs to the late-bound host (Create from
a running game; the plan already says this path was never verified in the real UI) or to the lab (second History game next to a plain
one). Next discriminating run: a launcher-started host (host seat with the room binding) against the same seat; if that reaches the
world, the late-bound host is the defect.

#### Lab observation S1 (2026-12-11): launcher-started host seat, same seat, same maps

Separating run (observed): Steam host started by the launcher side with the room binding (`lan_participant.py --seat --host-seat`), Ubisoft seat
as before, Boiling Point, loopback LAN. Result identical to H2: lobby with both humans, READY/START activated, roster sent, 15 relayed frames,
then 0 broker connections, host at "NEO-Logistics: Einstellungen werden abgeglichen", Ubisoft loading, no map. So the late-bound host
(Create from a running game) is **not** what makes the match fail in this lab. Moving the participants from 127.0.0.N to 127.1.0.N (the room's
own seat addresses are 127.0.0.2-9) did not change it either (observed). Monhaim control (S1M): the guest never showed a READY control within
120 s and its window showed a lobby with itself as the only player, so that run says nothing yet. Not yet known: whether the cause is the
second History game of one PC, the LAN gateway relay between two launchers on one PC, or the lab driver (START/READY sequence); the dev.7
acceptance used one launcher process holding all three seats (`LocalRoom`), which this lab does not. Not examined: NEO hook staging on the
late-bound versus the launcher-started host.

#### Lab observation B1 (2026-12-11): one process, one LocalRoom, no gateway relay

Steam host + Ubisoft guest on Boiling Point, both room-bound from one lab process with `crossplay_room.LocalRoom` (the structure of the dev.7
acceptance), windowed 1024x768. Observed: the lobby came up in under 50 s, the guest's READY control was found at once, START (host) was
enabled and pressed at 50 s, and the match still did not start: the host stayed at "NEO-Logistics: Einstellungen werden abgeglichen", the guest
window showed WARTEN and the same message, no map in either game after more than 100 s. So the failure does **not** need the LAN gateway
relay or two launcher processes: it appears with the dev.7 acceptance structure on this map. Consequence: the LAN transport is not what
stops the match. Open: whether the cause is the map (Boiling Point, a 2-player map; native code has Monhaim-only checks), the NEO settings
step of the room start for these staged copies, or the driver's START/READY sequence. The Monhaim control (B1M) is not comparable by
itself: with two humans on the four-player map the other two seats must be set to "Against computer" or closed before READY/START become
available, which the driver does not do yet.

### Way 1 (native room shrink) and any map: ordering finding and design (2026-12-13, code reading only, nothing built or run)

Branch `claude/room-shrink-any-map-783a55`. The lab tooling (`tools/lan_lab`) is already in this branch.

**Finding that changes the way-1 design above.** The way-1 text assumes the roster can be replaced "at the host's Start, before Ready".
The native order is the opposite (`crossplay_production_room_lobby.inc`, `PumpRoomLobby`): the game waits in `Phase::Connecting`
for the broker's `Connected` roster; then admission (`room_admission.Begin`), room configuration, Ready of every guest, and only
then the host's original Start is held and `PumpRoomStartClosure` closes the open map positions. So `Connected` must exist
**before** Ready, i.e. before the host can press START with guests ready. A "shrink at START" is too late: the room could never
reach Ready with fewer humans than bound seats, which is what dev.8 shows (room with N seats, fewer humans: the roster never
completes). What the native side already supports is a room whose `member_count` M is the humans and whose map has more
positions (CPU or closed): the original Start closes the rest (P0 closed-seat commit, tested live). So the work is not "shrink at
Start" but **"fix M before Connected"**: the broker must send `Connected` for the M seats held at a moment the host chooses
("lock"), instead of waiting for all N seats.

**Design.**
1. Hello keeps carrying the bound seat count N (upper bound, `Channel::StartRoom`), the broker accepts it as today.
2. New broker behaviour `lock(M)`: sends `Connected` with `count = M` (2..N) for the held seats. Held seats must be contiguous
   `1..M` with the host among them (seats are assigned lowest-free-first; a hole left by a leaving guest blocks the lock until
   filled or the guest set is renumbered by re-seating, not by renumbering a bound game: a game's `config.slot` is fixed).
3. Native `Channel::AcceptRoom` accepts `body[0] = M` with `2 <= M <= room_count` and then sets `room_count = M` (so
   `RoomSnapshot::member_count`, admission masks `(1<<member_count)-1`, `GroupRoster::MatchesRoom`, runtime loops all read M).
   Nothing else in admission/runtime needs a separate count, they already read `room->member_count`; `Channel::Send/Broadcast`
   bound checks use `room_count` after acceptance. A second `Connected` is refused (one-shot).
4. Guest `map_slots`/`capacity`: map positions stay those of the host's chosen map (N_map). `map_slots` for M humans is
   computed by the broker/lobby after the lock (humans take positions in join order, the host first) and sent with the lock;
   a guest that already holds a seat before the lock receives the final `map_slots` in the lock message (decision: the lobby
   row and the guests' start message carry the map's seats as a preliminary value, the lock message is authoritative).
5. **Lock trigger (open decision for the owner).** There is no host-side event the room can see before Ready except a launcher/Lua
   action. Options: (a) a "Raum schließen / Close room" action in the game's lobby Lua for the host (explicit, one click, shows
   the humans present); (b) automatic lock when the host's lobby shows all present guests ready (needs the Ready state before
   `Connected`, which today only exists after it: not possible without more native work); (c) lock when the host presses the
   original START in the lobby and let the host game re-enter `Connecting` (large native change). Recommended: (a).
6. Any map: the host picks the map in the game's own create screen. The game reports the chosen map in the lobby state that
   native already captures (`bootstrap.map`, `CaptureRoom/Positions`); the room is bound without a map and the lobby row learns
   the map from the game (late-bound host: `bind-room` today carries `map_path`/`map_slots`/`capacity`). The seat bound N is the
   maximum (4, or the Gold/History limit) until the map is known; the lock then fixes M. Remaining Monhaim-only native checks
   (`crossplay_ai_profile.h`, `crossplay_player_option_codec.h`, `crossplay_setup_checkpoint_native.h`) are still to be located
   and relaxed, each with a test and a lab observation per edition.
7. Tests: native `Channel` tests for `Connected` with M < N (accepted once; M=1, M>N, second Connected, wrong host, hole refused),
   broker tests for `lock`, `LobbyHost` tests for the position map, then lab runs per host edition with 2 and 3 humans on 4-,
   3- and 2-player maps.

Status: design only. No native or Python code changed yet. Blocking decision: the lock trigger (point 5).

#### Room lock: what is built (2026-12-13, owner decision: lobby button)

Owner chose the lock trigger (a): a button in the host's game lobby. Built and unit-tested (no game run yet):

- Native `Channel::AcceptRoom` (`native/crossplay_channel.cpp`): a `Connected` roster may list M held seats with `2 <= M <= bound`;
  `room_count` becomes M, so `RoomSnapshot::member_count`, admission masks and the runtime loops see M. Hello still carries the bound
  count N. One shot (state machine unchanged). Native tests: `tests/crossplay_channel_tests.py` runs five locked rooms
  (bound 3/4/8/2/4 with 2..4 members) against the Python broker.
- Broker `OpenRoomBroker.lock()` (`crossplay_room_broker.py`): held seats must be 1..M and all authenticated, M >= 2; shrinks the room
  and sends `Connected` for M. Refused (None) on a hole, a not yet connected seat, one human, or after the roster.
- `LobbyHost.lock()` / `LobbyService.lock()`: seats = M, state running, roster broadcast. Guests' `map_slots` need no change: the held
  seats are a prefix of the map positions (host first, then join order).
- Request path: the lobby button sends the directory request with id `0`x30+`ff` (`crossplay_late_join.LOCK_ID`); `ingame_directory.Bridge`
  turns it into `take_lock()`; `LateJoin` calls `service.lock()` and emits `room_locked` or a warning. No native console change.
- Lua: Gold `tools/gold/neo_lobby.lua` adds "Raum schliessen / Close room" to the host lobby (late-bound room host only), History
  `tools/game-directory/host_invitation.lua` repurposes the invite button for a late-bound room host. Both ask for confirmation.
  These Lua changes alter the History/Gold interface archives: the pin chain (NEO, Mittsommer, mixed UI, board recovery, AI pack) and the
  crossplay catalog digest must be recomputed before a release (not done here).

#### Roster growth instead of the room lock (design, 2026-12-19; owner: "das 'Raum schließen um verbunden zu werden' muss weg")

A guest must sit in the host's native lobby (slot, Ready, chat) as soon as it took a seat, not only after the host
locked the room. The room therefore sends `Connected` early and **grows** it with every further guest until the host
presses START. Layer by layer:

1. **Broker** (`OpenRoomBroker.grow`, replaces `lock` as the trigger): whenever seats 1..M are assigned and
   authenticated (contiguous, host among them, M >= 2) and M is larger than the last roster sent, every member gets
   `Connected` for M. The existing members get it as a growth roster, the newcomer as its first one. The Hello keeps the
   bound N. Identities, logical slots and projections of existing members never change: the projection of a new seat
   is appended. Events go only to members of the roster sent. A seat that is assigned but not yet in a roster can still
   be freed. `close()` at START (the host's original START, sent by the Lua lobby without any dialog) stops further
   growth. A rostered guest leaving before START retires the room as today (shrink is a later step).
2. **Channel** (`Channel::AcceptRoom`): the bound N stays separate from the roster count. A `Connected` in state
   `Connected` is a growth roster: its count is larger than the current one and at most N, the host and the own slot
   are unchanged, and every listed existing member is byte-identical. `RoomSnapshot::member_count` grows, a roster
   counter tells the owner that it grew, and Event sources up to the new count are accepted.
3. **Admission** (`RoomLobbyAdmission`): a grown roster in `AwaitingPeer` only widens the expected offers. In
   `RosterBound` every member sends its Hello again (the newcomer missed the first ones), the bits for applied members
   are cleared, and once all offers are in, the full roster is prepared again. Only the new members are added to the
   native lobby (`Added` + `Confirmed`). After the readback matches, the new receipt goes out, and `RosterBound`
   follows once all receipts are in. Growth during `Applying`/`AwaitingCommit` waits until `RosterBound`.
4. **Lobby** (`crossplay_production_room_lobby.inc`): a grown roster takes the lobby back to `Admitting` while the
   teams are idle and no START is held (otherwise growth is a failure: the broker must not grow after START). Room
   configuration, configuration receipts and the Ready observation start again for all members. The History guest
   projection (`backend_projected`) and NEO stay done once.
5. **Lua**: the "Close room" button (Gold `neo_lobby.lua`, History invite button) goes. START sends the close request
   on its own, without asking.
6. **Tests**: channel growth (2→3→4, refused: smaller count, changed member, changed host, above N), broker growth
   and close, admission growth with a fake native lobby, then lab runs. 1→2 runs over EasyTier with the Sandbox guest.
   2→3 runs over loopback with three clients (T5 style), once per host edition.

Status (2026-12-19): layers 1–5 built, tests of layer 6 synthetic only, no lab run yet. As built, differing from the
design above:
- Admission: a grown roster restarts the admission in **any** state (`Grow`): every member sends its Hello again with
  the grown header, the earlier receipts are void, and a member's frames from before its Hello for the grown roster are
  dropped as stale. A Hello still carrying a smaller roster's header (sent before that member saw the growth; two
  guests can join within one tick) counts as its offer but not as fresh. Members applied for an earlier roster stay in
  the native lobby; `Apply` adds only the missing ones, and only once no native member is pending.
- Lobby: `ResetRoomForGrowth` takes the lobby back to `Admitting` and clears configuration, receipts, Ready, teams,
  CPU-seat adoption and the NEO lobby choice; the hooks that need routes wait (a Gold guest's Ready click during the
  re-admission is dropped, the player clicks again). A held START, a setup root, a saved transfer or a world in progress
  fails it. The host's map positions beyond the present members stay bound (`ResolveRoomMap`).
- Saved rooms: the host offers the save only once every human seat of the save is taken; a guest without an offer
  waits without a deadline. A human on a seat the save does not have still fails the room.
- START: the Lua lobby sends the close request on START and replays the original START only after the launcher
  reports the room closed (status flag `c`, `ingame_directory.Bridge.set_closed`), so no guest is admitted after the
  host's START is held; no confirmation within 10 s leaves the room open with a text note. There was no separate
  "Close room" button left; the closing START already existed.
- Tests: `crossplay_room_admission_tests` `room-grow` (6 rooms growing one guest at a time, 3 with simultaneous
  guests, through the Python broker and modeled game callbacks), channel growth, broker growth, lobby/late-join flags.
  Not covered: the real games' native lobby during a growth (Gold and History), saved rooms with three humans.

Not built: choosing any map in the game's own create screen. The native room configuration is checked against the bound map
(`layout.map==launch.room.map`, `crossplay_production_room_lobby.inc`, saved-game paths too), and guests learn the map from the
launcher's start message. Taking the host's later choice needs the map to travel from the host game to the launcher and the guests
before their games bind: a separate native/protocol step. The nine-map list stays.

### Why a room can hang at "NEO-Logistics: Einstellungen werden abgeglichen" (code reading, 2026-12-11; nothing run for this section)

**Facts from the code**
- The message is not an error: `tools/neo-logistics/lobby_ui.lua` shows it whenever the native `network-state` is neither `0` nor `1`, and
  then disables START and every READY button of the lobby until it is (`lobby_ui.lua`, `refresh`).
- `network-state` (`native/neo_logistics_bridge.inc`) is `NeoNetworkChoice` (`neo_logistics_wire.inc`): it fails when there is no native session,
  and returns the host's own `neo_wire_local` (0 or 1) for the session host or `neo_wire_received` (2 until the host's NEO frame arrived)
  for a guest. A guest therefore legitimately shows the message until the host's NEO selection reached it.
- In the production room runtime the NEO selection of a seat is only "current" (`NeoSelectionCurrent`, `crossplay_production_runtime.cpp`)
  when `NeoContext` can capture the lobby: it requires the session's map to equal the bootstrap/room map (`first.map != bootstrap.map` ->
  Invalid), the flags and map template to match the bound room, a staged NEO choice, and the configuration digest of the host and the
  guest to agree. Anything else leaves the state at "reconcile" and the buttons disabled.
- The room's map is known to the game: `weplay-crossplay-v1:room-map` (`crossplay_production_ui.h`). Gold's room menu forces it onto
  `Network.SessionCreate` (`tools/gold/mixed_room_menu.lua`); the dev.7 acceptance (`crossplay_acceptance.py`) clicks the room map in the game's
  map list; the earlier lab scripts forced it through the bridge. The History host menu does not force it in the code I read.
- Monhaim assumptions in native code: `crossplay_ai_profile.h`, `crossplay_ai_profile_codec.h`, `crossplay_player_option_codec.h`
  (`Context`, and slots 1..2 only), `crossplay_setup_checkpoint_native.h` (`FreshReadyMap`), `crossplay_closed_preparation.h` and
  `crossplay_preparation_positions.h` accept only `Maps\Skirmish\s04_m06_Monhaim_Valley`. They belong to the AI-profile, player-option,
  setup-checkpoint and neutral-setup paths; which of them a room on another map reaches was not traced to the end.
- docs/PUBLIC-CROSSPLAY-LOBBY.md already says: "Monhaim Valley is the only map verified in a room so far; the other four entries of
  `ROOM_MAPS` need a room run". The four 2- and 3-player maps added for the map-chooses-the-seats change (and the four-player maps other than
  Monhaim) are therefore unverified in rooms.

**Observed in the lab (separate from the reading above)**: Steam host + Ubisoft guest on Boiling Point hung at the message in every
constellation (late-bound host, launcher-started host, one-process room). The lab driver pressed the game's OK on the map list **without
selecting or forcing the room map** (it forced nothing; the dev.7 acceptance clicks Monhaim in the list).

**Conjecture (not verified)**: the host's session was created on the game's default map, not on the room's map; then `NeoContext` rejects the
configuration (`first.map != bootstrap.map`), NEO never reconciles, START/READY stay disabled and the guest, which follows the room map, sits
in a different session (Monhaim run: the guest showed its own lobby). That would make the hang a driver defect and, for the product, a hazard:
a History host that picks another map than the room's in the game's list would leave the room stuck. Driver fix in this branch (not yet run):
force the room map on `SessionCreate`/`loadSetupMapConfig` through the bridge before the host's OK, as the earlier lab scripts did.
Open for the product: whether the History host menu should force the room map as Gold's room menu does (small Lua change, moves the catalog digest).

**dev.8 consequence**: until a room on a non-Monhaim map has been run successfully, the nine-map list is an unverified feature; fall back to
Monhaim only (documented limit) if the forced-map run does not pass.

#### Correction (2026-12-11, later): the product already forces the room map on a History host

The conjecture above (host session on the game's default map) assumed the History host menu does not force the room map. It does:
`tools/gold/mixed_room_menu.lua` runs for both editions (`mixed_interface.main_fragment`: the same `room` fragment, `gold` flag false for
History) and, when the console mode is `room-host`, replaces `Network.SessionCreate` and `map.loadSetupMapConfig` so that the creation
calls of an owned room host always get the room's map (`weplay-crossplay-v1:room-map`). So no Lua change is needed and the catalog digest does
not move (`993754da...` stays). The lab's bridge wrap before the host's OK is redundant and harmless. What the lab shows therefore stays
unexplained: the hang at "NEO-Logistics: Einstellungen werden abgeglichen" with the room map already forced. Not yet explained; the
conjecture "default map" is withdrawn.

Static trace of the Monhaim-only natives for a **room** (humans only, 2-player map, no CPU seat): the team delivery of rooms
(`crossplay_room_teams.h`, `Deliver`) uses `PlayerOptionDetail::DeliverBound` with the room's own capture, not `Context` (the Monhaim check and
the slots 1..2 limit belong to the two-human preparation `Deliver(edition, binding, ids, wire)`); the AI profile codec (Monhaim check) is
reached through `crossplay_ai_preparation_source.h`, i.e. when a room has a CPU seat; `crossplay_setup_checkpoint_native.h` is included by
`crossplay_active_setup_capture.h` only. By reading, a humans-only room on another map does not need those checks, a room with a CPU seat on
another map would hit the AI profile codec. Not verified in a game; the lab remains the arbiter.

### Release-stand lab runs on rc4.18-dev.8-t5/i (2026-12-12, loopback, windowed 1024x768, Steam host + Ubisoft guest, one-process room)

Observed:
- B1 (Boiling Point, 2 seats, 2 humans): reaches the room lobby, READY and START are pressed; afterwards START is disabled on the host, the guest shows
  UNREADY (it is ready), no NEO text, `roster_sent` true, 15 relayed frames and no further frame for 300 s; neither game reaches the map. Repeated twice.
- B2 (Amber Coast, 3 seats): with the room's seats = map seats (3) and 2 humans START never becomes enabled (the roster is not complete); with the room's
  seats = humans (2) the guest never shows a READY button (it shows host-like controls, so it is not in the host's lobby).
- B1M (Monhaim, 4 seats, 2 humans): the same two outcomes as B2 for the two seat settings.
- The broker is a pure relay of kind 3 frames; the silence after 15 frames comes from the games.
Not observed / not resolved: a started match on any non-Monhaim map; a Monhaim control with all four seats human (needs Gold, blocked by the Profile Manager
"Continue" click); the native cause of the B1 hang (no native log of the room runtime is written to the instance folders).
Consequence: two humans on a map with more seats do not work in this lab, as the native shrink design above predicts; the two-seat map hang is open.

### Cause and fix of the room hang on non-Monhaim maps (2026-12-12)

**Cause (observed with a diagnostic adapter build).** The host's held START failed: the room phase went to `failed` at the START press on Boiling Point.
A read-only console command `room-diag` (integer stage codes only) showed the failing stage inside the setup-root capture (`CaptureRoom`, third check):
`CrossplayPreparationCapture::Detail::Positions` required the player count byte of the original row buffer (offset 0x8db8 History, 0x9078 Gold) to be
exactly 4. Four more places had the same constant for the room path: `crossplay_history_map_reload.h`, `crossplay_neutral_setup_codec.h`,
`crossplay_gold_guest_row.h` (and the capture itself). They now accept 2..4 players (`CrossplayDiag::PlayerCount`); `CaptureView` already ties the byte to
the room capacity.

**Second finding (lab, not product).** The host adopts CPU seats one at a time (`AddedSeat`, as the original chooser dialog adds them); the lab set both CPU
seats of a four-player map at once and failed the room. The lab now sets them one by one after the guest joined, through the original host APIs
(`MapSetup.SetProfileID`, `Network.SetPlayerSlotState`, as `pair_ai_roster.lua` does).

**Observed (loopback lab, windowed 1024x768, one-process room, release instances, diagnostic History adapter in both History copies):** all nine room maps
reach the map in both games, with two humans and the map's other seats filled by CPU players, for Steam host + Ubisoft guest (M0..M8) and Ubisoft host + Steam guest
(U0..U8): both `in_map`, relayed frames keep growing for 70 s (about 1560 to 1800), `rejections` 0.
**Not observed:** matching turns/checksums (the lab has no desync report), Gold in any role, three or more humans, the product's open-seat room with fewer
humans than map seats (needs the native shrink above), the real launcher path (the lab opens the room with `LocalRoom`).

**Static check of the remaining fixed numbers:** the remaining Monhaim/four-player constants (`FreshConfig`, `Context`, `FreshReadyMap`, `PlayerOption`,
`SessionConfig` slot rules for index < 4) belong to the two-human pair preparation, not to the room path. The room AI path allows CPU seats in slots 3 and 4 only
(`crossplay_room_ai.h`, `crossplay_ai_preparation*.h`): enough for 2 to 4 players where humans fill slots 1..3. Lua: only `pair_ai_roster.lua` (pair lab) fixes four slots.

### Any map from the game's own browser: smallest protocol step (design, 2026-12-13; nothing built, nothing run)

State after the merge of the lab branch: the NEO hang of H2/S1/B1 is explained (the fixed "exactly 4 players" checks, see "Cause and fix" above, fixed
in dev.8/dev.9); matrix M0..M8/U0..U8 (one-process room, CPU seats, Steam/Ubisoft hosts) reach the map. The lab branch is merged here (`0d21619`).
The release-stage copies `<lab>/rc4.18-dev.8-t5/i/{1,2,3}` now hold two instance folders per edition (a repair created a second
one), so `lan_run.py --copies-from` stops at "expected exactly one instance"; the lab needs a copy set with one instance (or `CopyMap` must pick the
newest) before any run, and a run of the product's open-seat path (`LateJoin`, LAN kind) with the lock request is not in the case table yet.

**Why the map cannot simply come later.** Three places hold the map before the host chooses it: (1) the host's room menu forces `SessionCreate` to
`room-map` (`mixed_room_menu.lua`); (2) the native host and guest runtimes compare every room configuration with `launch.room.map` and use it for the
start hold, the saved-game paths and `room.capacity`; (3) a guest binds when it joins (`LobbyHost._seat` sends the start message at once, carrying
`map_path`, `map_slots`, `capacity`), so its game already has a fixed map before the host's choice exists.

**Smallest viable step (three parts, all needed):**
1. *Guests bind at the lock, not at the join.* In an open-seat room created without a map, `_seat` keeps the seat and the control channel but sends the
   start message when the host locks the room (the same moment M is fixed), with the host's map, `map_slots` for M and the map's player count as
   `capacity`. Until then a joining guest stays in the launcher's waiting state with its game plain (the list row shows "waiting for the host's map").
   Pure Python (`crossplay_lobby.py`, `crossplay_late_join.py`), unit-testable.
2. *The host game reports its map at the lock.* A new native console command `weplay-crossplay-v1:lock-room` (next to `directory-join` in
   `crossplay_directory_commands.h`, and `game_directory_bridge.inc` for History) checks the snapshot nonce like the directory request, reads the
   chosen map of the host's session (the config cache string at `cache+0x24` that `SessionConfigDetail::NativeString` already reads) and the map's
   player count (the same row-buffer byte `CrossplayDiag::PlayerCount` reads), and writes `room-lock-v1.txt` (map path, count) into `LocalData`. The Lua
   button calls this command instead of sending the lock id. `ingame_directory.Bridge` reads the file; `LateJoin` then calls `LobbyHost.lock(map, count)`.
3. *Native runtimes take the map at `Connected`.* `launch.room.map`/`capacity` become runtime state that the host sets from the lock report (and the
   guests from their start message) before `room_admission.Begin`; the room forcing in `mixed_room_menu.lua` is dropped when `room-map` is empty. The
   checks against `layout.map` stay, they now compare with the map the host really chose.

The room is bound for the maximum number of seats (`MAX_HUMANS`, 4) at create time; the lock fixes M; the held seats are a prefix of the map positions.
`ROOM_MAPS`/`MAP_PLAYERS` and the Lua map list can go once part 1 to 3 run; the lock button stays (it is the only host event before Ready).
Risks: the console-thread read of the session config cache and the player-count byte must be proven safe in a game (read-only, bounded, on the owner
thread); a host that changes the map after the lock is refused by the existing config checks; saved-game rooms keep their bound map. Needs a lab run
per edition before any pin; the pins `71e551af`/`f348c69f` of this branch do not contain parts 1 to 3.

## Any map: build and lab status (2026-12-14)

Built and committed (see branch `claude/room-shrink-any-map-783a55`): guests bind at the lock, `weplay-room-lock-v1` / `weplay-crossplay-v1:room-lock` console commands, runtimes take the map at `Connected` (`ResolveRoomMap`), nine-map list removed from Lua. Adapter pins: History `ab46b19a7e32dcbb4385f6c06373fa96820fca5a482d63541947646631b35e70`, Gold `c2f5da74b276b1d3d55b1299c019080eaaf016790a8d42a925e94d938397f9e0` (two clean `git archive` builds each, identical). Candidate catalog digest `cf6dba15fc38022c5ebb662be2c97e30f207c96c7e9ba0673b7839be9b37ee27`: reported, NOT approved, not in `APPROVED_DIGESTS`.

Lab (copies in `room-lock-lab`, History host Steam + Ubisoft seat, Amber Coast, 2 humans of 3 seats):
- Verified: lobby opens with the sentinel map, both humans seated, lock request accepted (3 players, Amber Coast), guest receives map and capacity 3, roster sent after both games connect, both games launched.
- NOT verified: after the roster both game bridges stop answering; the host lobby shows no admitted guest; no frames, no world, no reload. Non-open room M0 with the same adapters relays frames (65+ relayed), so the stall is specific to the locked open room. Cause not yet found (suspects: host path after `Connected` with M<N, `ResolveRoomMap`).
- Gold as host: not run. The Lua bridge does not answer in Gold's profile manager; Gold needs the click/OCR acceptance driver.

### Update 2026-12-14: post-roster stall found and fixed

Two defects, both found with a lab trace build (kept out of the repo, `<lab>/room-trace`):
1. The host kept all bound map positions; the admission requires zero positions beyond the present members (`ValidRoomSlots`). `ResolveRoomMap` now zeroes them.
2. `ResolveRoomMap` changed only the runtime's copy of the launch; the History start hold validates against the process launch (`Bound(2)`, capacity mismatch). New `CrossplayProduction::ResolveHostChoice` updates the process launch.

Final release adapters (clean `git archive` of 0005e53, two builds each, identical): History `8fbb8ed976da158e56b90a08634084e2e501f518ca5798b2d05e37fe35166e7a`, Gold `2dab978828934578c52cc0705010ab2806a299634aad6af693f42c6c278e9fca`. Catalog digest unchanged at `cf6dba15fc38022c5ebb662be2c97e30f207c96c7e9ba0673b7839be9b37ee27` (not approved, not entered).

Lab with the release History adapter, host + one guest seat, 2 humans, map without 4 humans: O1 Steam host + Ubisoft, Amber Coast (3 seats): both in the map, relayed frames 1532. O2 Ubisoft host + Steam, Glacier Vale (4 seats): both in the map, relayed 1185. Not verified: reload, 3 humans, Gold as host or guest (the Lua bridge does not answer in Gold), the in-game lock button, one earlier O2 run where the host admission poll failed once (not reproduced in three later runs).

### Update 2026-12-14 (evening): Gold host driven through the real UI

Driven by hand with clicks (Gold's Lua bridge is silent; lab case G1, candidate package, own lab copies): Gold host, WePlay Online, Create lobby, the game's own map browser (all 28 skirmish maps, not nine), host lobby with the lock button, Ubisoft seat joined, lock, guest READY, START.
Two more defects found this way and fixed: (1) `directory-read` was refused in a bound room, so the lock button could not read its nonce; (2) the Gold console bound (80 bytes) dropped the room-lock command (it carries the map path as hex).
Result with the final adapters (History `4f8f634e05b859378e71028d2a8f6c27eae30194d7f59f1f31ef96c353e802ab`, Gold `ca5b0d7995387c646f7031f7fdf47c84e06ed8180a91a362ad15ceeb6ab12d4f`, two clean builds each of 94c8d4d):
- Forest Realm (2 players, not one of the old nine), Gold host + Ubisoft guest, 2 humans: both in the world, relayed frames 623 -> 1336 and rising.
- Throne of Tandria (4 players, 2 humans, two seats closed): lock accepted, roster sent, the host showed the two closed seats, but the Ubisoft guest game crashed (access violation) when the host pressed START. Not reproduced or explained: a second attempt was disturbed by the owner using the PC (the driver clicks real windows and must not run unattended).
- The lock button overlaps the START button (cosmetic, `neo_lobby.lua`); not changed to keep the interface pin chain.

### Update 2026-12-14 (night): Gold host with closed seats, History guest crash

Reproduced twice with the final adapters (Throne of Tandria, 4 seats, 2 humans, Gold host, Ubisoft guest, owner idle, every click checked for the game in front): the History guest dies with an access violation at 0x00cb92be (Settlers7R+9147070, read from 0x00000001, ESI=1) right after the host presses START; both times the same address. A trace build of the guest (kept out of the repo) shows the room closure is applied correctly on the guest: seats 3 and 4 arrive with state 2 and `CrossplayRoomClosedSeat::Apply` returns ok/changed for both. So the crash is in the game's own world load, after a correct roster. Comparison: History host with closed seats (O2, 4 seats, 2 humans) runs; Gold host without closed seats (Forest Realm, 2 players) runs. The difference left is what a Gold host puts into the original start/player table for closed seats, which the History world load does not accept. Next step: dump the host's start event for a closed seat on Gold and on History and compare them byte by byte. Reload was not reached.

### Update 2026-12-14 (late): no extra button, START closes and starts

Owner decision: no "Raum schliessen" button. A room that opened with open seats stays open for everyone until the host presses START; that one START closes it for the humans present (map and player count are read from the game, `room-lock` as before) and starts the game as soon as every guest is ready (`startPending` in `tools/gold/neo_lobby.lua` for Gold, `tools/neo-logistics/lobby_ui.lua` for History; the original `Network.StartGame` runs once the START button is enabled). Back is unchanged: it leaves the lobby, the host's Back cancels the room. The invitation button is a plain invitation again.
Interface pin chain recomputed from the real steps: History directory 612829ef..., NEO 80077834..., Midsummer dbcbc3f0..., mixed 36da14a0..., board recovery 3708084d..., AI pack final 0b64c74d...; Gold mixed 9ec689e7..., final c2e9c794.... New candidate catalog digest `36f8646e341ff82b4c02a2e7a86979c5052df04880eb1815e416bc153677b890` (reported, not approved, not entered). Not run in a game yet: the START hook needs one lab run with the owner's PC idle.

### Update 2026-12-14 (night, run with the owner's PC idle): one START in the real Gold lobby

Gold host, Ubisoft guest, Throne of Tandria, candidate package copies (catalog digest `2fc764733cde43f6a272895bc7e7b0a66f5e1ab9b411330a1347c0cd452d0b08` at that run, later pins rotated again with the same Lua; see git log):
- The open room now has no extra button. The host's one click on START closes the room (the original START refuses without another human, so the lobby hook replaces the START callback; `pcall` does not exist in the interface script environment, which broke the lobby once).
- After that click the roster went out, the guest lobby showed the host, the two closed seats appeared as "Neutral Player / Empty Slot", the guest got READY.
- The Ubisoft guest then crashed again at the same address (0x00cb92be, read from 1) while the closed seats were applied, **before any world load**: the crash is at the closed-seat identity on a History guest with a Gold host, not in the world start. The host's automatic START therefore never fired. History host + History guest with closed seats works (O2); Gold host + History guest without closed seats works (Forest Realm).

### Update 2026-12-14 (night 2): closed seats on a History guest, what the traces say

Trace builds (lab only, not committed) dumped the guest's player rows (1448 bytes per row) around the closed-seat identity:
- My earlier statement "History host with closed seats runs (O2)" was wrong: O2 fills the open seats with computers (`fill_open_slots`). New lab switch `S7LAB_NO_FILL=1` leaves them closed.
- History host + History guest with closed seats (O2 with `S7LAB_NO_FILL`, 4 seats, 2 humans): both clients reached the map. So closed seats work on a History guest when the host is History.
- Gold host + History guest with closed seats (G1, Throne of Tandria): the guest crashes at 0x00cb92be (core update, read from 1), reproduced five times, also with the closed-seat identity skipped on the guest. Gold host without closed seats works (Forest Realm).
- The only visible difference in the guest's rows: the host's row field at +0x18 holds `a653a554` (a profile/principal value) with a Gold host and `01000000` with a History host. Seats 3 and 4 look the same in both (slot, state 1, kind 4 after the identity; profile fields 1d/1e/03 are leftovers).
Not found: why the History core update then reads a pointer 1. Next step would be a Gold-host trace build that dumps the host rows and the start event, or a Gold host with a Steam instead of an Ubisoft guest to rule out the edition.

### Update 2026-12-14 (night 3): the History guest crash is triggered by the guest's READY

Gold-host trace build (host rows and start dumps, lab only) plus a run without pressing READY: the Ubisoft guest stayed alive for more than six minutes in the closed room (Gold host, Throne of Tandria, 2 humans, 2 closed seats). Pressing READY (12:17:06) led to the same crash 54 seconds later (12:18:00, 0x00cb92be). The Gold host never reached `PumpRoomStart` in that time (no start dumps), so the crash comes in the ready/teams/root phase, before the world start. History host + History guest with closed seats passes the same phase. Open: which step after the guest's READY (team sync, root capture, ready projection of the host row with its `a653a554` profile value) makes the History core read a 1 as a pointer.

### Update 2026-12-14 (night 4): timeline of the History guest crash (Gold host, closed seats)

Trace builds of both sides logged every change of the room lobby state (lab only). Order after the guest's READY: configuration committed (cfg=1, primed) on both sides; the host re-offers the configuration (cfg back to 0, the held start was taken); the team sync runs through its phases 1 to 4 on host and guest (team=4 confirmed on both); the host enters the root phase (root=2, sending its setup root); the guest never reaches root=1: it dies right there, in the game's own core update (0x00cb92be), not in a frame of the adapter. So the crash comes in the game's update after the teams were applied to the guest's rows, before the root is taken. The same sequence passes with a History host. Next step: dump the guest's rows after the team application (Gold host and History host) and compare the rows of the two closed seats and of the host.

### Update 2026-12-14 (night 5): rows compared, first fix idea did not help

The guest's player rows at the end of the team phase (rows 0..4, 1448 bytes each; trace build, lab only) are identical in structure with a Gold host (crash) and a History host (works): seat 0 neutral (slot -1, kind 4), host row slot 1/state 3, the human row slot 2/state 3, the two closed seats slot 3 and 4, state 1, kind 4 after the identity. Only values that differ with the host edition: the host row's id at +0x18 (`0dcbe321` from Gold, `00000001` from History) and the leftover AI profile ids of the closed seats (`1d`/`1e` with a Gold host, `1d`/`03` with a History host); name buffers and pointers differ as usual. Experiment: set the profile id of a closed seat to -1 on the guest (like the neutral row 0): the guest still dies at the same point (after team=4, before root=1, 0x00cb92be). So the leftover profile id is not the cause, or not the only one. The closed-seat code stays as it is in the repository. Open: the difference must be in what the Gold host sends after the team phase (its setup root, `root=2`), or in the host row's id at +0x18 which the History core resolves.

## Update 2026-12-14 (night 6)

History guest crash with a Gold host and closed seats, narrowed again (lab trace builds, not committed):

- The guest survives its own root capture: `CaptureRoom` runs the game's writer on the guest rows, `ok=1`, 33479 bytes (Throne of Tandria) and 34898 bytes (a second 4-seat map). It crashes after "guest captured" and before the root stream is applied. Reproduced on two different 4-seat maps, so it is not map specific.
- Skipping the `Probe` of the received root (the game's reader on a scratch root) does not help: the guest still dies before that point (marker after the probe never written). So the crash is not in `Probe`; the pump work between capture and probe is only hashing/stream bookkeeping, which points to the game's own update (`Settlers7R+0x8c70c0` area) running on the guest rows rather than to our code.
- The dumped roots (Gold host 33479 B, History host 32998 B) differ from byte 0 (different maps, different seat counts), so a plain byte diff is not informative. Gold host root names preset `occult3`, History host `default`; Forest Realm with a Gold host (no closed seats) used the same names and works.
- Still open: what the guest's own game update dereferences (address 1) once READY and the roster hold closed seats written by a Gold host. Not verified: reload, 3 humans, a complete Gold-host room with closed seats in the world.

## Update 2026-12-14 (night 7): where the crash site sits (static, no game run)

Disassembly of the Ubisoft `Settlers7R.exe` around the guest crash `0x00cb92be`:

- The faulting function starts at `0x00cb92a0`, is a `thiscall` taking one message pointer (`[ebp+0xc]`, `ESI`) and is slot 1 of the vtable at `0x010940f4` (RTTI `storm::SocketScheduler`). It checks the pointer for null, then does `mov eax,[esi]; call [eax+4]` (a type query) and, if the message type matches `[0x135b704]`, copies `[esi+0xc]` to `this+0x10` and forwards `esi+4`.
- The crash has `ESI=1`: a message-list entry that is the value 1 instead of an object pointer (null is guarded, 1 is not). So the guest's socket scheduler is handed a bogus message entry, not a bad player row read.
- The surrounding frame (`0x00ca01f0`, `this+0x4e0` message list, `call [msg+0x188]`) is the game's network message dispatch; the guest dies in the first dispatch round after READY.
- The log of the guest shows `SessionManager: Player connected with invalid slot (2)` / `SessionConfig: ... unknown network slot (2)` at start, but it also appears in runs that work (History host), so it does not separate the cases.

Open: who produces the entry `1` in the guest's message list. Next lab runs (need the owner's PC idle): (a) Gold host, 3-seat map, 2 humans (one closed seat); (b) Gold host, 4-seat map, 3 humans (one closed seat); (c) Gold host, 4-seat map, AI-filled seats, to separate "closed" from "Gold host". Plan: read the guest's message list at the crash with a trace on the guest.

Lab run 2026-12-14 (Gold host, third map row of the browser at client y=426, 2 humans, History guest): same result. Guest root capture 33863 B ok, then the guest dies (one process left, same `0xcb92be`). Three different 4-seat maps now crash the same way; Forest Realm (2 seats, no closed seat) works. Not yet separated: "one closed seat" vs "two closed seats", and "closed" vs "Gold host" (needs a 3-seat map, a third human or AI fill with a Gold host; the click flow has no AI fill).

## Update 2026-12-14 (night 8): the guest rejects the Gold host's setup root, then dies about 48 s later

Lab trace builds (not committed), Gold host (Throne of Tandria, 2 humans, 2 closed seats), History guest:

- The guest does not crash at once. It receives the first root chunk (`total=33475`) and compares it with its own capture (`33479` bytes). `CrossplaySetupRootStream::Receiver::Accept` fails on the size, the room pump returns false ("rr accept-failed"), and the guest game dies in the socket scheduler about 48 s later (`0xcb92be`, bogus message entry 1). So the crash is the failure path of a rejected root, not a bad row read, and the closed-seat event path (`DeliverSlotClosed`) is never reached (no `rt-closing` line; a sender-id experiment was therefore moot).
- First chunk (16384 B) compared with the guest's own capture (same size class, same map): the host root differs in one byte at `0x974` (a per-seat value 1 on the host, 0 on the guest) and in a list at `0x22a1`: host `03 00 00 00 | 18 16 15 | 02 01`, guest `05 00 00 00 | 18 16 15 03 04 | 02 01`. The guest lists seats 3 and 4 (the closed seats) where the Gold host does not.
- Skipping `ApplyRoomClosedSeats` on the guest when the host is Gold does not change that (still 33479 vs 33475), so the extra seat entries are not written by our closed-seat identity; they come from the guest's own session state for closed seats (roster commit / team phase).
- Forest Realm with a Gold host has no closed seat and matches; a History host with closed seats matches (both ends are History). The root equality check therefore fails exactly for closed seats between a Gold host and a History guest.

Open design question: either make the guest state for closed seats match what a Gold host serializes (find which guest step adds seats 3/4 to that list, and the seat value at `0x974`), or compare only the roots' common part for cross-edition closed seats. Not verified: any fix, reload, 3 humans.

## Update 2026-12-14 (night 9): rows are aligned, the roots still differ — the writers disagree

Lab trace with row dumps on both sides (Gold host, History guest, 2 closed seats, Throne of Tandria):

- Gold host rows 3 and 4 (closed): `+0x18` 1d/1e, `+0x5c` slot 3/4, `+0x60` 1, `+0x64` 4 (neutral). The guest, with `ApplyRoomClosedSeats` skipped, has slot -1 and kind 1; with it applied the guest rows carry the same slot/kind (the runs before). In both guest variants the guest root is 33479 B, so the extra list entries do not depend on slot or kind of the closed rows.
- The setup root is produced by each edition's own writer (`CrossplaySetupRootWriter`, game code). For two human seats the output is identical across editions, so byte equality works. For closed seats the History writer emits seats 3 and 4 in the list at `0x22a1` (`05 00 00 00 | 18 16 15 03 04`) and a seat value 0 at `0x974`; the Gold writer emits `03 00 00 00 | 18 16 15` and 1. A byte search for the u8 or u32 list in the guest process finds no backing array, so it is derived by the writer, not stored.
- Conclusion: aligning guest state with Gold's rows cannot make the History writer emit Gold's bytes unless the History writer's rule for that list and the value at `0x974` is found and satisfied by a legal state. Without that, an exact-byte root comparison between a Gold host and a History guest cannot hold for closed seats; any fix is either (1) finding the writer rule (disassemble the History writer `0x5f5790`) or (2) a defined canonical form for the cross-edition closed-seat part of the root, applied on both sides. (2) changes the comparison rule and needs the owner's decision; (1) is still being pursued.
- The rejection itself is not the crash: after `accept-failed` the pump returns false and about 48 s later the guest dies in the message dispatch (`0xcb92be`). A rejected root must not leave the guest to crash: even without a fix, the failure path should end the room cleanly (separate follow-up).

## Update 2026-12-14 (night 10): the guest root matches the Gold host's right after the closed seats are applied, then drifts back

Lab trace builds (not committed), Gold host (Throne of Tandria, 2 humans, 2 closed seats), History guest. Findings, in order of certainty:

- **The value at `0x974` is `root+0x58`** (History; Gold `root+0x64`): mutating that field changes exactly that byte of the stream and nothing else. Host 1, guest 0.
- **No closed-seat row field explains the list at `0x22a1`.** A scan that set every small dword of rows 3 and 4 to 0/1/2/-1 and re-serialized never changed the stream before offset `0x3000`; the root objects reachable from the root (first pass, partial) changed only `0x974`.
- **Timeline of the guest root size without any extra step** (`CaptureRoom`): 33479 (before the closed seats are applied) → after `ApplyRoomClosedSeats` and the second configuration commit, two captures give **33475**, exactly the Gold host's size → at the moment the host's root arrives, the guest's own capture gives **33479** again, about 200 ms later, so `Accept` rejects the stream and the room dies. So the right state is reached and then lost between the start hold and the root exchange.
- **Delivering the original seat-closed event** (`CChangePlayerSlotEvent`, `DeliverSlotClosed`) from the guest after the first commit gave 33475 as well, but delivering it a second time (after the team phase) gave 33479 at the root: the event toggles, so it must not be sent blindly. Gating it on `root+0x58` does not work (that flag is not the closed-seat indicator; the event had to be sent while it read 0 and still ended at 33479).
- **Working hypothesis:** the setup root is double buffered (`manager[4]` mode selects the buffer); the capture at the root exchange may read the other buffer or a state that the game resets when it processes the held Start. To confirm: log `mode`/`buffer` at each capture and dump the serialized stream of both buffers.

Not fixed. Not verified: reload, 3 humans, the real START hook for History. Next step: log the buffer/mode of each root capture and the game's own transitions between the start hold and the root receive, then keep the state on the buffer the host's root is compared against.

## Update 2026-12-14 (night 11): the real mismatch, and a clean end for a failed room

Correction of night 10: the "33479 -> 33475" captures in the shared trace file came from the **Gold host** process (its trace build writes the same file), not from the guest. The tagged guest timeline (`gs` lines: size and `root+0x58` at every state change) shows the guest root is **33479 with flag 0 the whole time**; the Gold host's root changes from 33479 to 33475 (flag 1, seats 3 and 4 gone from the list) when its original Start closes the seats. Findings:

- **Gold's seat closing changes the Gold setup root; History's does not.** With a History host the guest root (32998) is constant through the closing and equals the host's. With a Gold host the host root changes and the History guest root never does, whether or not the original seat-closed event (`DeliverSlotClosed`) is delivered (tested once and twice: no change on the guest, flag stays 0).
- **Consequence:** a byte comparison of the guest's own root with the Gold host's post-close root cannot succeed for closed seats; the cause is not the guest's state drifting. The Gold host serialises a post-close root that the History writer never produces. Open design decision (owner): (a) the Gold host sends the pre-close root (33479 form, equal to what the History guest has) and both sides close afterwards, or (b) a defined cross-edition canonical form of the closed-seat part. Both change what is compared, so they need an explicit decision; neither is implemented.
- **Failed room now ends cleanly (implemented, `native/crossplay_production_runtime.cpp`):** a room that fails after the roster and before the world starts (`phase==RosterBound`, no world arming/queued/running) now shows a message ("room ended before the game started ... close the game and join again") from the timer, once. The message box blocks the game loop, so the guest no longer dies in the socket scheduler about 48 s later (checked in the lab: guest alive and showing the message after more than 90 s; before it died after about 48 s with `0xcb92be`). Not covered: failures after the world has started (unchanged).
- The adapters carrying this change are not yet built from a clean archive and not pinned; that happens together with the root fix.

## Update 2026-12-15 (night 12): Gold host + History guest with closed seats reaches the world

Implemented (owner decision: the Gold host sends the root from before its Start closes the seats; the guest's own state is aligned, the exact-equality check is unchanged):

- **Host (`room_wire_setup`):** a Gold host keeps the root captured at its held Start (before the closure) and sends that to the guests. Its own live root is still checked against its own post-close capture.
- **Guest of a Gold host, History edition:** the closed-seat rows (`ApplyRoomClosedSeats`) are not written before the root exchange (the Gold host's pre-close root lists them open; with the rows written the guest root differed at the slot/kind/id fields of the closed seats). Only one byte then differs: the closed-seat flag (`root+0x58`) that the Gold writer sets depending on the map (1 on Throne of Tandria, 0 on Whitewater Falls). `AdoptHostRootFlag` finds that byte by serializing the own root with the flag clear and set, reads the host's value from the first chunk and sets it; the whole root is then compared byte for byte as before.
- **After the root is confirmed** the guest applies the closed-seat rows (the world needs them: without them LogTaskCount 122 vs 130 and a desync in turn 1) and takes the result as its held root.
- Lab (trace builds, not committed): Gold host via the real UI + Ubisoft guest, Throne of Tandria (4 seats, 2 humans) and Whitewater Falls (4 seats, 2 humans): both reach the world, relay thousands of messages, no desync in either game log. Throne once more with the final build: same.
- Not verified: reload, 3 humans, a Gold guest of a Gold host with closed seats, History host paths after this change (only the Gold-host branch changed), real START hook for History.

Pinned (night 12): clean git-archive builds of 646d1d7 at `<lab>/adapter-build-roomlock6/src`, two builds each, identical hashes: History `8befaa79…14fb` (`HISTORY_ROOM_LOCK`), Gold `92394bd6…b4ab` (`GOLD`). Catalog digest (measured with every digest accepted, NOT entered into `APPROVED_DIGESTS`): `2fc764733cde43f6a272895bc7e7b0a66f5e1ab9b411330a1347c0cd452d0b08`; the package check reports `crossplay_catalog_unapproved` until the owner approves it. The lab runs above used trace builds of the same source, not these exact binaries: the pinned adapters themselves have not been run in the lab.

## Update 2026-12-15 (night 12, verification of the pinned adapters)

Lab runs with the **pinned binaries themselves** (History `8befaa79…`, Gold `92394bd6…`, built from 646d1d7, copies carry them; the runner is the 646d1d7 tools with the digest mapping `built=recorded`, because the staged copies record the previous pins):

| Case | Result |
|---|---|
| G1: Gold host (by hand), Ubisoft guest, Throne of Tandria, 4 seats, 2 humans, closed seats | both in the world, relayed 1425 and rising, no desync in either game log |
| O1: Steam host, Ubisoft seat, Amber Coast (3 seats, 2 humans) | `played`, both in the map (History host paths unchanged) |
| O2: Ubisoft host, Steam seat, Glacier Vale (4 seats, 2 humans) | `played`, both in the map |
| O5 (new case): Steam host, Ubisoft seat, Steam seat, Glacier Vale (4 seats, **3 History humans**, one closed seat) | `played`, all three in the map |

Not run: **O4** (Steam host, Ubisoft seat, Gold guest) and any Gold guest: the Gold client has no Lua bridge, so the runner cannot drive it as a guest (`main-menu-gold` timeout); it needs a click flow. A **Gold guest of a Gold host** needs a second Gold copy. **Reload** (save in the room game and load it into a room again) and the **START hook of History in a real game** are not covered by these lab cases.

## Update 2026-12-22: the map flag of the setup root also comes from a History host

- Field (dev.24) and lab: a room on Twin Peaks ended about 1.5 s after START, with and without an AI. The roots differ at stream offset 2905 (`root+0x58`: host 1, guest 0) and in the closed-seat list that follows from it (guest 33949 bytes, host 33945).
- Night 12 (646d1d7) already adopted this flag, but only for a Gold host, because no History host had been seen setting it. That was wrong: the History host's map screen sets it on Twin Peaks. The old way (find the one byte that differs) also needs both roots to have the same size, which does not hold once closed seats are applied.
- Now every guest adopts it: `AdoptHostRootFlag` serializes the own root with both values and keeps the one whose digest is the host's (`crossplay_room_root_flag.h`). The whole root is still compared byte for byte; any other difference still ends the room.

## Update 2026-12-22 (2): teams of closed seats, the cause of the "closed-seat list"

- Lab with the flag fix alone: Twin Peaks still ended after START. A watch of both setup tables shows the second difference: START closes seats 3 and 4 and the host puts them on team 3; on the guest they stay on team 2 and stay allies of player 2 (ally lists 3/3/4/4 against 3/5/5/5).
- Reason: `F` in the original `hostLobby.lua` calls `SetTeamID` for every seat it closes, with a team no player uses. In a LAN game that event reaches the guests. The room's team exchange carried only humans and CPUs.
- This also explains 2026-12-14/15: the list `18 16 15 03 04` is the ally list of player 2, not a different writer. The writers agree; the state differed.
- Now the team exchange after the closure also carries the closed seats (`closed_seats` in `crossplay_room_teams.h`), applied with the original team event. The detour for Gold hosts (send the root from before the closure, close the guest's seats afterwards) is gone: every guest closes its seats, takes the teams and the map flag, and then compares the host's live root.

## A room that survives its guests (2026-12-22)

Before the match, only the host ends an open room. What the synthetic tests cover is listed at the end; the game run is
still to come.

- **Roster with a number and empty seats.** The broker sends a new roster for every change (joined, left, removed, asked
  to start again). Byte 3 of the roster is its serial (1..255, 0 for a closed room). A seat without a member is an entry
  without an edition; the entries never get fewer, a member that stays keeps its entry and its connection number.
- **Every roster starts the synchronization again.** A member says Hello for the roster's serial. Frames a member sent
  before that Hello belong to the roster before and are dropped, so joins, leaves and offers may cross on the way.
- **Who left** is taken out of the native lobby with the original "removed" event; the original frees the seat and the
  preparation row itself (`ReleaseSlot`). The host opens the seat should it still look taken.
- **A guest that breaks the protocol or does not answer** is removed by the host (`RoomControl::Remove`). A member that
  lost the thread asks for a new roster (`Repair`), at most three times a minute; a guest that never gets through leaves.
  Controls name the roster they were sent for, the broker ignores late ones.
- **START.** Until the host's game enters the world (`Started`), a lost guest gives up the held START: the seats it
  closed open again, the room is listed again, START works again. A START at the wrong moment is dropped, not fatal.
- **Ready** pressed between two rosters is kept and sent once the lobby is synchronized.
- After `Started`, and once a saved game is being transferred, a lost guest still ends the room.

Tests: `tests/crossplay_room_broker_tests.py`, `tests/crossplay_channel_tests.py --room-admission` (`run_churn`: random
joins, leaves, stalls, noise, repairs and removals; after each pause every game must hold the same roster).

## Colour, team and start position in the open lobby (2026-12-22)

Until now a room carried only the seats and, once everybody was Ready, the teams. A colour never reached the others, and
a changed start position made the setup roots differ at START.

- The host's native lobby is the truth, as in a LAN game. `PumpRoomOptions` sends colour, team and position of all seats
  whenever one of them changed (`crossplay_room_options.h`), before the team exchange or the setup root that follow.
- A guest writes colours and positions into its preparation rows (the original setters do nothing else; same offsets in
  all three editions), delivers teams as the original event (it also updates the alliances) and one colour event, which
  makes the original lobby page draw every seat again.
- A guest's own choice is caught on its way to the original transport and sent to the host as a wish. The host applies
  it for that guest's seat only: colour and team through the original event (a taken colour is refused there), a position
  as the original swap. A wish survives a new synchronization; after 3 s without effect the page shows the host's value.
- Rogue input: only the last wish of a guest counts, one every 150 ms; colours are checked against the game's palette,
  teams and positions against the map. A malformed wish costs the guest its seat, not the room.
- After START the committed lobby plays; the setup root is compared again at the commit, so a late change restarts the
  synchronization instead of starting two different games.

Tests: `native/crossplay_room_options_tests.cpp` (synthetic rows). The game run is still to come.

## A lobby without a seat for people is listed as full (2026-12-22)

The host may give the free seats to computer players or close them. Its game reports the seats left for people (taken or
open) through the map report (`weplay:places:<n>:<map>`, `LobbyHost.offer`); the list then shows the room as full and a
join is refused before the guest's game takes the room. The list knows no lobby smaller than two seats: a host alone with
computer players is listed as full with 1 of 2.

## Loading a multiplayer save in an open room (2026-12-22)

Read from the code before the first game run; three things stood in the way:

- **No map yet.** Gold's LOAD GAME compared the save with the room's map, and an open room has none before the lobby
  exists: every save was refused. Such a room now takes the map of the save.
- **Seats.** Guests took seat 2, 3, ... in order. A save whose people sat on seats 1 and 3 failed the room. The adapter
  reads the seats of people from the selected save (`room_saved_seats`) and gives guests only those; the lobby list counts
  them as well (`room-saved-seats`).
- **Hidden.** LOAD GAME was only on the session browser, one Back behind the map page a new lobby opens with. The map page
  now has the button itself (`savedRoom` in `mixed_room_menu.lua`); it leads to the same list of saves.

History passes the original 2 to `SessionCreate` here like every other open room. A guest lost while the save is being
transferred still ends the room.

## Lab run r2 (2026-12-22, real games, Ubisoft and Steam copies on one PC)

- Passed: colour, team and position changes by host and guest (0.3 to 0.6 s to the other screen, a taken colour is
  refused, 25 s of random changes), the same with the Steam copy as host while a guest joins, and the original fault: a CPU
  added while a player joins, followed by a match with commands of both players and no desync.
- Failed: every room with a CPU on seat 2. `CrossplayAIProfile::Wire` still carried the limit of the two-player bridge
  (CPUs on seats 3 and 4 only), so each guest that joined such a lobby refused the host's seat and lost the room
  (`m1177`). The limit is now seat 2; the two-player records keep their own check. Not yet run in the game.

## Lab run r3 (2026-12-22, real games, Ubisoft, Steam and Gold copies on one PC)

How a desync is judged from here on: every game writes a replay (`settlers7_*.rpl`, gzip) with the checksum of every turn.
The replays of all copies of a match are compared turn by turn. The line in the game log alone is not enough, because the
log of a game process also keeps the lines of its earlier matches.

- Matches between the Ubisoft and the Steam copy, with a CPU and commands of both players: every turn checksum equal.
- **Half a lobby page.** The guest's lobby page was built while the room still wrote the seats; a seat without a portrait
  stopped the page's Lua, and nothing drew it again. `mixed_lobby_page.lua` is now the outermost wrapper of the host and the
  guest page of both editions: it tolerates the missing portrait and draws the page again whenever seats, colours, teams,
  positions or CPUs differ from what was drawn last (looked at four times per second).
- **Seat race.** The host changed a seat to a CPU in the same moment in which the room gave it to a joining player. The room
  now keeps a seat for its player from the moment it is given away (`room-seat-edit`, `room-seat-taken`), and it does not
  give away a seat the host's page changed less than 1.5 s ago.
- **Gold ends on an empty session browser after a match** instead of in the main menu. In a WePlay Online start that page is
  a dead end. The cause: a new menu opens the page used last (`Game.CacheValue`, `mainState.lua`). `mixed_main.lua` now
  uses the page's own Back once, and only when its menu began with that page. (A first version called
  `state.returnToMainMenu()`. That builds the menu again, which opens the same page again; run r4 showed it in the Ubisoft
  and Steam copies too.)
- **Desync between Gold and History after a storehouse order** (`GUI.SetStorehouseGoodOrder`). Exactly one turn checksum
  differs, the one after the turn of the order; the game reports it a few turns later and ends the match. Solving the
  difference of the two CRCs for its inputs leaves one: the number of registered logistics tasks. History has one task more
  for that single turn. Gold and History matches without this order had equal checksums.

## Lab runs r4 and r5 (2026-12-22, real games, Ubisoft and Steam copies on one PC)

- Passed, turn checksums of both replays equal: a CPU added while a player joins; 24 random seat changes while a player
  joins, with either copy as host; leave and join again; leaving after START and starting again. The games return to the
  main menu after a match and open the next room.
- **Open: half a guest page.** When a CPU already sits on seat 2 before the guest joins, the guest's page shows rows 1 and 2
  only and no READY; the match cannot start. A CPU put on seat 2 after the guest joined works.
- Not yet shown in the game: Gold as host, three players, loading a multiplayer save (faults of the lab script).
  Loading a save is planned for the next Development build.

## Lab runs r6 and r7 (2026-12-22, real games; r7 with the finished rc4.20-dev.1 package)

- r7 passed: a CPU added while a player joins, both storms of random seat changes, leave and join again, leaving after
  START. Every turn checksum of both replays equal.
- r6: Ubisoft, Steam and Gold sat in one lobby with a CPU, and all three games showed the same colours, teams and
  positions. **Open:** when the Steam guest left, the Gold guest lost the room too (`m1201`, `PumpRoomSeats`).
- **Half a guest page, narrowed down in r7:** `updatePlayerSlots` stops in the row of the CPU on seat 2, right after its
  portrait was set (portrait 23), and does not reach the guest's own row.

## Lab run r8 (2026-12-23, real games, Ubisoft, Steam and Gold copies on one PC, private adapters)

- Passed: a CPU on seat 2 before the guest joins, followed by a match (383 turns, every turn checksum equal).
- Passed: **a multiplayer save in WePlay Online**, Ubisoft as host, Steam as guest, one CPU. Saved at turn 385, both left,
  a new lobby with LOAD GAME, the guest got the file (3.8 MB, 70 to 95 s) and both played on to turn 771. The turn checksums
  before and after the load were equal.
- Failed: the next lobby of the Steam copy, which had been the guest of that save. The guest never saw the host's CPU, and
  the room offered nothing for 90 s. Code reading: the game's map choice (History `0x8423b0`) writes the map only and keeps
  the name of the last loaded save in the configuration cache, so the room read its fresh lobby as a saved one. A fresh room
  now empties that name first (`ForgetSave`), as host and as guest. Not yet run in the game.
- **Open:** a Gold process that has already played a match ends its next room at once (`l230`), as host and as guest. The
  reason was not named in r8; the adapter now writes it as `m8000` plus a code (`crossplay_diag.h`).
- **Cause found, fixed in code, not yet run in the game:** Gold and History differ for one turn after a storehouse order
  (r8: turn 580). See the next section.

## Storehouse order between Gold and History (2026-12-23, code reading of both programs)

- The order (`CSetStorehouseGoodOrderEvent`) is handled the same way in both programs (History `0x7bbe00`, Gold `0x8c5120`):
  the storehouse goes on the player's list for that good, and the pair (storehouse, good) goes into a buffer of the message
  handler (History `0x55cd60`, Gold `0x446a90`).
- After the logic turn, the message handler empties that buffer. **History creates the `CRequestTask` itself**
  (`0x559dab` calls `0x77fe90`, kind 5). **Gold only writes message `0x35`** (`0x4438ab` calls `0x592ab0`) for its old
  controller, which no longer exists. So Gold never had that task until its own storage step (every ten turns) asked for it.
  This is the one additional History task that the replay checksums showed.
- Gold now creates the task at that call, with the native creation (`0x908490`) and the arguments of Gold's own storage step
  (`LocalStorehouseRequest` in `native/gold_startup.cpp`). The checksums are not touched.
- It is the same kind of gap as the transport searches in `gold/EDITION.md`. History's handler calls two more
  functions of the game logic (`0x799f50`, `0x79a160`). As far as read, they only collect values for messages.
- All Gold players of a room need the same build. A Gold copy without this change still leaves the task out.

## Earlier desync sources, checked against the open rooms (2026-12-23, code reading)

The git history was searched for every earlier desync fix (`network/DESYNC-AND-CRASHES.md`, `3204b18`, `7304b35`, `ca422ce`,
`e6be812`, `897124e`), first of all the animals: Gold computed the time per waypoint (turn 510) and the path points
(turn 2792) with other rounding than History, so an animal changed its animation in another turn and drew another
random number.

- All six Gold corrections (animal time, animal path points, movement, building, resource, workshop angles) are
  installed for an open room too: `PrepareRoomWorld` for a new match, `PrepareRoomSavedWorld` for a loaded one.
- The animal and movement corrections work only while `NeoWorldReady()` is true (also with NEO switched off). In a
  room that needs the clock of the new match: at once with the simple menu, on its first turn with the 3D menu, on the
  stored turn for a save.
- The lab matches of an open room lasted about 580 turns. The second animal desync came at turn 2792, so they could not
  show it. Lab run 9 gets a match of at least 3200 turns on Monhaim Valley (`animals`) and reads how often each
  correction was used.

The storehouse order was a gap of another kind: Gold left work to its old controller. That kind was searched completely
in the turn handler (Gold `0x442b30`, History `0x558d50`). The interface from the game logic to the handler has the same
32 entries in both programs. Of the messages Gold still writes, three have no counterpart in History: `0x35` (the storehouse
order, now created locally), `0x34` (one number from a counter) and `0x1d` (an old copy-protection packet). The last two
carry no game state. In History's handler the delivery task is the only object of the game logic that is created.

## Lab run 9 (2026-12-23, one PC, three copies: Ubisoft, Steam, Gold)

Observed in the game, adapters History f3052554, Gold 6e93ceaf, menus of 56ee7af:

- **Passed: a long match with Gold as guest** (Ubisoft host, one CPU, Monhaim Valley): 3349 turns, every turn checksum
  equal, past both old animal desyncs (turns 510 and 2792). Six storehouse orders from both sides at turns 3205 to 3323,
  no desync: the storehouse fix (d385da5) works in the game.
- **Passed: save and load with Ubisoft as host, Steam as guest**: 468 turns, saved at 405, loaded in a new room, 195 more
  turns, all checksums equal. Sending the save took 62 s.
- **Failed: a new match after a loaded one, in the same processes.** Both games stayed on the loading screen, neither
  loaded the map. Cause (menu script of both editions, an original fault): `boot.lua` clears the cached start before every
  start, but by the names of the entries (`saveGameSlot`), while they are cached under other keys (`boot_saveGameSlot`).
  The save slot of the loaded match stayed, and the new match was started as a saved game without a save. The menu now
  removes the cached keys (`clear_last_start` in `tools/gold/mixed_interface.py`). It concerns LAN matches as well.
  Tested with the Lua runtime, not yet run in the game.
- **Failed: every room of the Gold copy after its first match**, as host and as guest (`l232-m8009`): the lobby of the new
  room has two rows with the same seat or connection. Which rows they are is not known; the adapter now writes both as
  `crossplay-roster-…` lines. All Gold host cases and the three player case of this run failed for this reason, so Gold as
  host and three players are **still unchecked**.
- The failure of `killed-guest` was a fault of the lab driver (it counted the last line of the room before).
- The lab compared only the first 600 turns of a replay up to this run: a replay is a chain of parts of 600 turns. The
  numbers above come from the full comparison. The matches of earlier runs were shorter than 600 turns.

Next: lab run 10, below.

## Lab run 10 (2026-12-23, one PC, three copies: Ubisoft, Steam, Gold)

Observed in the game, adapters from 865d74d (History a836f9eb, Gold 84d75303), corrected menus:

- **Passed: Gold as host** (Ubisoft guest, one CPU): 941 turns, every turn checksum equal.
- **Passed: two Gold rooms in one process without a match in between.** So the match, not the room, leaves the old row.
- **Failed: a second Gold room after a match** (`l236-m8102`). Cause: Gold keeps one session object for the whole
  process, and the other players of the finished match stay in its roster (an old guest on seat 2, or the old host on
  seat 1, which is the `m8009` of run 9). Fixed in f3f5c11: the adapter sends the game's own "removed" event for these
  rows before the new room starts. Two identical builds each (History 75ff35bf, Gold 227b1c46), all native tests
  passed. **Not yet run in the game.**
- **Failed: Gold host with two guests and one CPU.** All three lobbies agreed and both guests were ready, but the world did
  not begin within 150 s after START; no room error was written. The room closed as it should, but the host never began
  the team exchange that comes before START (no packet after the click). **Which check refuses is not known**; the
  adapter now names it as `crossplay-teams-refused-…` (66cdade, codes in `crossplay_diag.h`). Whether it needs Gold as host is
  open too: the same case with the Ubisoft host did not run. A complete match of three people in WePlay Online has never
  been seen in the lab.
- **Failed: the Ubisoft game crashed while leaving a match** (access violation, Settlers7R+8b92c2), about one second
  after its guest had left. The match and the save before it were fine (0 different checksums). The dump shows the game's
  own leave function (`0xed68f0`): it runs the network until the disconnect is done and then removes the session
  (`0xed4200`, `0xca01f0`), whose memory was already in use by something else. Who released it is **not known**. First
  crash at this place on this PC; the same case passed in run 9.
- **Not run:** loading a save with Ubisoft or Steam as host, both Gold save cases, three players with Ubisoft as host, the
  ended guest. After the crash the launcher did not start the Ubisoft copy while the Steam copy was running, so the run
  was stopped. The correction of the loading screen fault of run 9 is therefore still unchecked in the game.

Next: lab run 11, below.

## Lab run 11 (2026-12-23, one PC, three copies: Ubisoft, Steam, Gold)

Observed in the game, adapters from 66cdade (History 0477dd28, Gold 11f25c0e). All 15 replay comparisons: 0 different turn
checksums. No game crashed.

- **Passed: a second Gold room after a match** (fix f3f5c11). `crossplay-roster-stale-n1` shows that the old row was
  removed; the match before it had 729 equal turns.
- **Passed: Gold as host**, again, and two Gold rooms without a match in between.
- **Passed: Gold host with a Ubisoft and a Steam guest and one CPU**, with the whole way: match, save, new room, the save
  loaded, played on (turn 245 saved, 499 reached). First complete match of three people and first loaded save with Gold
  as host in the lab. The new room after a loaded match also confirms the loading screen correction of run 9 for this
  way; the same case with a History host is still unchecked.
- **Failed: the same three players after they had changed colours, teams and positions** (`gold-host-three`, code k2: someone
  is not Ready). Every light was green, because the guests always draw the host green, but the host's own Ready was
  missing. Cause, from the Gold program (`0xa536d0`, `0xaa81c0`): Gold clears the host's Ready whenever a colour, team
  or position event of **another** player arrives, and the host has no READY button. START then waited for ever.
- **Failed: a Gold guest was Ready without a click** (`killed-guest`; the room itself survived the ended guest, its seat was
  free after 1 s and took a CPU). Same place in Gold: a guest's Ready is cleared when its **own** option event arrives,
  and the adapter took that notification for a click. That it was this notification in the run is concluded from the
  code; it was not logged.
- Both are changed in 2daba4d: the host's Ready is restored with the original event, and in a room only the toggle counts as
  a click. Two identical builds each (History d618e6f0, Gold c172f9fc), all native tests passed. **Not yet run in the
  game.**
- **Failed: loading a save with Ubisoft and with Steam as host.** Match and save were fine; after the guest joined the room of
  the save, the games did not answer the lab for more than 60 s. A foreign video render used the processor completely
  from 12:12 on, and the transfer code has not changed since run 9, where the Ubisoft case passed. So the load looked
  like the cause; lab run 12 failed the same way on a quiet PC, see there. The later Gold save case passed, partly after the render had ended.
- `save-gold-host` failed through the lab driver (it pressed LOAD GAME twice). `three-ubisoft-host` ended before START because
  the Gold guest did not answer the lab; the reason is not known.
- **The crash while leaving did not come back** in six matches with gaps from 0.3 to 1.6 s, both orders. The lab reported them
  as FAIL because it counted the normal line of a room end. The crash of run 10 stays unexplained and is not fixed.

## Lab run 12 (2026-12-23, one PC, three copies: Ubisoft, Steam, Gold)

Observed in the game, adapters from 2daba4d, no other heavy program running. All 16 replay comparisons: 0 different turn
checksums. No game crashed.

- **Passed: the host's Ready** (`gold-host-choices`). The host's own choices never clear it, a guest's team change does, and it
  comes back at once. `gold-host-three` and, for the first time, `three-ubisoft-host` passed as well.
- **Passed: loading a save** with Ubisoft as host (transfer 63 s), with Gold as host, and with Gold as host and two guests.
- `gold-guest-choices` failed through a comparison in the lab script. The Gold guest was correctly not Ready after its team
  change. The script is corrected, the case is not repeated yet.
- **Failed: loading a save with Steam as host.** The Ubisoft guest did not answer the lab from about 2 s after it joined the room
  of the save until the host left, then at once. The PC was quiet, so the processor load named under lab run 11 is not
  the explanation. Probable cause, from the code and a small reproduction, **not proven in the game**: the game empties its
  whole message queue before it draws. The adapter works in a 20 ms timer; when one pass takes longer, the next timer
  message is already waiting and the game draws no picture. The memory check in `Readable()` is expensive for large
  regions (measured 25 to 600 microseconds) and runs very often for each packet.
- **Failed: START after a player's game was ended** (`killed-guest`). The seat was free after 6 s and everybody was
  Ready, but START led nowhere. Cause, from the program code: the original leaves the name of a player who left in the
  seat's row (History `0x586a50`), and closing the seat for START does not clear it either (`0xed8d5f`). The adapter waited
  for an empty name, gave up after 30 s and began the lobby again without a word; the 30 s gap is in the room log. This
  concerns every room in which a seat that somebody left is still empty at START.

Changed after the run, two identical builds each (History ad07a1fa, Gold ab94001f), all native tests passed, **not yet run
in the game**:

- The host removes a leftover name from a seat that is closed.
- `Readable()` asks the page table first (`K32QueryWorkingSetEx`, about 1 microsecond) and falls back to the old check.
- After a pass of 10 ms or more the timer starts anew, so that the game can draw; receiving a save is limited to 8 ms per pass.
- New lines in `native-status.txt`: `crossplay-tick-max<ms>-slow<count>` and `crossplay-room-restarted-m<line>-s<START lost>`.

Open: when a START is given up, the players see no message, and START has to be pressed again.

## Lab run 13 (2026-12-23, one PC, three copies: Ubisoft, Steam, Gold)

Observed in the games, with the adapters built from 047349b:

| Case | Result |
| --- | --- |
| Gold rooms without a match, Gold host's choices | pass |
| Gold guest's choices | failed in the lab script only: it wanted to press READY for a guest that was Ready already |
| Gold host with one guest, again, with two guests | pass |
| Save loaded, Ubisoft host (guest in seat 3) | the save arrived, the host gave the room up 10 s after START |
| Save loaded, Steam host (guest in seat 2) | the save arrived for the first time, START was refused by a message box |
| Save loaded, Gold host with one guest and with two guests | pass, played on past the saved turn |
| A guest's game ended by force, then START | pass (failed in run 12): the seat's leftover name no longer blocks the room |

All 13 compared replays agree on every turn; the replays of the two failed loads do not exist. The Steam host's guest
answered during the whole transfer, so re-arming the timer helped. The transfer is not faster: about 85 to 95 s for the
two History hosts.

Two causes, both fixed after the run, neither seen in a game yet:

- **The answer to START stayed in the guest's buffer.** The guest queued the start of the saved world and its receipt in
  one pass; the channel writes at the beginning of the next pass, and by then the game was loading. The host waits 10 s
  for the receipt. `Channel::Flush` now writes at the end of each pass. This was a race before, too; the timer change
  made the guest lose it.
- **START was refused with SAME TEAM** (the picture shows a message box over the lobby, not its text; the History guests
  of the Gold host show the map's own teams for their seats, 2 and 2 instead of 3 and 4). The lobby of a loaded save has
  the map's teams, and on Twin Peaks seats 1 and 2 share one. In a room, the host's lobby no longer applies this check
  to a loaded save: the match takes its teams from the save. This moves the History menu pins; the catalog digest of the
  next release changes and needs the owner's approval.

Open: History players see the map's teams, not the saved ones, in the lobby of a loaded save (display only as far as
seen). When a START is given up, the players see no message, and START has to be pressed again.

Next: lab run 14 with both fixes: the two History save cases and the Gold guest's choices. The lab now records the teams
at START and the text on the screen when a world does not come.

## Lab run 14 (2026-12-23, one PC, three copies: Ubisoft, Steam, Gold)

Observed in the games, with the adapters and menus built from baa2824:

| Case | Result |
| --- | --- |
| Save loaded, Ubisoft host (guest in seat 3) | pass: world 26 s after START, played from turn 384 to 781 |
| Save loaded, Steam host (guest in seat 2, on the host's team in the lobby) | pass: world 26 s after START, played from turn 398 to 793 |
| Gold guest changes team, colour and start position, then READY and START | pass |

All 5 compared replays agree on every turn, and no game crashed. Both fixes of run 13 are confirmed in a game: START of
a loaded save works with either History edition as host, also when the map puts host and guest on one team. With run 13,
loading a save has now passed with each of the three editions as host.

Limits: one PC over loopback, one guest per History host, one map (Twin Peaks). Three players with a save were only
tested with Gold as host. No real Internet connection was involved.

Open: the save takes about 80 to 95 s to reach the guest with a History host; the lobby of a loaded save shows the map's
teams and the saved seats as open; the players see no message when a START is given up.

### After run 14: the three open points (not seen in a game yet)

- **Transfer:** the save no longer waits for the host's menu frames, see
  [SAVED-GAMES.md](network/SAVED-GAMES.md#sending-the-save), "WePlay Online rooms". Both sides show the percent
  that has arrived (`room-saved-progress`).
- **The lobby of a loaded save** shows the seats of the save (`room-saved-roster`, from the original's player rows: name,
  person/computer/nobody, team). A seat nobody has taken yet names the person who played it. Teams, start positions and
  seats cannot be chosen there. The host knows the rows from the file it selected, a guest from the first part of the
  transferred file. They are for display only: nothing is decided by them. The colours of the taken seats are still the
  lobby's own; whether the save always keeps them is not checked.
- **A START that is given up** is told to every player in the lobby chat (`room-notice`): somebody left, or the settings
  did not match and are compared again. The host also learns it when everybody is Ready and the settings do not match for
  five seconds.

## Speed of WePlay Online and of an update (2026-12-23, played in lab run 15)

A performance review measured the launcher side. What changed:

- **Delay in the match:** every relay step waited with `Event.wait`, which Windows rounds up to its 15.6 ms clock, and
  the lobby service waited 50 ms. The waits are now an exact 3 ms and received data is passed on in the same step.
- **Joining:** the host asks the directory for waiting guests every 2.5 s in the first five minutes after the lobby
  opened or changed, every 5 s up to 30 minutes, then every 10 s. The package is checked once per attempt, not twice.
  While an attempt runs the game looks for its room four times per second.
- **Requests to the directory:** an unchanged lobby is reported every 80 s (it expires after 180 s). The game asks for
  the list every 10 s only while the WePlay Online panel is open, otherwise once a minute. The panel says so with the
  reserved request id `...4`, which is no click and does not count as one. The worker checks the Discord message every
  ten minutes.
- **During a match:** the elevated network worker asks EasyTier for its peers every 3 s, and every 0.5 s only while
  players come or go. Of the old session logs only the newest five are kept.
- **Install and update:** every byte of the new copy is read once after it was written, not three to five times
  (`verified_copy.installing`). An old copy is removed without reading files whose size, time and file ID are those of
  its last successful check; every other file is read first. The shaders the renderer has built move to the new copy.

Not done: the LAN coordinator still logs one line per second for its own status question (about 100 bytes; a change
means a new server program in every copy), and the package ships no compiled Python files (0.1 s per action), because
the elevated worker refuses every compiled file on
purpose. The launcher still waits one second before it counts a room as bound; the player does not wait for that.

## Lab run 15 (2026-12-23, one PC, three copies: Ubisoft, Steam, Gold)

First run with the fixes of the launcher, UX and performance reviews. 22 of 23 cases passed; all 28 comparisons of the
replays are equal turn for turn. Seen: the new panel, lobby page and status lines in both editions (German and English).

- **A save reaches every guest at once:** the slowest took one second in the lobby (80 to 95 s before). Ubisoft, Steam
  and Gold as host, Gold also with three players.
- **The lobby of a save** shows the teams, the computer player and the free seat of the save on every page.
- **The leave crash of run 10** did not come back in six leaves (gaps of 0.3 to 1.6 s). Its cause is still not known.
- **leave-after-start** failed in the lab, not in the game: START now begins the match in less than 1.5 s, so the guest
  that was to leave the lobby was already loading. The picture shows the running match. The lab leaves earlier now.
- The long loads (up to 114 s) came from other programs on the PC: less than 2 GB of memory was free at the start.

Two defects of the lobby were found and fixed (both seen working in lab run 16):

- The host read "everyone is ready" while a new guest had not taken its seat: the launcher names a player a moment
  before the lobby shows it. In the lobby of a save the seats are taken only at START, so the page now tells the state of
  the room there: players missing, save on its way, not everyone ready, everyone ready.
- **Guests of a save got its seats in the order they joined.** With three players two of them could have swapped their
  kingdoms. The host now gives everybody the seat with its name; a player with another name gets the first free one.

## Lab run 16 (2026-12-24, one PC, three copies: Ubisoft, Steam, Gold)

Observed in the games, with the adapters of rc4.20-dev.2 (History 989a0965, Gold 676a483b) and its menus:

| Case | Result |
| --- | --- |
| Save loaded, Gold host, one guest | pass, seat as before |
| Save loaded, Gold host, two guests that join in reversed order | pass, both seats as before |
| Save loaded, Ubisoft host and Steam host | pass, seat as before |
| A guest leaves and joins again; a guest leaves after START | pass |
| Three editions, Ubisoft host | pass |

All 13 compared replays agree on every turn. The pictures of the saved lobby show the lines about missing players, the
save on its way and players that are not ready. One PC over loopback; no Internet connection, no LAN between two PCs.

## A Gold guest in a Gold host's room (2026-12-26, player report for rc4.20-dev.2, code reading)

Reported from two PCs in one home network: the host's page was fine, the guest's page stayed at "Joining the lobby ..."
and "NEO-Logistics: settings are being compared" without seats, and the room ended after 84 and 101 seconds.

**Cause.** `ReadyRoomSupported` in `native/crossplay_production_room_lobby.inc` came with the first room a Gold host
could open and allowed no Gold guest there. The adapter then waited for ever instead of ending the room, so the console
answer `room-ready-action` stayed `0`, and the page waits for that answer before it shows the seats. Every member's
adapter has this check, also a History guest's in such a room. A History host with several Gold guests was never
refused. All labs before had exactly one Gold copy, so none could see it.

**Cure.** `native/crossplay_room_editions.h` allows every mix of the three editions; a room it does not know ends with
the usual text instead of waiting. The room traffic of the adapters is unchanged.

**rc4.20 and this version.** Both have the same room ID and meet. The launcher says `gold_rooms` in the hello of every
join, and a Gold host says it to a Gold guest in the start message. Without it the join into a room with a Gold host and
a Gold guest ends at once with a reason, nobody seated moves and the seat stays free. rc4.20 then shows its text about
game files that do not match the WePlay version; this version also lists the lobby as "Other WePlay version".

**Next build that needs new menu pins anyway:** add a text of its own to the in-game page, for example "Everybody in this
room needs the newest WePlay version" (`r_...` in `mixed_lobby_choice.lua` and the History page), and map
`crossplay_lobby_version` to it in `online_session.py`. New menus alone would give the rooms a new ID, and rc4.20 could
not join at all.

Fault and cure were seen in games on one PC on 2026-12-26 (two players, four rooms, one with save and reload).
Open: rooms of three or more with two Golds, two PCs, Internet.

## Pictures of the computer players (2026-12-31, code reading and hidden games; branch `claude/ai-pictures`)

- **Where they were right already (seen):** single player seat page, chooser, loading screen, player bar and session report
  (Ubisoft and Gold with all five WePlay AIs between their runs, Steam with three; the chooser in Ubisoft only), and the
  seat list of a fresh room.
- **The gap:** the lobby of a loaded save hid the picture of every seat without a present human, so of every computer player,
  the original ones too, in all three editions. `savedRows` in `mixed_lobby_page.lua` now looks the name of the save up in
  `MapSetup.GetAINamesListSorted` and sets its picture. Free seats, absent people and unknown names stay without one.
- **Seen on 2026-12-31** in a hidden three-edition room (Steam host, Ubisoft and Gold guests, Kingfredo as computer player):
  his picture is in the fresh lobby and in the lobby of the save on all three pages; both matches without a checksum difference.
  Lab package only, other editions as host not repeated.
- **Still open:** on the host's page of a save, people who have joined show no picture and no colour before START.
- **Not ours:** the loading screen of a loaded save shows no players at all, in the original too.
- **For the next package:** the menu pins move (`65e48d19` to `c70672ce`, Gold `f5dd344b` to `0a25f97e`, with the AI pack
  `ed284d24` to `cf36e542`, Gold `40ae1cc0` to `d60aa367`). With the released AI pack and NEO mask 115 the catalog digest
  becomes `fcbea51a...`. It is not in `APPROVED_DIGESTS`: that needs the owner.
