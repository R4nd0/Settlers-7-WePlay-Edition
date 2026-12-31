# Releasing the WePlay AIs

State: the five AIs ship since rc4.16. This page keeps the design of the
install-time pack and the acceptance of December 2026. Revisions and digests
below are from that time; the current ones are in
`tools/ai-modding/ai-pack-pins.json` and in the strategy modules.

The owner wants Kingfredo, Queen Marry X, Highpriest Fab, Lord George II and
Lady Ute in a release and in multiplayer games. Owner decisions (December 4):

- The AIs reach a release only once crossplay with AI players is stable in
  all three editions (Gold, Ubisoft History, Steam History), each as host.
  The native Gold↔History desync with AI (turn 1,278, see
  [arithmetic differences](network/DESYNC-AND-CRASHES.md#arithmetic-gold-computes-differently))
  blocked it and is cured.
- The archives are written by WePlay's own BBA writer, not S7Packer.
- The work reaches `develop` through a pull request.

## Building blocks

| Block | State |
| --- | --- |
| Strategies (XML only, identical on every client) | Kingfredo revision 22 (conqueror), Queen Marry X 13, Highpriest Fab 15, Lord George II 14, Lady Ute 14 ([play styles and fixed layouts](ai/WEPLAY-AIS.md#play-styles-and-fixed-layouts)) |
| Own BBA writer (`bba.Archive.add`) | done; lab match 77 loaded its archive |
| AI pack (`tools/ai-modding/ai_pack.py`) | done: deterministic, same pack digest `a7d7243c…` in Gold, Ubisoft History and Steam History |
| History installer step | done: last archive step of `install.prepare`, pinned input and output |
| Gold installer step | done: last step of the Gold preparation, installed-copy and graphics checks accept the pinned archives |
| Release staging | done: `build_rc2.enable_weplay_ais`, `gold_support.bundle(weplay_ais=True)`, skill option `stage_release.py --weplay-ais` |
| Room check | the crossplay content catalog (every game file per edition) carries the archives with the pack; digest `47599391…` approved in `crossplay_content.APPROVED_DIGESTS` |
| Crossplay with the new AIs (T5) | Gold host and Ubisoft History host passed (fresh + save + reload); Steam History host not run, the owner released without it (December 4) |
| Lab-only parts (town sector focus, native surplus plan) | not part of the release; the stale entity guard is in the Gold adapter since 2026-12-30 |

Verified on this PC with the rc4.16-dev.3 stage plus the pack (catalog
approved only inside the test process):

- `install.prepare` from Ubisoft History wrote `Interface.bba` `ac09e746…`
  and `shr.bba` `d9b1677e…`, the pinned outputs (the full patch chain ran,
  including the board recovery step).
- The Gold installer from the Gold installation wrote `Interface.bba`
  `04f77f43…` and `Shr.bba` `e5a1859e…` and passed `verify_root`.
- The package checks (`install.package_manifest`,
  `gold_support.verify_package`) pass; the release suites for installer,
  Gold, platform, crossplay content and updates pass.

Pins: `tools/ai-modding/ai-pack-pins.json` maps each edition's release
archives (rc4.16-dev.2/3: Gold `6188cf2a…`/`01278322…`, History
`953f182f…`/`7db37a0b…`) to the archives with the pack. A release whose
base archives change needs new pins (recompute with `ai_pack.build` on a
copy prepared by that release).

The victory point tuning (December 6) changed the strategies, so the pack
digest is now `a7d7243c…` and the Shr outputs are Gold `bd7c459d…` and
History `06349e1c…` (inputs `01278322…` and `7db37a0b…` unchanged; the
Interface outputs do not depend on the strategies and stay as pinned). The
installer step test passed on a Gold lab copy and the build test on a
History copy. The crossplay content catalog carries the Shr outputs, so a
release with these strategies needs a newly approved catalog digest after the
three-edition acceptance, as for `47599391…`; the existing approvals do not
cover it.

The second tuning round (December 6, owner settings, see [WEPLAY-AIS.md](ai/WEPLAY-AIS.md))
changed the strategies again: pack digest `da246547…`, Shr outputs Gold
`0b0a6b51…` and History `8750cd8a…` (same inputs). The installer step test
passed on the Gold source archives; the History output was computed from the
pinned History input. The catalog approval note above applies to these
digests.

The evening round (December 6) changed the strategies and the lobby
description indices: pack `e53e1c35…`; Shr outputs Gold `828830d6…`, History
`e1027491…`; Interface outputs Gold `362da8c9…` and History `125d5f43…` (input
`953f182f…`). The History board-recovery input `70603ce2…` still maps to the
old output `9db4c8f2…`: its source archive `7d3c9264…` is not on the lab PC, so
that pin needs a History install with this release before it can ship. The
installer step test passed on the Gold source archives.

The growing stock targets (December 6, night) changed the strategies only:
pack `b90563f0…`; Shr outputs Gold `4f513474…`, History `21d78adc…` (same
inputs); Interface outputs unchanged. The History board-recovery pin is now
recomputed too: the rc4.17 installer prepared an original History copy (Interface
`766ae21e…`, restored from a prepared copy's RepairSource) and yielded the
board-recovery archive `70603ce2…` and its old output `9db4c8f2…` (matches the
pin, so the chain is right); the current pack turns `70603ce2…` into
`03807452…`.

## T5 results (December 4)

Three isolated copies on this PC (Gold, Ubisoft History, Steam History) with
the rc4.16-dev.3 stage plus the AI pack, 3 human clients and 1 WePlay AI,
DXVK, normal speed, windowed:

| Host | AI | Fresh: common turns / CRC mismatches | Reload: common turns / CRC mismatches | Exits |
| --- | --- | --- | --- | --- |
| Gold | Lady Ute | 2,432 / 0 | 1,622 / 0 | 0, 0, 0 both rounds |
| Ubisoft History | Lord George II | 1,387 / 0 | 940 / 0 | 0, 0, 0 both rounds |
| Steam History | — | not run | not run | — |

The AI appears with name and portrait in the host's chooser and in game (4
player portraits). In a reload lobby the guests appear on the host only after
they click Ready, and a guest shows the AI slot as open until the start; the
loaded game still ran with the AI and equal checksums. The owner stopped the
acceptance after these two hosts and released the AIs (December 4); the Steam
History host round remains unverified.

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
   hashes match, uninstall and repair restore the originals (installer step
   verified in-process; the real Setup.exe upgrade is release test T4).
2. Solo skirmish in each edition: all five AIs selectable with portrait and
   castle, a full match each.
3. Same-edition multiplayer with AI players in each edition, host and guest.
4. Three-edition crossplay with AI players, each edition as host, several
   minutes with equal checksums.
5. Save and resume a multiplayer game with AI players.

## Play styles and fixed layouts (December 31, 2026)

Pack digest `c22ed7a3…`, the same from the Gold and the History input. Shr outputs of the AI pack alone: Gold `6482f821…` (from
`01278322…`), History `eb9893a0…` (from `7db37a0b…`). They are not the archives of a release: `ai_pack.apply` runs the step for eight players
afterwards, and `ai-pack-pins.json` pins the archives after that step. Because shared goals change, the pack now also replaces 30 original members.
Copies with an older pack cannot share a room with this one; the catalog digest has to be computed again.
