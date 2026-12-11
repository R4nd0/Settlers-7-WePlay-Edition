# One lab window for the shared lobby (dev.8 candidate)

Order: stage first (no owner input), then the runs with the owner's mouse and keyboard still. Times are estimates from earlier
lab runs, not measurements of these runs. Nothing here has been started.

Facts that shape the plan
- Three game copies exist per stage: Gold, Ubisoft History, Steam History. A 4-player map with full occupation needs four
  humans, so it needs a fourth copy (a second Steam copy, about 15 minutes extra to install); without it the 4-player map is
  only checked with three humans on a four-seat room, which cannot start (seats must all be taken). That run is optional (L4).
- Two LAN participants on one PC need the extra address (`lan_extra_address.ps1`). Map behaviour does not depend on the network,
  so the non-Monhaim map runs use the LAN transport and cover (a) and (b) together.
- Tools still to write before the window, without owner input: `tools/lan_lab/lan_run.py` (starts the copies plain, runs
  `lan_participant.py` for each, drives the menus through the Lua bridge by widget ids as `lab/gold_late_open.py --drive` does,
  records turns and checksums, stops only its own processes after path and hash checks). Command lines below assume it.

## 0. Stage (no input needed, about 30 min)

1. Stage the merged tree (measure + install into three fresh lab copies from the original sources):
   `python -B G:/Claude/Projects/Weplay/shared-lobby/measure.py` (done: digest `993754da5d05046364c2c9c888f7a2c99510f3c1771aa035e7c11ae27158c3ba`),
   then `python -B tools/lan_lab/lan_run.py --prepare --stage work/digest-measure/App --out G:/Claude/Projects/Weplay/shared-lobby/lab`
   (installs Gold, Ubisoft and Steam copies; lab-only override of `APPROVED_DIGESTS` inside the run, nothing committed).
2. Install each copy's installed package into the copy and verify (the `ai_pack_source_changed` trap): part of `--prepare`.
3. Network policy per copy (the per-copy Windows network scope, as the earlier lab `isolate`): **UAC 1** (one elevated
   PowerShell for the three copies, `mixed-policy.ps1`).

## 1. LAN runs on non-Monhaim maps (covers a and b)

Each run: both games start plain (1-2 min), host Create lobby -> map -> Create lobby, LAN row with `[LAN]` on the guest list,
Join, all seats in, START, 60 s in the world, turns and checksums compared, exit.

| Run | Host | Guests | Map (players) | Time |
| --- | --- | --- | --- | --- |
| L1 | Steam | Ubisoft | Boiling Point (2) | 10 min |
| L2 | Ubisoft | Gold, Steam | Amber Coast (3) | 13 min |
| L3 | Gold | Steam | Battle of Tanholm (2) | 10 min |
| L4 (optional, needs 4th copy) | Steam | Ubisoft, Gold, 2nd Steam | Glacier Vale (4) | 15 min |

Command per run: `python -B tools/lan_lab/lan_run.py --case L1 --lab G:/Claude/Projects/Weplay/shared-lobby/lab --repo <worktree>`
(the host participant runs on the main address, the guests on the extra address).
Extra address: **UAC 2** before L1 `powershell -NoProfile -File tools/lan_lab/lan_extra_address.ps1 -Action Add -StateFile G:/Claude/Projects/Weplay/shared-lobby/extra.json`;
**UAC 3** after the last run `... -Action Remove -StateFile (same file)` (verifies the address is gone).
Possible **UAC 4-6**: the LAN firewall rule per copy (`Configure-LAN-Firewall.ps1 -Bundle <copy>`), only if the first run shows
the guest cannot reach TCP 9113 / UDP 9114 on the PC's own addresses (not known beforehand).

## 2. One public (kind=public) lobby with a chosen map (about 10 min)

P1: Gold hosts Boiling Point (2) over the loopback directory stand-in used in the earlier acceptance (`lobby_bridge.py`
pattern), Steam joins from the public row `[Public]`. Shows that kind and map choice work for public games too.
Command: `python -B tools/lan_lab/lan_run.py --case P1 ...`. No UAC beyond the network policy in step 0 (EasyTier is not
used; the lab stands in for the directory and overlay, as in the loopback acceptance).

## 3. Start from the new launcher (about 12 min)

C1-C3: for each edition the new launcher's `play` operation starts the copy, then the in-game menu is opened to
"WePlay Online" and shows the shared list (both kinds). Driven through the backend `play` request (as the self-test path
does) and the Lua bridge, not through the launcher window. Command:
`python -B tools/lan_lab/lan_run.py --case C --editions gold ubisoft steam ...` (about 4 min per edition).

## Totals

Stage 30 min (no input), then with quiet mouse and keyboard: L1 10 + L2 13 + L3 10 + P1 10 + C 12 = 55 min, plus L4 15 min if the
4th copy exists (70 min). Plus about 5 min of UAC handling and teardown. Owner window: 60-75 minutes after the stage.
UAC clicks: 3 sure (policy, address add, address remove), up to 3 more for LAN firewall rules.

## Fallbacks and what the lab cannot show

If a non-Monhaim map fails to start or desyncs in a real game, only Monhaim stays offered and the limit is written into the
release notes, not hidden. The lab cannot show the Windows firewall on a second machine, adapter enumeration through the Windows
helper (the lab fixes the interface) or the launcher window in use.
