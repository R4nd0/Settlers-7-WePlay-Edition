# Lab network helper

Crossplay runs start S7 like a player, and WePlay's network rule (private peers
only) needs administrator rights each time. For runs without a Windows prompt
the owner sets up one scheduled task, once. The rule itself stays as it is.

- `native/lab_network_gate.cpp`: the gate. It accepts `serve-lan` and `install`
  for the three pinned game files, only as a copy below the lab folders given at
  build time, and starts the released, pinned `weplay_network_policy.exe`.
- `native/lab_network_gate_build.ps1`: builds it into `work/` with `setup.ps1`.
- `setup.ps1`: copies both programs to `%ProgramFiles%\WePlayLab` (writable for
  administrators only), checks their hashes there and registers the task
  "WePlay Testlabor Netzwerk" without a schedule. `-Entfernen` undoes all of it.
- `client.py`: replaces `network_elevation.start` in a lab process.

What it changes on the PC: any program of the owner's account can start the task
without a prompt. It then gets this one rule for our test copies, nothing else.
Lab only: no release contains any of these files.
