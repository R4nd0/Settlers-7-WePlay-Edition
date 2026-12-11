# LAN lobby lab (two LAN participants on one PC)

Lab tooling for the shared lobby list over the LAN (docs/OPEN-ROOMS-PLAN.md). Nothing here ships in the product.

- `lan_loopback.py`: runs several LAN participants on one PC over loopback addresses (127.0.0.2, .3, ...), unicast
  announcements to each participant's own listen port, and a lab-only switch that lets the two address checks of the LAN
  transport accept them. **The lab never adds an address to a real adapter.** (The former `lan_extra_address.ps1` did, with
  `New-NetIPAddress`; on a DHCP adapter that switches DHCP off, the main address disappears and the adapter keeps only an
  APIPA address with no default route. It cut the owner's WLAN once and was removed: never add static addresses on a DHCP adapter.)
- `lan_participant.py`: the launcher side of one participant next to a plain game: directory bridge + LAN listener +
  `LateJoin`/`Steps`, bound to one explicit address, consent answered by the script. Lab-only differences are listed in its
  docstring (explicit interface, digest not required to be approved). Run it with `python -I -B` and a package staged from the
  tree under test (an unrelated package fails the inventory check; `-B` keeps `__pycache__` out of the package).

## Run plan (one observed run; owner keeps mouse and keyboard still)

Participants: A = host (creates the LAN lobby from inside its running plain game), B = guest (joins it from the shared list).
Run the pair three times so every edition is host once and guest once where it matters: (Steam host, Ubisoft guest),
(Ubisoft host, Gold guest), (Gold host, Steam guest). Each run about 8-10 minutes: both games start plain to the main menu
(about 1-2 min), the host opens Play -> WePlay Online -> Create lobby, the guest sees the row with the `[LAN]` label and joins,
READY/START, the match runs 60 s in the world, both exit, the address is removed.

1. (No address step: the participants use 127.0.0.2, .3, ... in loopback mode.)
2. Start game copy A plain (as the lab scripts do for the late-bind lab) and `lan_participant.py --address M --consent
   late-join:yes:lan --name LabHost ...` with A's pid, root and the staged `App\Package`.
3. Start game copy B plain and `lan_participant.py --address X --consent late-join:yes --name LabGuest ...`.
4. Drive both menus through the Lua bridge by widget ids (as `lab/gold_late_open.py --drive/--create` does): A opens
   WePlay Online and presses Create lobby; B opens WePlay Online, waits for the row (title prefixed `[LAN]`), selects it,
   Join, confirms.
5. Observe: B's list shows the LAN row and the label; both reach the lobby; START; same world turns on both; `<name>.jsonl`
   events show `late_join_bound` for both and no `warning`.
6. Teardown: stop only the processes started for the run (path and hash checked), then
   (nothing to undo on the network)

Not covered by this lab: Windows firewall behaviour on the Private profile (the PC's own two addresses never cross the
firewall as remote traffic), real adapter enumeration through the Windows helper, a second physical machine.

## Rule: never full screen (owner rule, applies to every lab run)

Games are started in a window only (1024x768, as the acceptance scripts do), never full screen, also when they start through
`play` or `launch_local.run`. `lan_run.py` calls `force_windowed(copy)` before every start: it rewrites only the `Options.ini` of
that lab copy under `<lab>/copies` (`FullScreen = 0`, `ScreenWidth = 1024`, `ScreenHeight = 768`; Gold keeps `FullScreen` in
`[Quality]` and gets the size from the `-width/-height` launch arguments) and refuses any path outside the lab copies. Settings of
the owner's installation or of an original copy are never touched. `graphics-choice.json` stays at its default (no display
selection), so the launcher start does not pick a monitor mode of its own. The earlier probe runs H1 started the Steam copy
full screen because its `Options.ini` said so (`FullScreen = 1`, 2560x1440); that is why the rule exists.

## Rule: never touch the network configuration

No lab step adds, changes or removes an address, DHCP setting, route or DNS setting of a real adapter. LAN cases run over loopback
addresses (`lan_loopback.py`); a run that needs a real second address uses a second machine or a Windows Sandbox guest with its own
adapter, not the owner's adapter.

## Options.ini of release instances

When `lan_run.py` runs against installed release instances (`--copies-from`), `force_windowed` still only rewrites `Options.ini`
(`FullScreen = 0`, `ScreenWidth = 1024`, `ScreenHeight = 768`). Before the first change it saves the original under
`<lab>/options-backup/<member>-<hash of the path>.ini` (once per file) and every change appends a line to `<lab>/options-changes.jsonl`
(path, sha256 before and after, the three display lines before and after). To undo, copy the backup over the file.
