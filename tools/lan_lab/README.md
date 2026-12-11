# LAN lobby lab (two LAN participants on one PC)

Lab tooling for the shared lobby list over the LAN (docs/OPEN-ROOMS-PLAN.md). Nothing here ships in the product.

- `lan_extra_address.ps1` (elevated, UAC): adds one extra IPv4 address in the main address's /24 to the default-route
  adapter (non-persistent `ActiveStore`), records it in a state file you keep outside the repository, and removes exactly that
  address again, verifying it is gone and the main address is intact.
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

1. Elevated: `powershell -File lan_extra_address.ps1 -Action Add -StateFile <lab>\extra.json` (prints the extra address X;
   main address M is the adapter's own).
2. Start game copy A plain (as the lab scripts do for the late-bind lab) and `lan_participant.py --address M --consent
   late-join:yes:lan --name LabHost ...` with A's pid, root and the staged `App\Package`.
3. Start game copy B plain and `lan_participant.py --address X --consent late-join:yes --name LabGuest ...`.
4. Drive both menus through the Lua bridge by widget ids (as `lab/gold_late_open.py --drive/--create` does): A opens
   WePlay Online and presses Create lobby; B opens WePlay Online, waits for the row (title prefixed `[LAN]`), selects it,
   Join, confirms.
5. Observe: B's list shows the LAN row and the label; both reach the lobby; START; same world turns on both; `<name>.jsonl`
   events show `late_join_bound` for both and no `warning`.
6. Teardown: stop only the processes started for the run (path and hash checked), then
   `powershell -File lan_extra_address.ps1 -Action Remove -StateFile <lab>\extra.json` (elevated) and confirm it reports the
   address gone.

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
