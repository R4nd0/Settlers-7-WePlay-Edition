# Crossplay usability plan

Owner request, 2026-12-15: make hosting and joining a WePlay Online (public
crossplay) game pleasant. The owner's verdict on the current flow: "a
collection of popup windows, dialogs, unhelpful warnings, and in the end
nothing works". This plan replaces step-by-step patching of that flow.

It builds on `docs/OPEN-ROOMS-PLAN.md` (late binding, map chosen in the game)
and the owner decisions recorded there: the launcher only starts S7; single
player, LAN and WePlay Online are chosen inside the game; one public crossplay
lobby list for every edition mix.

## Target experience

- **Host:** main menu, WePlay Online, Create. The player lands on the game's
  map and seat screen. Friends appear. Start.
- **Guest:** main menu, WePlay Online, pick a game, Join. The player is in the
  lobby.
- **Leaving** a lobby or a match returns to a state from which the player can
  host or join again.
- **No popup** between the click and the lobby: no Windows prompt, no launcher
  dialog, no message box. One status line inside the WePlay Online panel says
  what is happening ("Connecting", "Checking game files", "Room ready") or why
  it failed, with a retry.
- The lobby list shows only games that can be joined now.

## What the flow is today (dev.11/dev.12, measured 2026-12-15)

Windows that can appear between "Start S7" and a lobby:

1. UAC for the per-copy network rule (at game start).
2. In-game message box "WePlay is joining the lobby. The game stays open."
   (shown for Create as well).
3. Launcher dialog "Allow EasyTier connection": five paragraphs, shown for
   every new connection, on top of the running game.
4. UAC for the EasyTier worker, named "Python".
5. With On12: the game's "Could not reset Direct3D Device" error (see below).
6. In-game "Could not join the lobby" after a fixed 120 s timer, or the
   catch-all "Connect the game directory in the launcher".
7. Launcher "The operation could not be completed. Error code ...".

Lab run of the whole chain (dev.12 at `6cee87a`, Ubisoft History copy, On12
windowed, launcher not elevated, driven through the Lua bridge):

- Start: 12 s, fine.
- WePlay Online opens the list; Create lobby writes the request; the launcher
  shows the consent.
- After consent and the EasyTier UAC the overlay came up
  (`internet_connected`), the room services started.
- The game then stopped answering for two minutes and exited with code 1.
  `weplay-room-handoff.v2` was never consumed, so the game never bound.
- **Suspected cause, not proven:** the UAC prompt switches to the secure
  desktop, the D3D9 device is lost, and the On12 path cannot reset it
  ("Could not reset Direct3D device parameters (error:88760868)"). The same
  dialog was seen twice before on that day, each time after a UAC prompt. The
  injected lab Lua bridge is the other candidate and must be ruled out.

Other defects found the same day:

- On12 start refused with host code 105 after Windows servicing replaced
  `apphelp.dll` (single pinned hash). Fixed in dev.12 by a second pin; the
  pin-per-Windows-build approach itself is brittle.
- A late-join thread that died on an unexpected exception left every later
  in-game click unanswered (fixed in dev.12: it reports and keeps running).
- After a lobby was bound once, "WePlay Online" disappears from the main menu
  until the game restarts: late binding is one-shot per process
  (`GoldLateBindActivate` cannot be undone; `UnbindRoom` only restores the
  launch record).
- A dead lobby stayed listed as "Open"; joining it failed after about 60 s
  with `directory_join_unavailable`.
- The public lobby title carried the player's name.

## Diagnosis

The foundation is sound: mixed rooms with three editions, checksums, save and
reload pass the three-host acceptance (T5).

The layer above it is fragile by construction:

- Four parties (game adapter, launcher UI, launcher backend, elevated worker)
  talk through about six polled files (`global-games-v1.txt`,
  `global-join-v1.txt`, the lobby command file, `state.json` of the EasyTier
  worker, `weplay-room-handoff.v2`, `room-lock-v1.txt`).
- Nobody owns the overall state. A failure in any hop ends in a dead end and
  surfaces as a generic text somewhere else.
- A game process can be bound to a room once.
- There was no automated test of the chain. The owner was the test.

## Stages

### Stage 1: it works, and the agent proves it (dev.12)

Goal: a player with the current UI gets from "Start S7" into a hosted lobby
and a second player joins it. No new UI.

- An automated chain test in the lab that an agent runs before every release:
  start, WePlay Online, Create, room bound, map chosen, lobby listed, second
  client joins, match starts, both leave. Host on this PC, guest in Windows
  Sandbox (see the `weplay-release` skill, T9). The seed is
  `G:\Claude\Projects\Weplay\rc4.18-dev.11-lab\chain.py` (bridge attach, widget
  texts including table contents, click by text, mode and late-bound state).
- No Windows prompt while the game runs. dev.12 already asks for administrator
  rights once at launcher start; verify that network rule, EasyTier and game
  start then run without a further prompt.
- Find and fix the freeze after the overlay comes up. Prove or refute the
  secure-desktop/On12 hypothesis first; check DXVK as the control.
- Publish dev.12 only when the chain passes in the lab.

Done when: the chain test passes twice in a row for a History host with On12
and with DXVK, and once with a Gold host; the evidence is written down
(room traces, launcher history, directory listing before and after).

### Stage 2: no popups (dev.13, launcher and menu script only)

One status channel instead of scattered message boxes. No adapter change, one
catalog digest (the menu script changes `Interface.bba`).

- The backend owns one session state machine: idle, consent, connecting,
  verifying, binding, in lobby, in game, closed, failed(reason). Every hop
  reports into it; every failure returns to idle with a reason.
- The launcher writes that state into the snapshot the game already reads; the
  WePlay Online panel shows it as one status line with a retry. Remove the
  message boxes, the 120 s timer and the catch-all text.
- EasyTier consent once, short, before the game starts, remembered. The
  launcher shows nothing on top of a running game (no dialogs, no memory
  warning); details go to the history.
- The lobby becomes public when the room exists and has a map. Dead lobbies
  leave the list within about 30 s; a join that cannot work fails at once.
- After a bound lobby ended, WePlay Online stays in the menu; the launcher
  restarts the game by itself and returns the player to the list.
- Neutral default lobby titles. Texts follow the game language.

Done when: the chain test passes with zero windows other than the game between
click and lobby, and every injected failure (overlay refused, directory down,
lobby gone, content changed) shows its reason in the panel and allows a retry.

### Stage 3: like a built-in multiplayer (adapters, three-host acceptance)

- Create leads straight to the map and seat screen, without the stock session
  browser.
- A second lobby without a restart (re-binding in the same process): built, see
  "Second lobby without a restart" below.
- The On12 host trusts Windows system DLLs by their Microsoft signature and
  system path instead of one hash per Windows build.
- One local connection between game and launcher instead of polled files.

## Second lobby without a restart (stage 3, built 2026-12-16, not run in a game)

Owner decision, 2026-12-15: a game restart after a crossplay session must not be
necessary. Built on branch `claude/crossplay-rebind-6122b1`; covered by native
fixtures and Lua tests only. Nothing below was observed in a running game.

### Contract (adapter, console prefix `weplay-crossplay-v1:`)

- `unbind-room` answers `1` when the process is a plain game again: room runtime
  closed, every hook the room installed released or inert, launch record
  restored, `mode` answers `solo`, `late-bound` answers `0`, `directory-join` is
  accepted again, and a later `bind-room` works like the first (host or guest).
  It answers `0` and changes nothing when the process is not late-bound, on
  another thread, while the original game has a lobby or a started session, when
  a hook is not exactly the room's own, or when the edition cannot undo its part
  now. A failure after the first release stops the process (`__fastfail`).
- `room-departed` answers `1` while a late-bound room's runtime has ended
  (failed or closed). It survives a menu rebuild; the menu script uses it to tell
  "came back from the lobby or a match" from "freshly bound".
- The menu script (`tools/gold/mixed_room_menu.lua`, both editions' kernels)
  asks `unbind-room` once a second outside a session when the room is departed,
  or when the player went to the browser and came back to the main menu without
  a lobby. After `1` it sends `directory-join:<nonce>:0000000000000000000000000000003`
  (History: `weplay-directory-join-v1:`), retried for five seconds, and calls
  `G.state.returnToMainMenu()`.
- A late-bound game no longer shows "close the game" when its room ends: no
  notice when the lobby was already left, otherwise a notice to leave the lobby.

### History (Ubisoft and Steam): full teardown

`CloseRuntime` (room channel, timer, session/configuration/outgoing observers,
start hold), then `CrossplayLogisticsIntent::Release` and
`CrossplayLogisticsActive::Release` (original bytes only over their own jumps;
ledger, resume and counters forgotten), then the LAN/solo NEO patches are
written back (`RestoreLanNeoPatches`, now only over original bytes), then the
launch record. Nothing of the room stays installed. Not released because it is
not room-specific: the console bridge and the local platform of every start.
The shared engine flag and the world-math modules are Gold-only.

### Gold: re-bind variant (login kept)

No logout is established for the Gold executable and the guarded SDK login is
one per process, so the account is not brought back to idle. `unbind-room`:

- closes the runtime (slot gate, Ready hold, start hold, local observer and the
  observers), releases both NEO comparator hooks and the saved-game post-load
  hooks, and writes the engine flag back to the value it had before the world;
- keeps the late-bind patches, the loopback slot 127.0.0.2, the login hook and
  the logged-in account ("parked"), and the six world-math modules (they have no
  release and are inert without an owned world; a later room reuses them);
- when the login never reached the SDK (configuration fetch failed) and the
  account is idle, removes the installation like after a failed bind;
- refuses in any other account state (login in flight, failed after dispatch).

The next `bind-room` reuses the parked login only when `GOLD_AUTH_PORT` and
`GOLD_CONFIG_PORT` of the handoff equal the ports of the first room and the
account is still logged in with its backend. Otherwise it answers `0`.

### What the launcher has to do (stage 2 side)

- Treat lobby id `0000000000000000000000000000003` in `global-join-v1.txt` as
  "this game left its room": end the room (lobby service, directory report,
  overlay) and return the session state to idle. The report is best effort (it
  needs a fresh directory snapshot), so the closed room channel of the game
  must end the room as well.
- Gold: keep one local Gold service (login and configuration) per game process,
  on the same two ports, alive between rooms; a new room attaches to it. With
  new ports the Gold game must be restarted.
- Write a new `weplay-room-handoff.v2` only after the unbind report or when
  `late-bound` answers `0`. A bound process does not take it: the file (with
  the room secrets) would stay on disk until the game is plain again, when the
  plain menu polls `bind-room` once a second.

### Lab checklist (orchestrating session)

For each edition, once as host and once as guest: bind, enter the lobby, leave
it, check `mode` = `solo` and WePlay Online in the menu, bind again, play a
match to matching checksums, leave, check `solo` again, then a stock LAN game
(History) or a single-player game (Gold). Also: back out of the browser without
a lobby; leave while the other side is still in the lobby; a saved-game room;
NEO on in the first match and off in the second. If `unbind-room` keeps
answering `0` at the main menu, read `room-diag` and whether the original
session object is still readable as a lobby (main+0x14, phase 1).

## Working rules

- The agent tests. The owner plays only at the end.
- Technical decisions are the agent's. The owner is asked once per build, with
  the evidence: publish yes/no, together with any new trust checksum (catalog
  digest, self-built DLL pin).
- Lab runs: S7 only windowed and small; own test copies only; lab runs on this
  PC need one UAC click from the owner while the lab launcher is not elevated,
  so batch them and say so in one line.
