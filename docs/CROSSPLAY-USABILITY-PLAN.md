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

Status, 2026-12-16: built, unit tests only, not run in a game. Design, pins and
lab checklist: "Stage 2 design" below. Two things changed against the list
here: there is no `closed` state (a room that ends returns the launcher to
idle), and the restart is only the fallback for a game that stays bound.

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
- Default lobby titles name the game id, the host and the map (owner decision 2026-12-20). Texts follow the
  game language.

Done when: the chain test passes with zero windows other than the game between
click and lobby, and every injected failure (overlay refused, directory down,
lobby gone, content changed) shows its reason in the panel and allows a retry.

### Stage 3: like a built-in multiplayer (adapters, three-host acceptance)

Status, 2026-12-16 (rc4.18-dev.13 carries all of it; nothing was run in a game):

- **Create leads to the map screen: done in stage 2**, without an adapter
  change, for Gold and History hosts ("Create leads to the map screen" in the
  stage 2 design).
- **Second lobby without a restart: built** (owner decision 2026-12-15: a
  restart after a session must not be necessary). Adapters and menu script:
  "Second lobby without a restart" below. Launcher: "After a room" in the stage
  2 design. The automatic restart stays as the fallback for a process that
  cannot unbind. New adapters need the three-host acceptance.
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

## Stage 2 design

Status: implemented on `claude/crossplay-ux-stage2-d5dfe8` with unit tests only. Nothing in this
section has been run in a game. The lab chain test of stage 1 has to check it (list at the end).

### One state, owned by the late-join thread

`tools/installer/online_session.py` holds the state object (`Session`). `LateJoin` owns it; every
step of hosting and joining reports into it and nothing else decides what the player sees.

Every state change, failure code, lobby event (except roster updates) and the end of a room with its
reason (`room_left`, `room_restart`, `room_channel_lost`, `room_service_failed` with the service's code,
`room_pump_closed`, `game_exited`, `launcher_stopped`) is also written to the game copy's
`LocalData/weplay-online.jsonl` (2026-12-20): one JSON line each, UTC time, states, codes, slots and
counts only, never names, titles, tokens or addresses. At 512 KB it moves to `weplay-online.1.jsonl`.

The S7 start (`lan-play`) serves its game's native sessions only from this PC's own LAN coordinator
(`desktop_backend.own_lan_hub`, 2026-12-20). It used to join the first coordinator found on the LAN, so with two
WePlay PCs in one network the host's WePlay Online lobby created its native session on the other PC; when that
service failed, the host's game crashed in its own session-create code (dev.15 field test). WePlay lobbies, LAN and
Public, have their own services. Another PC's coordinator no longer blocks the start with `version_mismatch`.

While the game runs, `crossplay_late_join.DiskWarmer` reads the copy's lobby-start folders (EasyTier, Launcher,
Python, Windows helper) at background I/O priority, again every 5 minutes while no attempt runs, and reads one block
past the file cache every minute so a hard disk does not spin down in the menu. In the dev.15 field test the copy sat
on a 5400 rpm disk that sleeps after 20 minutes: cold reads made 30 of the 37 s of "connecting" (EasyTier, the
adapter and the relay took about 5 s). It changes no file; the lobby start still checks everything itself.

| State | Meaning | Panel |
| --- | --- | --- |
| `idle` | nothing in progress (also after a room ended) | list, Create and Join enabled |
| `consent` | checking the remembered permission and the player name | busy |
| `verifying` | checking the game files against the crossplay catalog | busy |
| `connecting` | directory grant and EasyTier connection | busy |
| `waiting` | guest holds a seat, the host has not closed the room yet | busy, Cancel |
| `binding` | room handed to the game, waiting until the game's room channel is connected | busy |
| `in_lobby` | the game is bound to the room | panel closes by itself |
| `cancelling` | the player's Cancel was read; the step in progress is ending | busy, no Cancel |
| `closing` | a room that ended is being closed (lobby service, overlay) | busy, no Cancel |
| `restarting` | the launcher restarts the game for a new lobby (fallback) | game exits |
| `failed` | the attempt ended; the reason says why | reason text, buttons enabled |

`failed` behaves like `idle` for the next click. There is no `closed` state: when a room ends the
launcher closes it and is `idle` again (owner decision 2026-12-15, a restart after a crossplay
session must not be necessary). Whether the game process can take another room is the game's own
knowledge, see "After a room".

Reason codes (sent with `failed`, never free text, never personal data):

| Reason | Cause (launcher error codes) |
| --- | --- |
| `consent_missing` | the EasyTier permission is not remembered for this installation |
| `name_invalid` | the player name is not plain ASCII |
| `files_changed` | `crossplay_content_changed`, `crossplay_catalog_*`, `crossplay_edition_mismatch`, `crossplay_unavailable`, `version_mismatch` |
| `directory_down` | `directory_unavailable`, `directory_not_connected`, `directory_invalid`, `directory_join_failed` |
| `lobby_gone` | not listed any more, `directory_join_unavailable`, the host did not answer in 20 s, `crossplay_lobby_closed`/`_lost`/`_kicked`/`_refused`/`_started` |
| `lobby_full` | `crossplay_lobby_full` |
| `overlay_failed` | every `internet_*` code (EasyTier refused, timed out, overlapping network) |
| `game_not_bound` | the game's room channel did not appear: not within 20 s after the game read the handoff, or not within 45 s at all |
| `restart_needed` | `gold_restart_needed`: the Gold login service of this game process is gone, no further room can be bound |
| `internal` | anything else, including unexpected exceptions |

The original error code goes to the launcher history: the backend emits `online_session`
(`state`, `reason`, `detail`) and `online_note` (`code`), and `LauncherDiagnostics` records a
failed attempt's code, or `online_<reason>` when the code is not one of the launcher's texts. The
panel only gets the reason.

### What counts as bound (dead-end fixes after the review of 2026-12-16)

The handoff file disappearing proves nothing: the adapter deletes it when it reads it, valid or
not (`BindRoomFromFile`), and `LateBindRoom` can still fail afterwards. The launcher's proof is
the game's own room channel (`SessionPump.game_connected`): its slot is authenticated at the room
broker of this launcher (host), or its stream is open at the seat gateway (guest), and still
there one second later. Without it the attempt ends with `game_not_bound`, the room is closed and
the lobby is never published. In a live room the same signal ends the room when the channel
stayed away for five seconds (the host left the lobby and no `left` request came).

`LateJoin` runs two threads. The reader takes every request of the game within a third of a
second, whatever an attempt is doing, so a Cancel is read while a connection step blocks and no
request file stays behind. The worker runs one attempt and its room; the cancel hooks of the
directory grant and the EasyTier start ask the panel's Cancel first. `restart` is the session
state `restarting` itself, not a flag beside it.

Gold: one failed pump does not give the login service up (200 in a row do). A service the game
logged in through that is gone is not replaced by one with other ports, which the adapter would
refuse for every later room; the attempt fails with `restart_needed`.

### Status line in the snapshot

`LocalData/global-games-v1.txt` keeps its header. One line follows it, before the lobby rows:

```
weplay-games-ui-v1|<nonce 32 hex>|<sequence>
#s|<state>|<reason or ->|<flags or ->|<count>
<lobby rows>
```

- Lines that start with `#` are not lobby rows. Both panels of this package skip every `#` line
  they do not know, so later additions do not break them.
- Flags are single letters: `d` or `e` is the launcher language (German, English); `a` asks the
  panel to open by itself on the main menu (after a restart, cleared with the first request or
  after 90 s).
- `count` is the number of requests of the game this bridge has taken. The panel remembers it at
  a click; when it changes, the launcher has the request and its state is the answer. Without a
  change for 10 s the panel says that the launcher does not answer.
- A lobby row may carry the state `n` (listed, but not joinable now: its host did not answer a
  join a moment ago). Without the status line it is written as `s`.
- The bridge writes the status line and the `n` state only when the installed game copy belongs
  to this launcher package (`installation.json` package id equals the package's id). An older
  panel rejects unknown lines; it then gets the old format.
- `Bridge.set_status` rewrites the file at once. The regular 10 s refresh stays.
- The adapter is unchanged: it still only checks the header, 32768 bytes and no NUL.

The panel reads once per second and every 250 ms while a request is in progress. It derives three
local conditions that the launcher cannot report: no snapshot at all (launcher not running), a
snapshot whose sequence did not change for 35 s (list not fresh), and a request the adapter did
not accept.

`tools/game-directory/session_list.lua` (the older list inside History's session browser) opens
the WePlay Online panel when the package has it. Its own list is the fallback of a package
without the panel: it skips `#` lines, knows the `n` state and shows its messages in its title
line instead of message boxes; the 120 s timer is gone there too.

### Requests

The request file stays `global-join-v1.txt` with `<nonce>:<id>`, written by the adapter with
CREATE_NEW. Reserved ids, all through the existing console commands:

| Id | Request | Sent by |
| --- | --- | --- |
| 32 zeros | create a lobby | panel |
| 31 zeros and `1` | restart the game for a new lobby (fallback) | panel of a game that stays bound |
| 31 zeros and `2` | cancel the attempt in progress | panel (Cancel, Back) |
| 31 zeros and `3` | left: the game unbound its room and is a plain game again | menu script after `unbind-room` answered `1` (`mixed_room_menu.lua`) |
| anything else | join the listed lobby with this id | panel |

The running bridge always consumes the file: a valid request of its own nonce is acted on (or
ignored while busy, the status line answers); a wrong nonce, a wrong size (older than one second,
so a write in progress is not cut off) or a leftover of an earlier run is deleted. A bridge that
was closed only takes requests with its own nonce, so it cannot delete its successor's. The same
holds for `room-lock-v1.txt`, and a leftover `weplay-room-handoff.v2` is removed when a game
starts and when an attempt ends before the game took it (`crossplay_session.discard_handoff`,
stage 1).

### After a room

The launcher frees the room (directory entry withdrawn, lobby service and overlay stopped) and
returns to `idle` in three cases: the `left` request, the room connection closing while the game
keeps running (the lobby service ended), and an unexpected failure inside a live room. It keeps
answering requests: a second Create or Join in the same game process runs like the first.

Whether the process can bind again is decided in the game (the adapter's contract is in "Second
lobby without a restart"):

- `unbind-room` answered `1`: mode is `solo`, `late-bound` is `0`, `directory-join` is accepted
  again. The panel is the normal list.
- The process stays bound (`unbind-room` answered `0`, or an older adapter): the main-menu entry
  stays visible (`offered` in `mixed_lobby_choice.lua`: plain, or bound late). A click opens the
  panel, which only explains: a game that is on its way into its lobby gets a status line, a
  game whose room is over the text that a new lobby needs a restart. Nothing restarts the game
  but a click on the panel's "Restart game" button; the game then exits only when the launcher
  answered `restarting`. (Before the dead-end fixes the first tick of the panel sent the restart,
  so a second click on "WePlay Online" in a freshly bound game closed its new room.) The adapter
  refuses `directory-join` in a bound process (`launch->mixed`), so the request goes:
  - History (Ubisoft and Steam), host or guest: the older console command
    `weplay-directory-join-v1`, which has no such gate, with the restart id.
  - Gold host: `room-lock:<nonce>:2:<hex of "weplay:restart">` (file `room-lock-v1.txt`).
  - Gold guest: no channel to the launcher. The panel says so and the player restarts with the
    launcher's start button. With the re-bind adapter this only happens when `unbind-room`
    answers `0`.

For the restart the backend leaves `State/weplay-online-restart.json` (a time stamp), returns
`weplay_restart` in the play result, and the launcher UI runs the same start again without a
window in between. The next bridge finds the marker (valid for 120 s), deletes it and sets the
`a` flag, so the panel opens on the main menu. A game that does not exit within 30 s is not
restarted later.

The room also ends when the room pump of the game stopped while the game keeps running (its
room channel closed). For Gold the login and configuration service is not part of the room: it
belongs to the game process and keeps its two ports ("Launcher side" in "Second lobby without a
restart").

### Create leads to the map screen

`mixed_room_menu.lua`: a room host whose room map is still the host-choice placeholder is taken
from the session browser to the game's own creation page once per menu lifetime, as soon as the
browser allows it (`weplayCanOpenMixedCreation`). Back reaches the browser (LOAD GAME for a saved
room) and the page is not opened again. A room with a map, a guest and a failed room are
untouched. The Gold menu exports its creation callback in `mixed_browser.lua`; for History
`mixed_interface.py` passes the browser's own "Create session" callback (the local `C`, checked
to exist exactly once in the pinned input) to `mixed_guest_browser.lua`, which exports it under
the same two names for a room host only.

### Consent record

`State/weplay-online-v1.json`, written by the launcher UI, read by the backend at every click:

```
{"format":"weplay-online-settings-v1","easytier_consent":1,"consent_asked":1,"lobby_title":""}
```

`easytier_consent` is the version of the consent text the player accepted (0: none);
`consent_asked` is the last version the start question was shown for, so a decline is asked once
per text version and not at every start. The current version is `CONSENT_VERSION` in
`online_session.py` and `InternetConsentVersion` in `MainForm.InternetConsent.cs`; a test keeps
them equal. A changed text raises both. The launcher asks before S7 starts (two sentences, the
long text behind "Show details"); Settings, Network has the checkbox to give or withdraw it.
With a missing consent an in-game click fails at once with `consent_missing`; no dialog opens on
top of the game. The launcher's tabs are disabled while the game runs, so the panel tells the
player to quit the game, allow the connection and start again.

### Quiet launcher

While the game runs, warnings change neither the status line nor the tray; memory notes never
do. In-game attempts report through the panel and the history only. A game that ran and ended
with the generic `game_failed` or `operation_failed` shows its text in the status line without a
message box; specific failures keep their explanation.

### Lobby list

- A hosted lobby is reported to the directory only after the host's game took the room. Until
  then the report carries no game. It is withdrawn when the attempt fails, the room is freed
  (see "After a room") or the game process ends (the reporter sends its DELETE).
- A killed launcher or PC cannot withdraw: the directory drops the host 35 s after its last
  refresh (worker constant, refresh every 10 s from the client). With the 10 s list refresh a
  dead lobby is gone from other players' lists after at most 45 s. Shortening this needs the
  worker.
- A join first checks the list the panel shows (not listed: `lobby_gone` at once), then the
  directory's own list, and waits at most 20 s for the host's grant instead of the 45 s ticket
  time. A lobby whose host did not answer is shown as "not joinable" for 60 s.
- Default title (owner decision 2026-12-20, replaces the neutral title): four characters of the listing
  id, the host's player name and the map, as `4E4E - WePlay Test - Monhaim Valley`. The map part comes
  when the host chose its map in the game (the lobby is listed only then); a long host name is shortened.
  Without host and map it stays `WePlay Lobby 4E4E`. `lobby_title` in the consent record is used instead when the player typed one in the
  launcher (Settings, Network; same rules as before: 48 printable characters, no contact markers).

### Texts

The game's scripts expose no language setting that this project has verified, so the panel takes
the launcher's language from the flags. Before the first snapshot (launcher not running) it shows
short lines in both languages. German texts in the game are written without umlauts, like the
other in-game texts of this project.

### Pins and catalog digest

The menu scripts are part of `Interface.bba` of all three editions. The pin chain is recomputed
in memory from two private fixtures (the History resume fixture and the prepared Gold menu);
the same walk reproduces every pin of the base commit `917a052`. How-to and scripts:
`work/menu-pin-chain/` in the main checkout.

| Step | Base (`917a052`) | rc4.18-dev.13 (stage 2 and re-bind scripts) |
| --- | --- | --- |
| History: game directory (`neo-logistics` `SOURCE`) | `612829ef…` | `9fd745bb…` |
| History: NEO (`midsummer` `SOURCES`) | `60d2c506…` | `4c2d2f9c…` |
| History: Midsummer (`HISTORY_MIDSUMMER`) | `8d2307c7…` | `4d7f9b97…` |
| History: mixed (`BOARD_RECOVERY_SOURCE`, `MIXED_MIDSUMMER_ARCHIVE_SHA256`) | `3a4cd8aa…` | `0587d9ca…` |
| History: board recovery (`BOARD_RECOVERY_ARCHIVE`) | `fd9d0c44…` | `cb1cac87…` |
| History: with the AI pack (catalog row `Base/BBA/Interface.bba`, Ubisoft and Steam) | `1e9a117b…` | `5c385b89…` |
| Gold: mixed menu (`MIXED_MENU_SHA256`, `MIXED_INTERFACE_SHA256`) | `860eaa84…` | `5bec331f…` |
| Gold: with the AI pack (catalog row `Data/Base/BBA/Interface.bba`) | `46b76b98…` | `d4c9546a…` |

The dead-end fixes change `mixed_lobby_choice.lua` and `mixed_main.lua` once more (branch
`claude/crossplay-deadends`), in two commits: the panel fixes, and on top of them the German
panel texts with real umlauts (UTF-8, like the game's own menu scripts; whether the menu font
shows them is checked in the first lab run, and that commit can be reverted alone). The pins in
the code are the ones of the last column:

| Step | rc4.18-dev.13 | with the panel fixes | and German umlauts |
| --- | --- | --- | --- |
| History: mixed | `0587d9ca…` | `96f4d68a…` | `823621b7…` |
| History: board recovery | `cb1cac87…` | `ef900fd8…` | `4374b70a…` |
| History: with the AI pack | `5c385b89…` | `6bd399d4…` | `72f5244f…` |
| Gold: mixed menu | `5bec331f…` | `8a2c49d0…` | `23147a0c…` |
| Gold: with the AI pack | `d4c9546a…` | `099e4b7a…` | `c15b9b6c…` |
| Catalog digest (against the approved dev.13 catalog `5e517e89…`) | `5e517e89…` | `96bad8ae…` | `48cbbf7d…` |

Neither new digest is in `APPROVED_DIGESTS`. The lines to approve are in
`work/dev13-deadends-approval.patch` (last column) and
`work/dev13-deadends-approval-ascii.patch` (the panel fixes without the umlauts).

Catalog digest of rc4.18-dev.13: `5e517e89…`, approved by the owner on 2026-12-16 together with
the re-bind adapters. A digest that is not in `crossplay_content.APPROVED_DIGESTS` makes a staged
package report `crossplay_catalog_unapproved`.

### What the lab chain test has to check for stage 2

1. Zero windows besides the game from "Start S7" to the lobby, for Create and for Join: no
   launcher dialog, no message box in the game, no balloon. The consent question appears once,
   before the first start, and not again at the second start.
2. The status line walks through its states for a host (checking, connecting, room ready) and a
   guest (checking, connecting, waiting for the host, room ready), in German and in English.
3. Each injected failure shows its reason and the next click works without a restart of
   anything: consent withdrawn (`consent_missing`), directory unreachable (`directory_down`),
   EasyTier refused or blocked (`overlay_failed`), lobby closed between list and click
   (`lobby_gone`, at once), host launcher killed (`lobby_gone` after at most 20 s, the row then
   "not joinable"), a changed game file (`files_changed`), a game that cannot take the room
   (`game_not_bound`), a full lobby (`lobby_full`).
4. Launcher not running, or killed while the panel is open: the panel says so within 35 s and
   recovers by itself when a launcher writes the list again. A leftover `global-join-v1.txt`
   from a killed launcher does not block the first click of the next start.
5. Cancel and Back during "waiting for the host" free the seat; the game is not bound later.
6. The host's lobby appears in another player's list only after the host's game took the room,
   and disappears when the host leaves the lobby, when the game is closed, and within 45 s when
   the host's launcher is killed.
7. The public title shows game id, host and map; a typed title appears as typed.
8. After a lobby: Create or Join again in the same game process, twice in a row, as host and as
   guest (the adapter side of this is the re-bind checklist below). For Gold the second room's
   handoff carries the login and configuration ports of the first. When `unbind-room` answers
   `0`: the entry stays, the panel's Restart button restarts the game, the panel opens by itself on the main
   menu; a Gold guest gets the text to restart by hand.
9. A host that creates a lobby (Gold, Ubisoft History, Steam History) lands on the map and seat
   screen; Back shows the browser (Gold: with LOAD GAME) and does not jump back.
10. The older list inside History's session browser opens the same panel.
11. Launcher history (diagnostics) contains the codes of the injected failures.

## Second lobby without a restart (adapters and menu script, built 2026-12-16, not run in a game)

Owner decision, 2026-12-15: a game restart after a crossplay session must not be
necessary. Built on branch `claude/crossplay-rebind-6122b1`, merged into
`release/rc4.18-dev.13`; covered by native fixtures and Lua tests only. Nothing
below was observed in a running game.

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

### Launcher side (built, see "After a room" in the stage 2 design)

- Lobby id `0000000000000000000000000000003` in `global-join-v1.txt` ends the
  room (lobby service, directory report, overlay) and returns the session state
  to idle. The report is best effort (it needs a fresh directory snapshot), so
  the room also ends when the lobby service ends or the room pump of the game
  stopped while the game keeps running.
- Gold: `crossplay_lobby.GoldProcessService` keeps the login and configuration
  service the game logged in through for the whole game process, on its two
  ports, pumped also between rooms; every late-bound room gets a view of it and
  its handoff names the same ports. A service nobody logged in through (the
  first attempt ended before the login) is replaced, matching the adapter, which
  then removes its installation and binds afresh.
- A new `weplay-room-handoff.v2` is written only for a Create or Join request.
  Those come from the panel of a plain game (mode `solo`), so after the unbind;
  the panel of a game that stays bound sends only the restart request. A handoff
  the game did not take within 45 s is removed again.

### Lab checklist for the re-bind

For each edition, once as host and once as guest: bind, enter the lobby, leave
it, check `mode` = `solo` and WePlay Online in the menu, bind again, play a
match to matching checksums, leave, check `solo` again, then a stock LAN game
(History) or a single-player game (Gold). Also: back out of the browser without
a lobby; leave while the other side is still in the lobby; a saved-game room;
NEO on in the first match and off in the second. If `unbind-room` keeps
answering `0` at the main menu, read `room-diag` and whether the original
session object is still readable as a lobby (main+0x14, phase 1).

## No Windows prompt while the game runs (owner requirement, 2026-12-16)

Requirement: after the one administrator start of the launcher no Windows dialog appears any
more, neither user account control nor firewall nor anything else, at launcher start, "Start
S7", "Create lobby", "Join", LAN or a second lobby. Everything that needs rights or a rule is
done up front, under the rights the launcher already has. Found in the first dev.13 host run: a
"Windows Security" window five seconds into `connecting`.

### What Windows does (and what is not documented)

Microsoft's description ("Windows Firewall rules", Microsoft Learn): the prompt comes when
there is "no active application or administrator-defined allow rule" the first time a program
listens; the answer creates rules for that program path, usually one for TCP and one for UDP,
block rules after "Cancel"; they stay until deleted and a block rule wins over an allow rule.
Rules have to be there "before the application's first launch" and should be created for all
profiles. Not documented: whether a rule that is restricted to a port, a local address, an
adapter, a remote scope or a profile counts as "active" for a listener it does not exactly
describe. So the rules below are written so that the answer does not matter where that is
possible, and the rest is a lab question (last list).

### Every program that listens

| Program | Listens (beyond loopback) | Rule, and when it is made |
| --- | --- | --- |
| `<copy>\Runtime\easytier\easytier-core.exe` | TCP and UDP 11010 when a room's EasyTier worker starts it | `S7ET-<room>-core-TCP/UDP`, all profiles. Made by `internet-firewall <root> <key> prepare` before the core starts (was: after), removed with the room |
| launcher backend, `<App>\Package\Runtime\python\python.exe` | every edition: TCP 9113 on the overlay address while a crossplay lobby is hosted; a History start searches the LAN from sockets bound to the LAN address (`LanDiscovery`, in this process); the LAN lobby of the shared list (TCP 9113 on the LAN address, UDP 9114) is in the code but not switched on in dev.13 | standing rule `S7LAN-<copy>-3-TCP/UDP` (every profile, no port, local subnet), made with the copy's rules. For a room also `S7ET-<room>-listener-TCP` (overlay address, its /24, the adapter, port 9113). Both only when the file is byte for byte the copy's `python.exe` |
| `<copy>\Base\Bin\Settlers7R.exe`, `<copy>\Runtime\dotnet\dotnet.exe` (S7Patcher), `<copy>\Runtime\python\python.exe` (LAN hub) | on the LAN address from "Start S7" of a History copy | `S7LAN-<copy>-0..2-TCP/UDP`: every profile, no port, remote scope local subnet (was: private profile only) |
| Gold copy: `<copy>\Data\Base\_Dbg\Bin\Release\Settlers7R.exe` | not provable from the code. Everything the launcher gives the game is on loopback (login, configuration and peer services, the broker and the seat gateways bind 127.x), a Gold copy starts neither S7Patcher nor a LAN hub, and its network isolation admits loopback only. What sockets the game itself opens (the engine may bind its ports on every address) only a run shows | `S7LAN-<copy>-0-TCP/UDP`, same form, as a precaution: with the loopback-only isolation nothing reaches the game through it. Rules 1 and 2 are not made for a Gold copy |

The services of a Gold game that run in the launcher (login server, peer server, broker) bind
127.0.0.1 only; Windows does not ask about loopback listeners.

### The step before every start (`Desktop.ensure_network`)

Runs at the beginning of every `play`, before anything of the copy starts, for every edition.
It is on by default: the administrator start of the launcher is the one Windows question, and
with those rights the step needs no further one. Only a saved deselection switches it off:
`State/network-setup.json` with `weplay-network-setup-v2` and `prepare: false`, written from the
setup page, whose box now starts ticked and says that Windows asks during the game without it.
No record (everyone who comes through the updater), an unreadable one and the earlier form
(`…-v1`) all mean on: the v1 box started empty, so its `false` was never a decision.

The step makes the copy's standing rules when the copy has none (new path after an update) or an
older form (marker `LocalData/desktop-firewall.json`, `s7-private-firewall-v1..v3`; 3 is current),
and removes this project's own rules whose program file is gone (`firewall-sweep`: names
`S7LAN-…`/`S7ET-…`, the helper's rule group; the launcher rule `-3` goes when no other rule of
its copy has its program). Without administrator rights it does nothing, so it can never cause a
prompt itself. The rules are made by the app package's helper, so its capabilities decide. The
setup page and Settings, Network make the same rules (`Desktop.lan_rules`). The old copy's rules
are also removed when the copy itself is cleaned (`cleanup_instance`, every marker version).

What the rules open: the listed programs accept connections from the local subnet in every
network profile, also in a network Windows treats as public (before: private only; a player who
answered Windows' own prompt with "Allow" got a rule without any remote limit). "Local subnet"
includes the EasyTier network while a room is up. The checkbox text says what is opened. The
alternative, rules for public networks that admit nothing (no LAN play there, still no prompt),
is a small change in `LanRules` if the owner prefers it.

### Other Windows dialogs

- User account control: the launcher asks once at its start (dev.12). The firewall helper
  elevates itself only when it is not already elevated; the EasyTier worker is started with
  `runas`, which does not ask again under an elevated parent; the network isolation helper runs
  under the same rights. None of them is reached without the elevated launcher.
- EasyTier's network adapter (Wintun): the driver comes with `wintun.dll` and is installed when
  the first adapter is created. No dialog was seen in the lab run that showed the firewall
  window, but that PC had the driver already. A first installation on a PC that never had it,
  and Windows' "network found" question for the new adapter, are not covered by any evidence yet.
- The adapter's own messages (2026-12-19): a room that ends while the player sits in its lobby
  used to stop the game on a Windows message box. The adapter now only records the kind of end
  (`room-end`: `late`, `room` or `lobby`); the History and Gold lobby scripts show it as one line
  of text in the lobby and keep START and Ready disabled there. The adapter opens no Windows
  dialog of its own any more.

### What only the lab can show

1. A freshly updated copy (new path, no rules), default settings: zero windows at launcher
   start, "Start S7", "Create lobby", "Join", second lobby. This is the release condition.
2. The same on a network Windows treats as public, and on one it treats as private.
3. Whether the rules of the launcher's Python keep Windows silent for the lobby listener (TCP
   9113 on the overlay address) and for the LAN search of a History start. The standing rule has
   no port and no address; the room rule alone (overlay address, adapter, port) was the open
   question of the first run.
4. Whether the S7LAN rules (remote scope local subnet, no port) keep Windows silent for all
   three History programs, including the game's own UDP sockets.
5. A Gold copy: "Start S7" and "Create lobby" without a prompt for the Gold game, and without one
   for the launcher's Python. Whether the Gold game binds anything beyond loopback at all.
6. A PC that never ran EasyTier (Windows Sandbox): driver installation and "network found".
7. A block rule Windows made earlier for the launcher's `python.exe` (answer "Cancel"): it wins
   over the new allow rule, guests cannot reach port 9113. List the rules for that path first.
8. `firewall-sweep` after an update: the old copy's rules are gone, nothing else changed
   (`inspect-firewall`, and Windows' own rules "easytier-core", "Python", ".NET Host" untouched).
9. No `State/network-setup.json` at all (the updater case) and one with the earlier form and
   `prepare: false`: the rules are made at the first start. With `weplay-network-setup-v2` and
   `prepare: false`: none are made.

Helper: `Runtime/dotnet/WePlay.WindowsHelper.*` (`tools/windows/build_helpers.py`); capabilities
`internet_firewall` 3 and `network_rules` 3, which `build_package.py` expects. With an older
helper in the app package the step keeps that helper's behaviour (2: no launcher rule, no Gold
copy; below 2: private profile only); nothing fails because of the difference.

## Open points of rc4.18-dev.13

- Nothing of stage 2, the re-bind or the system DLL trust has run in a game. The lab chain test
  and the two checklists above come first; the adapters need the three-host acceptance.
- The adapters of the re-bind branch have to be built and pinned on this branch, then the
  catalog digest measured and approved by the owner (together with the On12 payload manifest
  digest of the system DLL trust).
- A room that dies under a player who still sits in its lobby shows the adapter's native notice
  to leave the lobby. It stays for now; the status line cannot reach a game that is inside a
  lobby page.
- A Gold guest whose game stays bound (`unbind-room` answered `0`) has no channel to the
  launcher and restarts by hand.
- A killed launcher or PC leaves its lobby listed for up to 45 s (directory constant).
- With a missing Internet permission the player has to quit the game to give it: the launcher's
  tabs are disabled while the game runs.
- The launcher self-test (`--self-test`) of this branch has not run; it needs a staged App.
- An On12 game dies on every secure-desktop switch (any UAC prompt); found in stage 1, a defect
  of the On12 path of its own. Fixed: with the reset payload a UAC prompt during a running On12
  game costs one device reset and the game goes on (lab 2026-12-17, stage b1eac0a).

### Lab state, 2026-12-17

Observed in the lab (elevated launcher, DXVK, Steam History host, stage b1eac0a):

- Launcher, "Start S7", panel, "Create lobby", map screen, lobby listed, Back to the main menu:
  no Windows dialog, umlauts fine, the lobby is gone from the list after the leave.
- Second "Create lobby" in the same game: the launcher prepared the room, the game never took
  the handoff, and after 45 s the panel said the game did not take the room. Cause: the room
  kernel of the main menu stayed after the leave (returning to the main menu does not rebuild the
  menu state when the player is already there), so nothing asked for the next room. A hand-issued
  `bind-room` bound it at once: the adapter is fine. Fix: the room kernel drops itself after the
  leave and the next tick builds the plain kernel (`mixed_main.lua`, `mixed_room_menu.lua`, branch
  `claude/crossplay-rebind-kernel`). It changes the three Interface.bba archives, so the catalog
  digest became `2f5a9d8e…` (with the raw read of the kept map originals), approved by the owner
  on 2026-12-17 (dcb6425); see the lab state of 2026-12-18.
- The panel status line in both languages was cut off; it now follows the launcher language, or
  Windows' when none is chosen (`online_session.language`).
- The in-game list of a launcher on a slow disk came about a minute late: after the game start
  the package manifest and the catalog were checked again, and by then the operation's package
  proof had expired, so the whole package was hashed again. Both start paths now take them once
  before the start.
- A guest game in the Windows Sandbox dies about 90 s after the start (no Direct3D 9 in the
  Sandbox). Its launcher still joins (see 2026-12-18); a played match needs a machine that renders S7.
- Unelevated runs show one UAC prompt per Internet start (the EasyTier child). An elevated
  launcher shows none. Each lab run therefore needs the owner's one UAC click.
- Minor: while the game reports a failed room, the launcher's status line still says the room is
  being checked (`phase_internet_connected`). Fixed in e2e18a9 (the launcher keeps "the game is
  running").

### Lab state, 2026-12-18

Chain lab `dev13g-732f000-6`, stage 732f000, elevated launcher (one UAC click before the run, no
Windows prompt after it), Ubisoft History host, Steam History guest in the Windows Sandbox: PASS
with DXVK and with On12. Each run, in one game process: Create lobby, map screen, listed, Back,
row gone, an injected failure shown in the panel, a second Create lobby, bound, map screen,
listed; the guest's launcher joins from the request file, takes the seat (roster host + guest),
the row shows two players, the host's START closes the room and hands the guest its room, both
leave, the lobby is gone from the directory. Not run (Sandbox): the guest game taking the room and
a played match.

Found and fixed on the way:
- Players with the native or async renderer could not join or create any Internet lobby: a
  running game swaps or removes its game-local `d3d9.dll`, and the copy check while the game runs
  said `crossplay_content_changed`. The check now admits exactly that renderer state from the
  launch journal, like On12 (732f000). The catalog is unchanged.
- An outage of the public EasyTier relay (`internet_relay_unavailable`) showed in the panel as
  `overlay_failed`, without a Windows dialog; the next run passed again.
