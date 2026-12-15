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
- A second lobby without a restart (re-binding in the same process).
- The On12 host trusts Windows system DLLs by their Microsoft signature and
  system path instead of one hash per Windows build.
- One local connection between game and launcher instead of polled files.

Status, 2026-12-15:

- **Create leads to the map screen: moved to stage 2.** It needs no adapter
  change. `tools/gold/mixed_room_menu.lua` leaves a room host in the stock
  browser after `toSessionList()`; the browser already exports
  `weplayOpenMixedCreation()` for a room host. One call there puts the host on
  the map screen and shares the stage 2 catalog digest.
- **System DLL trust: built, not yet qualified.** `native/windows_system_file.h`
  accepts a loaded Windows component by its system-directory path plus the
  Windows catalog signature (APIs resolved at run time, no new static imports,
  30 to 46 ms per check, x86 fixture `native/windows_system_file_build.ps1`).
  The On12 host uses it for `apphelp.dll` in place of the hash pins (host code
  105). Open: lab start with the shim engine loaded (compat layer on the lab
  copy's exe path), and the owner's yes for the new payload manifest digest in
  `QUALIFIED_PAYLOADS`. The DXVK native graphics host
  (`native/supersampling_hook.cpp`, failure 202) carries the same single pin; it
  is not shipped (`QUALIFIED_BUILDS` is empty) and must get the same check
  before it ever is.
- **Second lobby without a restart: required (owner, 2026-12-15).** A restart
  after a session must not be necessary. Branch `claude/crossplay-rebind`
  builds the teardown in the adapters: console command `unbind-room` (runtime
  closed, room hooks released, LAN neo patches restored, launch record back to
  solo), a native answer to "freshly bound or came back from the room", and
  the menu script that reports the reserved request id `0…03` ("left") and
  rebuilds the main menu. Known obstacles: `CrossplayLogisticsActive` and
  `CrossplayLogisticsIntent` have no `Release`; Gold has redirected the
  account client and logged in (`GoldLateBindActivate`), which
  `GoldLateBindUninstall` refuses to undo, so Gold needs either a reviewed
  account teardown or a re-bind that keeps the Gold installation. The launcher
  frees the room on the "left" request and returns to idle (stage 2). The
  automatic restart stays only as the fallback for a process that cannot
  unbind. New adapters need the three-host acceptance.
- **Local connection instead of files: deferred.** With one state owner in the
  backend and requests that are always consumed (stage 2), the files are no
  longer a source of dead ends. Revisit only if the chain test shows timing
  problems.

## Working rules

- The agent tests. The owner plays only at the end.
- Technical decisions are the agent's. The owner is asked once per build, with
  the evidence: publish yes/no, together with any new trust checksum (catalog
  digest, self-built DLL pin).
- Lab runs: S7 only windowed and small; own test copies only; lab runs on this
  PC need one UAC click from the owner while the lab launcher is not elevated,
  so batch them and say so in one line.
