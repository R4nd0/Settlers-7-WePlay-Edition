# Releasing the WePlay AIs

The owner wants Kingfredo, Queen Marry X, Highpriest Fab, Lord George II and
Lady Ute in a release and in multiplayer games. Owner decisions (December 4):

- The AIs reach a release only once crossplay with AI players is stable in
  all three editions (Gold, Ubisoft History, Steam History), each as host.
  The native Gold↔History desync with AI (turn 1,278, see
  [GOLD-HISTORY-AI-PREPARATION.md](GOLD-HISTORY-AI-PREPARATION.md)) blocks it.
- The archives are written by WePlay's own BBA writer, not S7Packer.
- The work reaches `develop` through a pull request.

## Building blocks

| Block | State |
| --- | --- |
| Strategies (XML only, identical on every client) | Kingfredo revision 13 (conqueror), Queen Marry X 4, Highpriest Fab 5, Lord George II 5, Lady Ute 5 |
| Own BBA writer (`bba.Archive.add`) | done; lab match 77 loaded its archive |
| Install-time AI pack for each edition | open |
| Room check that every client has the same AI pack | open |
| Crossplay desync with AI players | open, blocker |
| Lab-only parts (town sector focus, native surplus plan, stale entity guard) | not part of the release |

## Install-time AI pack (design)

The archives contain data derived from the player's own game files, so the
installer builds them on the player's machine, like the existing release
patches:

- A package manifest flag (for example `weplay_ais`) runs a pure module after
  the existing `Interface.bba` patches. It appends the AI name profiles and
  portrait lookups to `Script/profiles/ainames.lua` and
  `Script/local/ui/iconFactory.lua` with `Archive.replace`. The release
  patches (offline UI, join menu, mixed rooms, Midsummer) do not touch these
  two files.
- The same module adds the strategy folders under `Config/AI/` and the five
  portrait textures to `shr.bba` with `Archive.add`, as the Midsummer profile
  already rebuilds `shr.bba` at install time.
- Both results are deterministic (canonical gzip, fixed entry order), so the
  release pins their hashes per edition exactly like `patched_archive_sha256`.
- Gold uses `Data/Base/BBA`, the History editions `Base/BBA`; the Gold
  installer path needs the same step.
- The strategy builder reads only original XML from `shr.bba`; the portraits
  ship in the package (`assets/modding/*_portrait.png`).

## Multiplayer

Every client runs every AI, so all clients need identical strategy files and
the same AI profile identifiers (profiles are created in a fixed order after
the original ones). A room must refuse to start an AI game when clients carry
different AI pack revisions; the pack's digest belongs in the room's content
contract. The new AIs appear in the multiplayer opponent chooser through the
existing visible-profile catalog (`native/ai_catalog_unlock.h`), which needs a
check with the added profiles in all three editions.

## Test list before a release (to show the owner)

1. Install on Gold, Ubisoft History and Steam History: archives built, pinned
   hashes match, uninstall and repair restore the originals.
2. Solo skirmish in each edition: all five AIs selectable with portrait and
   castle, a full match each.
3. Same-edition multiplayer with AI players in each edition, host and guest.
4. Three-edition crossplay with AI players, each edition as host, several
   minutes with equal checksums (blocked by the desync).
5. Save and resume a multiplayer game with AI players.
