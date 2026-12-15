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

| State | Meaning | Panel |
| --- | --- | --- |
| `idle` | nothing in progress | list, Create and Join enabled |
| `consent` | checking the remembered permission and the player name | busy |
| `verifying` | checking the game files against the crossplay catalog | busy |
| `connecting` | directory grant and EasyTier connection | busy |
| `waiting` | guest holds a seat, the host has not closed the room yet | busy, Cancel |
| `binding` | room handed to the game, waiting until the game takes it | busy |
| `in_lobby` | the game is bound to the room | panel closes by itself |
| `closed` | the bound lobby or match ended | restart offer |
| `restarting` | the launcher restarts the game for a new lobby | game exits |
| `failed` | the attempt ended; the reason says why | reason text, buttons enabled |

`failed` behaves like `idle` for the next click. After the game was bound once, the state can only
be `in_lobby`, `closed` or `restarting` (late binding is one-shot per process).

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
| `game_not_bound` | the game did not take the room within 45 s |
| `internal` | anything else, including unexpected exceptions |

The original error code goes to the launcher history as an `online_session` event (`state`,
`reason`, `detail`). The panel only gets the reason.

### Status line in the snapshot

`LocalData/global-games-v1.txt` keeps its header. One line follows it, before the lobby rows:

```
weplay-games-ui-v1|<nonce 32 hex>|<sequence>
#s|<state>|<reason or ->|<flags or ->
<lobby rows>
```

- Lines that start with `#` are not lobby rows. Both panels of this package skip every `#` line
  they do not know, so later additions do not break them.
- Flags are single letters: `d` or `e` is the launcher language (German, English); `a` asks the
  panel to open by itself on the main menu (after a restart, cleared with the first request or
  after 90 s).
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

### Requests

The request file stays `global-join-v1.txt` with `<nonce>:<id>`, written by the adapter with
CREATE_NEW. Reserved ids, all through the existing console commands:

| Id | Request |
| --- | --- |
| 32 zeros | create a lobby |
| 31 zeros and `1` | restart the game for a new lobby |
| 31 zeros and `2` | cancel the attempt in progress |
| anything else | join the listed lobby with this id |

The running bridge always consumes the file: a valid request of its own nonce is acted on (or
ignored while busy, the status line answers); a wrong nonce, a wrong size (older than one second,
so a write in progress is not cut off) or a leftover of an earlier run is deleted. A bridge that
was closed only takes requests with its own nonce, so it cannot delete its successor's. The same
holds for `room-lock-v1.txt`, and a leftover `weplay-room-handoff.v2` is removed when a game
starts and when an attempt ends before the game took it.

### Restart for the next lobby

The adapter refuses `directory-join` in a process that was bound (`launch->mixed`). What is left
without an adapter change:

- History (Ubisoft and Steam), host or guest: the older console command
  `weplay-directory-join-v1` has no such gate. The restart request uses it with the id above.
- Gold host: `room-lock:<nonce>:2:<hex of "weplay:restart">` (file `room-lock-v1.txt`).
- Gold guest: no channel to the launcher. The panel says so and the player restarts with the
  launcher's start button. Closing this gap needs the adapter (stage 3).

The launcher answers with `restarting`; only then the panel calls the game's normal exit. The
backend leaves `State/weplay-online-restart.json` (a time stamp), returns `weplay_restart` in the
play result, and the launcher UI runs the same start again. The next bridge finds the marker
(valid for 120 s), deletes it and sets the `a` flag, so the panel opens on the main menu.

### Consent record

`State/weplay-online-v1.json`, written by the launcher UI, read by the backend at every click:

```
{"format":"weplay-online-settings-v1","easytier_consent":1,"consent_asked":1,"lobby_title":""}
```

`easytier_consent` is the version of the consent text the player accepted (0: none);
`consent_asked` is the last version the start dialog was shown for, so a decline is asked once
per text version and not at every start. The current version is `CONSENT_VERSION` in
`online_session.py` and `InternetConsentVersion` in `MainForm.InternetConsent.cs`; a test keeps
them equal. A changed text raises both. The launcher asks before S7 starts (two sentences, the
long text behind "Details"); Settings, Network has the checkbox to give or withdraw it. With a
missing consent an in-game click fails at once with `consent_missing`; no dialog opens on top of
the game.

### Lobby list

- A hosted lobby is reported to the directory only after the host's game took the room. Until
  then the report carries no game. It is withdrawn when the attempt fails, the room closes or the
  game process ends (the reporter sends its DELETE).
- A killed launcher or PC cannot withdraw: the directory drops the host 35 s after its last
  refresh (worker constant, refresh every 10 s from the client). With the 10 s list refresh a
  dead lobby is gone from other players' lists after at most 45 s. Shortening this needs the
  worker.
- A join first checks the list the panel shows (not listed: `lobby_gone` at once), then the
  directory's own list, and waits at most 20 s for the host's grant instead of the 45 s ticket
  time. A lobby whose host did not answer is shown as "not joinable" for 60 s.
- Default title: `WePlay Lobby` and four characters of the listing id. The player name is not
  published. `lobby_title` in the consent record is used instead when the player typed one in the
  launcher (same rules as before: 48 printable characters, no contact markers).

### Texts

The game's scripts expose no language setting that this project has verified, so the panel takes
the launcher's language from the flags. Before the first snapshot (launcher not running) it shows
short lines in both languages.
