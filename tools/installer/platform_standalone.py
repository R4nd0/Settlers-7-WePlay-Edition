"""Fingerprint-bound, platform-independent Windows runtime and portable profile."""
import errno
import json
from pathlib import Path
import re
import shutil
import subprocess
import os

import compatibility as content

FORMAT = 'weplay-platform-independent-v1'
RECORD = 'Launcher/platform-standalone.json'
TOOLS = ('platform_standalone.py', 'isolated_process.py', 'standalone_entry.py','network_elevation.py','network_peer_policy.py',
         'game_language.py', 'crossplay_session.py', 'crossplay_content.py', 'crossplay_broker.py', 'crossplay_runtime.py',
         'crossplay_room.py', 'crossplay_room_broker.py',
         'crossplay_invitation.py', 'crossplay_host.py', 'crossplay_network.py', 'history_session.py', 'internet_room.py', 'lobby_directory.py')
GOLD_SERVICE_TOOLS = ('gold_session.py', 'login_server.py', 'account_config.py', 'account_profile.py',
                      'local_gatherings.py', 'gathering_codec.py', 'nat_traversal.py', 'easytier_gateway.py')
HISTORY = '3e400b5d108ec99ca05105fb7d9149e2a4978435691ba2d9143fc68078f55aac'
HISTORY_RC405 = '847378000abeabd83b1d7a459db19e54b734c84b5694a9b3b797704ef4225017'
LOD_HISTORY = '1fbe68497696309900ee6306eb2cfd6cb0cbaf036b9a30ec322f7efb4e749ace'
HISTORY_RC409 = '6fd41b706088112672d7a8c196f20ddbf45945ec25a4c0acf26d133c692b3be9'
HISTORY_LOD400 = '58937e7c61ab38045352908cb857ce9d76acb3d2031881f8130c6312276cd02e'
HISTORY_MIXED_START = 'd38efad35f70d428b5222ec730c804a74b85bfeb86d89abe8acc0833e0c3958e'
HISTORY_LOBBY_WAIT = '9244e63330b0085741982ab9982433870d531ba5956f29b04fafaf33e93cca93'
HISTORY_SAVED_REPLAY = '6a1db3636d381a4bde34f6edc573571ff77b544cd6a8c5f3a4a54016e1e4402a'
# Per-frame network pump while the offline platform skips the native update (a19dbb6).
HISTORY_FRAME_PUMP = '5fd5aeb3aa96ce14e1f2b581a2a5ed251dc5127218b2b0d0fbeb3120c137b8ed'
# Shadow caster depth bias of two D16 steps (cf9c984), on top of HISTORY_FRAME_PUMP.
HISTORY_SHADOW_BIAS = '0fb593c92b29a716dd4251772d433bed3b722127cbb75965f3e785a334a12e66'
# Mixed rooms accept an AI picked after the guests are Ready (PR #1, 72648d2).
HISTORY_ROOM_AI = 'd3aac6dab469cd0cdfff489bf647e3cdffbba5f74f9d6d63a79ab2cb7b3b96ed'
# Shadow caster depth bias of four D16 steps (7908b9b), on top of HISTORY_ROOM_AI (rc4.17-dev.1).
HISTORY_SHADOW_BIAS4 = '8b6716a0710d68c467c64c972e86bf64650277901f4e33596e508016688481fe'
# Mixed rooms admit a PC without IPv6 and report stage-15 reasons (3a50881).
HISTORY_ROOM_IPV4 = '092348f0e5ba7d9f1861b17a354f2a6c5077d4ef3eddbadcfdbe1738ad9396a2'
# Crossplay lobby rooms: closed-seat roster commit, NEO staged on the map screen (1c97fc5).
HISTORY_LOBBY_ROOM = '45c7db6102e4d968e2c873232244ba76ced1037260c06722d4de319b60dad63e'
# History adapters that carry bind-room (late room binding, docs/OPEN-ROOMS-PLAN.md), built from the
# source of the commit that added this pin with build.ps1 -PlatformIndependent -MaximumPhysicalCores 4
# -CrossplayRoom -GameDirectory -NeoLogistics (reproducible: two builds gave the same hash).
HISTORY_LATE_BIND = 'f2becfcf83917bc7d2f462ba20a2f74c9935eac87307494803e36c4dea8a3e42'
# Room setup accepts 2 to 4 players (was a hard 4), read-only room-diag markers; clean git-archive build of the commit that added this pin
# with build.ps1 -PlatformIndependent -MaximumPhysicalCores 4 -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash).
HISTORY_ROOM_MAPS = '1b6feaa83063a3cd3cf257e75512c1ec1d5f73833214c7d060ae2408807b6c76'
# Room lock and rooms without a map (docs/OPEN-ROOMS-PLAN.md); clean git-archive build of
# 646d1d7 at G:/Claude/Projects/Weplay/adapter-build-roomlock6/src with build.ps1 -PlatformIndependent -MaximumPhysicalCores 4
# -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash). Lab: Steam and Ubisoft hosts, 2 humans of 3/4 seats, both clients in the map, relayed frames rising.
HISTORY_ROOM_LOCK = '8befaa790bef08dd4ad458d8210dd93d581eb550d9ad24ebde26685a909314fb'
# Leaving a late-bound room and binding the next one in the same process (unbind-room, room-departed;
# docs/CROSSPLAY-USABILITY-PLAN.md); clean git-archive build of 2c00f1d at G:/Claude/Projects/Weplay/adapter-build-dev13/src
# with build.ps1 -PlatformIndependent -MaximumPhysicalCores 4 -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash).
# Native fixtures only; not run in a game when pinned. Pinned with the owner's approval of 2026-12-16.
HISTORY_REBIND = '5919e3945ad6385f4574eba07040307f0143fa60f92e1f27df51de539b45cc4b'
# Leaving a saved-game room no longer ends a Gold guest of a History host: the room hooks are released in an order
# that keeps every code fingerprint over original bytes, and unbind-room refuses instead of stopping the game
# (native/crossplay_room_hooks.h); clean git-archive build of 8d585a1 at
# G:/Claude/Projects/Weplay/adapter-build-dev13b/src with build.ps1 -PlatformIndependent -MaximumPhysicalCores 4
# -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash). Native fixtures only; not run in a game when pinned. Owner approved in chat 2026-12-17.
HISTORY_UNBIND_GUARDS = '27ccff1fa68f95081b11ef6918a422913964789b1f2c433cbc5230ae419738a8'
# A guest joins the host's lobby from WePlay Online before START, the room ends with a lobby line, and the room
# broker shrinks to the map's seats (commits 114da4e..073bcc5); clean git-archive build of 3efa368 at
# G:/Claude/Projects/Weplay/adapter-build-dev14/src with build.ps1 -PlatformIndependent -MaximumPhysicalCores 4
# -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash). Native fixtures only; the release build was not
# run in a game when pinned. Owner approved in chat 2026-12-19.
HISTORY_ROOM_GROWTH = 'b6f9375ab011bbf09997ae32cde505b892e5a9021ee4af4bbf4a0c03d3564083'
# Rooms relay every own player command (building, road, demolition, upgrades ...), not only the task priority that
# dev.20 sent; the others stayed local and split the worlds (native/crossplay_logic_command*.h, commit e09365e).
# Clean git-archive build of e09365e at G:/Claude/Projects/Weplay/adapter-build-relay/src with build.ps1
# -PlatformIndependent -MaximumPhysicalCores 4 -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash).
# Chain lab relay-2 (AI, human commands, no desync). Owner approved in chat 2026-12-21.
HISTORY_COMMAND_RELAY = 'fd2b507d15d15eca19eafcb3005e98f8794d92f1248df0d42778d29969e0a225'
# The first room failure of a launch is written as one line of integer codes to LocalData/native-status.txt, which the
# support package carries (field room drops 2026-12-21; native/crossplay_diag.h, commit 36ea0ae). Clean git-archive
# build of 36ea0ae at G:/Claude/Projects/Weplay/adapter-build-dev23/src with build.ps1 -PlatformIndependent
# -MaximumPhysicalCores 4 -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash). Native fixtures only;
# not run in a game when pinned. Owner approved in chat 2026-12-21.
HISTORY_FAILURE_LINE = '7860abe0c712c56fb89b2fffdca20a61f2268dfa75023a43ff713a4f5a26912e'
# A room's match starts with the simple menu too: its standing menu clock no longer blocks the world
# (native/crossplay_room_clock.h, commit f4485eb), and native-status.txt names why a guest waits or a start is refused.
# Clean git-archive build of f4485eb at G:/Claude/Projects/Weplay/adapter-build-world26/src with build.ps1 -PlatformIndependent
# -MaximumPhysicalCores 4 -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash). Two-copy lab real-1 and
# swap-1: Ubisoft and Steam each as host, simple menu, built in both games, no desync. Owner approved in chat 2026-12-21.
HISTORY_ROOM_START = 'c5cd90003a7715f1dc2f8d5f044980f4f63804019cf184bd14dd624b528863b7'
# A guest keeps its seat in the next room of the same game process: after a match the game's names lie above 2 GB
# (native/crossplay_history_preparation.h, commit 8e8f0f6), and every refused check of the seat change has its own code.
# Clean git-archive build of 8e8f0f6 at G:/Claude/Projects/Weplay/adapter-build-root32 with build.ps1 -PlatformIndependent
# -MaximumPhysicalCores 4 -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash). One-PC lab s4: five matches
# in the same two processes, Ubisoft and Steam each as host, four maps. Owner approved in chat 2026-12-22.
HISTORY_NEXT_ROOM = '7f708789622797c2fb8eba1a9534f565b2e0e808cd371c30eadeafc604821748'
# An open room keeps its guests while the host changes seats, colours, teams and positions, a computer player may sit on
# seat 2, and rotation centres beyond 3276 pixels are kept (docs/OPEN-ROOMS-PLAN.md, commit 0d4a8bd). Clean git-archive
# build at G:/Claude/Projects/Weplay/adapter-build-room33 with build.ps1 -PlatformIndependent -MaximumPhysicalCores 4
# -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash). Same sources in the one-PC lab runs r4 and r5:
# Ubisoft and Steam each as host, equal turn checksums. Owner approved in chat 2026-12-22.
HISTORY_OPEN_ROOM = 'f0aaeb222e7934fc379ee9d118ff1207296b75614be9f241625bfab2ecfdabfa'
# A room keeps its other guests when one leaves, a multiplayer save can be loaded in an open room (each player gets the
# seat with the own name), and closed or left rooms end cleanly (docs/OPEN-ROOMS-PLAN.md, commit eb4e8f6). Clean
# git-archive build at G:/Claude/Projects/Weplay/adapter-build-room48 with build.ps1 -PlatformIndependent
# -MaximumPhysicalCores 4 -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same hash). One-PC lab r16 with all
# three editions. Owner approved in chat 2026-12-24.
HISTORY_SAVED_ROOM = '989a0965246cfec5ff09789336603b567ed03fa39c148aa0aa0908518c79f16a'
# Detail levels dissolve instead of jumping, with the switches of on12_pipeline.SMOOTH_LOD (docs/REMASTER-LOD.md, commit
# a6b37ffc); without them it behaves like HISTORY_SAVED_ROOM. A Gold guest can also join a Gold host's room
# (crossplay_room_editions.h). One adapter for Ubisoft and Steam. Clean git-archive build at
# G:/Claude/Projects/Weplay/adapter-build-remaster1/p6-a6b37ffc (two builds, same hash). One-PC lab r4c: Ubisoft host with
# Steam and Gold, save and reload, equal turn records. The turn checksums with the switches off and on were made with its
# predecessor 15b3caaf (90c81907), which was never in a package. Owner approved in chat 2026-12-26 for the development release.
HISTORY_SMOOTH_LOD = '04bc2496946d506770e0721263f09788e68d03603a75fa42cc7b24fa97a07257'
# A scarce good goes to the workyard that lacks least (NEO7, docs/gold/MIXED-ROOMS.md), an AI takes the seat of a guest who
# leaves the running match, and a transport order no longer takes from its own parent (crash). One adapter for Ubisoft and
# Steam. Clean build of the native tree of 66651efd at G:/Claude/Projects/Weplay/adapter-build-neo7c with build.ps1
# -PlatformIndependent -MaximumPhysicalCores 4 -CrossplayRoom -GameDirectory -NeoLogistics (three builds, same hash). It replaces
# f54af38f, which was never in a public package. The owner approved the Development release with NEO7 in chat 2026-12-30 on
# condition of the room check; the first check (f54af38f, ef41ec1e) failed, this is the corrected pair for the repeat.
HISTORY_SCARCE_GOODS = '316d7fe4312c1a58472e153ad77bb3b5dd7516592c1a514e2a9edea023c5407c'
# Hooks read game memory guarded instead of asking Windows before every read (list comparison, room readiness, movement;
# docs/CORE-PERFORMANCE.md), and transport bookings whose order is gone sort alike in Gold and History (NEO feature mask 115).
# Rooms, saves and player colours for up to eight seats (docs/EIGHT-PLAYERS-PLAN.md).
# One adapter for Ubisoft and Steam. Built from the native tree of c1854589 at G:/Claude/Projects/Weplay/eight/build
# with build.ps1 -PlatformIndependent -MaximumPhysicalCores 4 -CrossplayRoom -GameDirectory -NeoLogistics (two builds, same
# hash). One-PC lab: rooms with six and eight seats, Ubisoft, Steam and Gold as host, computer players, save and reload, equal
# turn records. It replaces 577a29b9, which was never in a public package. Owner approved in chat 2026-12-31 for rc4.23-dev.2.
HISTORY_EIGHT_SEATS = 'a34d704f24227150422f55223051285345946af1d47efe8a2fd0ab933b936108'
# A lobby waits for the chosen save (Ubisoft and Steam host; the Gold host sets its Ready again), and a late answer no longer
# reaches a deleted session (session_end_guard.h). One adapter for Ubisoft and Steam. Built from the native tree of a49dda63 at
# G:/Claude/Projects/Weplay/eight/build with the same switches (two builds, same hash). One-PC lab: every edition as host, rooms
# left five times in a row, lobby with a save after a loaded match, equal turn records. Owner approved in chat 2027-01-01 for
# rc4.23-dev.3.
HISTORY_SAVED_LOBBY = '06390317000ab510cca36d85f2d61f0c2d24f0ab4e64413268537e6f9beb7fda'
# A guest in a room may read the lobby snapshot of its launcher: it learns from it which Map Forge variant to load
# (crossplay_production_ui.h). One adapter for Ubisoft and Steam. Built from the native tree of ac8f693c at
# G:/Claude/Projects/Weplay/eight/build with the same switches (two builds, same hash). One-PC lab: every edition as host with
# two guests, 11 victory points everywhere, equal turn records. Owner approved in chat 2027-01-01 for rc4.23-dev.4.
HISTORY_GUARDED_READ = 'cf4286fdb968e0d15a732ed88f9cd8a10f8557673dc74ad93459c01d9ec47e79'
HISTORY_PINS = {(False,False):HISTORY,
                (True,False):'6386ddfbb3e91fccd19d858b39c21fb31dee9bb5a7dfb07efc1fcd9ca35c16b4',
                (False,True):'393b1cb398b09c47aa93839b512222afdb7375dbe31e373fd6dad2c91ccf895a',
                (True,True):HISTORY_GUARDED_READ}
GOLD_RC405 = '72fa857ebcef73b35f611873c6daf1535dadfe24034e05b4ac3279500023b989'
LOD_GOLD = '92bd952f0efde03ae2e1357c019102854fb14df006b2fd7f0a91a11997a66dcd'
GOLD_RC409 = '49a8db97405f805ac02e57b98df9e6dea5603b292e5ddf23869249c6c6424798'
GOLD_LOD400 = '0b5e2d37040bd707ff44d954bc7644fb6115640852424108a8321d4e126a357e'
GOLD_MIXED_START = 'ac9adcb36c09bf713d47f1b0d185b029a7b0e9eed9915125294a7484aee7ba89'
GOLD_LOBBY_WAIT = '86380990d745a03baba5a970bf209f3b07df49e2d1260f4a8d13bfa6b62c7d4e'
GOLD_SAVED_REPLAY = 'bfd85d1287d66f64f7708ee61d690a508c59b789c6dd067314d30ff55d493788'
# Full frame rate without window focus (gold_background_pacing.inc, 225e7c0).
GOLD_BACKGROUND_PACING = 'db9fb6e2b23763b62340ed054baadfb0fac6af28bf0712dcc8692b731afba0a3'
# Shadow caster depth bias of two D16 steps (cf9c984), on top of GOLD_BACKGROUND_PACING.
GOLD_SHADOW_BIAS = 'c356e67c87806f24921d2b7be9abed69a28fbc9d59c280bfd98dddd847c2026e'
# Mixed rooms accept an AI picked after the guests are Ready (PR #1, 72648d2).
GOLD_AI_READY = 'fed13ed2ca99e04d3c8b17b681b793fab0a3b419cf2e2f6b0bbb02e5f6c9fa74'
# On12 (experimental) renderer mode: WEPLAY_D3D9_RENDERER=on12 pins the dxwrapper
# stub; also carries the startup trace steps of 774bad9.
GOLD_ON12_MODE = 'd6cd08636eeeaf2899a709aa2a66c4ecd9c65701bae94de955dff2126a97d0b2'
# Shadow caster depth bias of four D16 steps (7908b9b), on top of GOLD_ON12_MODE (rc4.17-dev.1).
GOLD_SHADOW_BIAS4 = '2af8f4ba704b5aaf11b5330d0cb6ea3f21833e92ec56957c1be3310b7877c20e'
# Mixed rooms admit a PC without IPv6 and report stage-15 reasons (3a50881).
GOLD_ROOM_IPV4 = '43195e7d972f5c8693da2a9a2119e7908ad396a19fe687f8cec12ba970082fce'
# Crossplay lobby rooms: closed-seat roster commit, NEO staged on the map screen (1c97fc5).
# Previous Gold adapter: its room channel gave up after 60 seconds, so it stays accepted for older copies only.
GOLD_LOBBY_ROOM = 'f432e1f20048ca25cf409eeaf9b1c97da20882466b6dbd80f4f6fadd1362d3d5'
# Rooms wait for their roster beyond 60 seconds (open seats); built with build_gold.ps1 -PlatformIndependent -LocalSimulation -CrossplayRoom.
# Previous Gold adapter (rooms wait for their roster, no late bind); stays accepted for older copies.
GOLD_ROOM_WAIT = '09bb744f2f62b99af8465e33d3b8076e56b3ce26aa074619d4db92b2d5773963'
# True late room binding (bind-room, docs/OPEN-ROOMS-PLAN.md step B); built with build_gold.ps1 -PlatformIndependent -LocalSimulation -CrossplayRoom.
# Late bind without an in-game choice (the launcher starts the room); stays accepted for older copies.
GOLD_LATE_BIND = 'ad7f6aa54e19b77c1c1558762d501f323436d3b5a235e83747a172feb3d44561'
# Late bind plus the in-game WePlay Online choice of a plain Gold start (directory bridge in the console); stays accepted for older copies.
GOLD_DIRECTORY_CHOICE = '535ec7f7f2f33f575e8e9a93993ace6e1cb2e9c079ee9aa049bb63890b530acf'
# Room setup accepts 2 to 4 players (was a hard 4), read-only room-diag markers; clean git-archive build of the commit that added this pin
# with build_gold.ps1 -PlatformIndependent -LocalSimulation -CrossplayRoom (two builds, same hash). Lab: Steam and Ubisoft hosts, 2 humans of 3/4 seats, both clients in the map, relayed frames rising.
GOLD_ROOM_MAPS = '82ad4ffc1797f9ff62394fb5fe458c113c47e2ee0761ba3a778ea4fcf3bfcf66'
# Room lock and rooms without a map; clean git-archive build of 646d1d7 at G:/Claude/Projects/Weplay/adapter-build-roomlock6/src with build_gold.ps1
# -PlatformIndependent -LocalSimulation -CrossplayRoom (two builds, same hash). Lab: Steam and Ubisoft hosts, 2 humans of 3/4 seats, both clients in the map, relayed frames rising.
GOLD_ROOM_LOCK = '92394bd6531e0547d0c311a3a5e485998f36816631880f6246c4442f1de6b4ab'
# Leaving a late-bound room keeps the Gold login for the next room of the same process (docs/CROSSPLAY-USABILITY-PLAN.md);
# clean git-archive build of 2c00f1d at G:/Claude/Projects/Weplay/adapter-build-dev13/src with build_gold.ps1
# -PlatformIndependent -LocalSimulation -CrossplayRoom (two builds, same hash). Native fixtures only; not run in a game when pinned. Pinned with the owner's approval of 2026-12-16.
GOLD_REBIND = 'f00ded53ab6157c12c7f45a18fa7906548abbe0d76b0315b3e08311cd4739722'
# Same change as HISTORY_UNBIND_GUARDS, and a Gold bind that does not happen leaves no room name, port or login secret
# behind (native/gold_late_bind.inc); clean git-archive build of 8d585a1 at
# G:/Claude/Projects/Weplay/adapter-build-dev13b/src with build_gold.ps1 -PlatformIndependent -LocalSimulation
# -CrossplayRoom (two builds, same hash). Native fixtures only; not run in a game when pinned. Owner approved in chat 2026-12-17.
GOLD_UNBIND_GUARDS = 'daf15e7ed443aa9cc6a749b82e0edfd0972970e31527df7657003e475dcae99a'
# Same room join as HISTORY_ROOM_GROWTH for Gold (native/crossplay_production_*.inc); clean git-archive build of 3efa368
# at G:/Claude/Projects/Weplay/adapter-build-dev14/src with build_gold.ps1 -PlatformIndependent -LocalSimulation
# -CrossplayRoom (two builds, same hash). Native fixtures only; not run in a game when pinned. Owner approved in chat 2026-12-19.
GOLD_ROOM_GROWTH = '3d386dd2064f0bb2c31f5f7b0312648e59fc78cc514d2dcf9a0fe6c3eeeca09a'
# Same command relay as HISTORY_COMMAND_RELAY for Gold; clean git-archive build of e09365e at
# G:/Claude/Projects/Weplay/adapter-build-relay/src with build_gold.ps1 -PlatformIndependent -LocalSimulation
# -CrossplayRoom (two builds, same hash). Native fixtures only; not run in a game when pinned. Owner approved in chat 2026-12-21.
GOLD_COMMAND_RELAY = 'ab2e604b5fc0454efd0577e1395aca99c63f3ac1ee6e2d93a73b4e898abd0fa9'
# Same failure line as HISTORY_FAILURE_LINE for Gold; clean git-archive build of 36ea0ae at
# G:/Claude/Projects/Weplay/adapter-build-dev23/src with build_gold.ps1 -PlatformIndependent -LocalSimulation
# -CrossplayRoom (two builds, same hash). Native fixtures only; not run in a game when pinned. Owner approved in chat 2026-12-21.
GOLD_FAILURE_LINE = 'fd60b2c813674eb1ed93e94d827d1f24adffb3ff6ebd5caf2a2fc93d4fef72c6'
# Same room start as HISTORY_ROOM_START for Gold; clean git-archive build of f4485eb at
# G:/Claude/Projects/Weplay/adapter-build-world26/src with build_gold.ps1 -PlatformIndependent -LocalSimulation
# -CrossplayRoom (two builds, same hash). Native fixtures only; not run in a game when pinned. Owner approved in chat 2026-12-21.
GOLD_ROOM_START = '2be12f6e22f35007e87e679e2d62de2b476f99ee4f693032d692246bf8f2c35f'
# Same next room as HISTORY_NEXT_ROOM for Gold; clean git-archive build of 8e8f0f6 at
# G:/Claude/Projects/Weplay/adapter-build-root32 with build_gold.ps1 -PlatformIndependent -LocalSimulation -CrossplayRoom
# (two builds, same hash). One-PC lab s5: guest of an Ubisoft host that had played a match. Owner approved in chat 2026-12-22.
GOLD_NEXT_ROOM = '5d0a20e32f5d1552557c6cf46e5c49229e1c8f2a4708902465861ee34c2e72dc'
# Same open room as HISTORY_OPEN_ROOM for Gold; clean git-archive build of 0d4a8bd at
# G:/Claude/Projects/Weplay/adapter-build-room33 with build_gold.ps1 -PlatformIndependent -LocalSimulation -CrossplayRoom
# (two builds, same hash). One-PC lab r6: third player of a lobby; it lost the room when the other guest left.
# Owner approved in chat 2026-12-22.
GOLD_OPEN_ROOM = 'f79b8dd6acaa2381599fe61ab308319648e9d156afb418d66956da05a5040a35'
# Same room and saves as HISTORY_SAVED_ROOM for Gold; clean git-archive build of eb4e8f6 at
# G:/Claude/Projects/Weplay/adapter-build-room48 with build_gold.ps1 -PlatformIndependent -LocalSimulation -CrossplayRoom
# (two builds, same hash). One-PC lab r16, also as host. Owner approved in chat 2026-12-24.
GOLD_SAVED_ROOM = '676a483ba2244e3de140efe040dfafb8f4f8904138e70538dbdaa99a7476f519'
# Same detail levels and room rule as HISTORY_SMOOTH_LOD for Gold; clean git-archive build of a6b37ffc in the same folder
# (two builds, same hash). One-PC lab gold-p2 and gold-p3: Gold host with Gold guest, four rooms, one with save and reload.
# It replaces 46a83029, which was never in a package. Owner approved in chat 2026-12-26 for the development release.
GOLD_SMOOTH_LOD = '666824e5d5e6de8531bf576328b5459753feb715f15543c308f42c75687feb58'
# As GOLD_SMOOTH_LOD, and a loaded match no longer ends when the save holds a waiting settler assignment: the world is
# compared before the logistics step 0x901280, not after it (crossplay_gold_resume_postload.h, commit 69d912a6). Clean
# git-archive build at G:/Claude/Projects/Weplay/adapter-build-remaster1/p8-69d912a6 (two builds, same hash).
# One-PC lab fix3: the save that failed every time goes on with equal turn records. Owner approved in chat 2026-12-27
# for rc4.21-dev.5.
GOLD_SAVED_TASKS = 'f07b2c7db838799d26347a04a511bf2477ece1b311e329afbab6f9fb2a5d6e28'
# As GOLD_SAVED_TASKS, and the loaded world is compared at the start of a logic turn (0x8ad730): an earlier step of the turn
# already counts down waiting tasks, and a correct save then ended the room. A refused save now names its reason in the
# failure line. Clean git-archive build of ebe510a5 at G:/Claude/Projects/Weplay/gold-reload/build-b (two builds, same hash).
# One-PC lab 422t3: the save that failed every time goes on with equal turn records. Owner approved in chat 2026-12-28.
GOLD_TURN_START = 'ea1db6e7d887d88fb5fcfbd7421174aac09f9ef410733128d10844389d19c41d'
# Same rule, seat and guard as HISTORY_SCARCE_GOODS for Gold, and Gold cuts damage, hit points and work times from rounded steps
# like History (crossplay_gold_combat_rounding.h), also on walks off the street. The NEO sort no longer refuses a booking that
# History accepts (desync at turn 17486 of the first room check), and a vanished transport order is skipped (crash). Clean build in
# the same folder with build_gold.ps1 -PlatformIndependent -LocalSimulation -CrossplayRoom (three builds, same hash). It replaces
# ef41ec1e, which was never in a public package. Approval: as HISTORY_SCARCE_GOODS.
GOLD_SCARCE_GOODS = '15e1add6f387a669e0b6a9e243f48bc1d71a8e0bbf092b37a77a140eb11403b5'
# Same reads, sorting rule and seats as HISTORY_EIGHT_SEATS for Gold; its movement hooks take 0.2 instead of 5 ms per turn. Built
# in the same folder with build_gold.ps1 -PlatformIndependent -LocalSimulation -CrossplayRoom (two builds, same hash). It replaces
# 286042fe, which was never in a public package. Lab and approval: as HISTORY_EIGHT_SEATS.
GOLD_EIGHT_SEATS = '7cb73a8c5da7166f635c79aa18c9da01e5a1ba6d7a8a156a7f82d5fd57b04bf8'
# The Gold host sets its own Ready again in a lobby with a save. Build, lab and approval: as HISTORY_SAVED_LOBBY.
GOLD_SAVED_LOBBY = 'b55ef5f7f372b42f74684dea8dcaa81c9976f759919aeed8d96da00f7b72d719'
# A Gold guest reads the lobby snapshot as well. Build, lab and approval: as HISTORY_GUARDED_READ.
GOLD = 'a8f5d32fafefe3a25508d4db122931948bbfac23b5d50c87ae2a4b4cac0a5f82'
# These adapters know the switches of on12_pipeline.SMOOTH_LOD; the launcher sets them for no other.
SMOOTH_LOD_ADAPTERS = frozenset((HISTORY_GUARDED_READ,HISTORY_SAVED_LOBBY,HISTORY_EIGHT_SEATS,HISTORY_SCARCE_GOODS,HISTORY_SMOOTH_LOD, GOLD_SAVED_LOBBY,GOLD_EIGHT_SEATS,GOLD_SCARCE_GOODS,GOLD_TURN_START,GOLD_SAVED_TASKS,GOLD_SMOOTH_LOD, GOLD))
# Adapters that carry bind-room (late room binding); a plain start of these may take a room later.
LATE_BIND_ADAPTERS = (HISTORY_LATE_BIND, HISTORY_ROOM_MAPS,HISTORY_ROOM_LOCK,HISTORY_REBIND,HISTORY_UNBIND_GUARDS,HISTORY_ROOM_GROWTH,HISTORY_COMMAND_RELAY,HISTORY_FAILURE_LINE,HISTORY_ROOM_START,HISTORY_GUARDED_READ,HISTORY_SAVED_LOBBY,HISTORY_EIGHT_SEATS,HISTORY_SCARCE_GOODS,HISTORY_SMOOTH_LOD,HISTORY_SAVED_ROOM,HISTORY_OPEN_ROOM,HISTORY_NEXT_ROOM, GOLD_LATE_BIND, GOLD_DIRECTORY_CHOICE,GOLD_ROOM_MAPS,GOLD_ROOM_LOCK,GOLD_REBIND,GOLD_UNBIND_GUARDS,GOLD_ROOM_GROWTH,GOLD_COMMAND_RELAY,GOLD_FAILURE_LINE,GOLD_ROOM_START,GOLD_NEXT_ROOM,GOLD_SAVED_LOBBY,GOLD_EIGHT_SEATS,GOLD_SCARCE_GOODS,GOLD_TURN_START,GOLD_SAVED_TASKS,GOLD_SMOOTH_LOD,GOLD_SAVED_ROOM,GOLD_OPEN_ROOM, GOLD)
GOLD_RC403 = 'a5e511148b04f99d05b99ea1605f435c805988ab1f2a1fc23d250769ae9d3453'
# Known previous release adapters remain readable for safe upgrade/repair.
# New preparation still requires GOLD/HISTORY_PINS, never this legacy set.
LEGACY_HISTORY_PINS = (HISTORY_SAVED_LOBBY,HISTORY_EIGHT_SEATS,HISTORY_SCARCE_GOODS,HISTORY_SMOOTH_LOD,HISTORY_SAVED_ROOM,HISTORY_OPEN_ROOM,HISTORY_NEXT_ROOM,HISTORY_LATE_BIND,HISTORY_ROOM_MAPS,HISTORY_ROOM_LOCK,HISTORY_REBIND,HISTORY_UNBIND_GUARDS,HISTORY_ROOM_GROWTH,HISTORY_COMMAND_RELAY,HISTORY_FAILURE_LINE,HISTORY_ROOM_START,HISTORY_LOBBY_ROOM,HISTORY_ROOM_IPV4,HISTORY_SHADOW_BIAS4,HISTORY_ROOM_AI,HISTORY_SHADOW_BIAS,HISTORY_FRAME_PUMP,HISTORY_SAVED_REPLAY,HISTORY_LOBBY_WAIT,HISTORY_MIXED_START,HISTORY_LOD400,HISTORY_RC409,LOD_HISTORY,HISTORY_RC405,'f4f2db08e92cd0229c2ac749a3cede76724955277c0c3ba68b5fdc8e76e33112',
                       '6193d8af149182a4d54909ac514acdc4bc47c85e054dd557ee4699d88363ab14',
                       '597803dccfc37885a7d60f0530f36130cfcb0c3adeef259c22aaa5ff853b0ed4')
LEGACY_GOLD_PINS = ('fcd996c475585a3cae61180d883a5405d4b519414da6f17ea7a41b51da120ba2',
                    'a6cdbd62c35eac039cf692de70b31fa9efed981ca5e0f1faa44f7fd5dcc18148',
                    '6b3b597138f223275c2dd3e02857b77e4e86ac653ab92b7318f2d03c0fa7e405',
                    '537385bff398cd9251e74ef769caf70aa6f86afcecab0fb52542d3149ac7a430')
STEAM_API = '2e9836aeb19373dc1cc0743a9d8bdd5f322fbb426d077ea2718005c5a4bef140'
MILES_GATE = 'ac50ee39af6ce5b1932aee08df80461dc281255b7b29d9bb82dc76d8ab9d4a63'
MILES_ORIGINAL = '301f351311b96964ca0ec21df68cec38ccaa9c6ffc082987ca24ce35ca39f5bf'
STEAM_ORIGINAL = 'd99d425793f588fbc15f91c7765977cdd642b477be01dac41c0388ab6a5d492d'
POLICY_V1 = '3317aec4210f8214cb6fbe586502a4e26c23fb68182d8b00a1b0353848e49b41'
POLICY_REFRESH_V1 = '48f32b7461648bf04c9b990a1cc1261f3087c471381aeb2263081d352efd9846'
POLICY_PEER_LEASE_V1 = '2a9287059240198819a52865fe7ad329b989888e9723e5024fc2a7ad7dffcd83'
POLICY_PEER_GRANTS_V1 = 'c40a3f55a2713ff18ae65fb8bb2ec4724c7ae7643d451d5033107d11cd48af51'
# Accepts WePlay's own WFP sublayer whatever weight Windows reports (code 13 report, 2026-12-07).
POLICY_SUBLAYER_V1 = '964801bad3d46d03c07ad3f7012fdbf7fa365b5ac29bf55e765fe377debf5979'
# Same filters and commands; version resource, manifest, the C runtime of Windows and no code of the game adapters
# (antivirus detections, docs/launcher/LAUNCHER.md). Clean git-archive build of 47df3d0f at
# G:/Claude/Projects/Weplay/helper-build-47df3d0f-a with build_standalone.ps1 -Target PolicyTests (two builds in two
# folders, same hash). Elevated run of every command in Windows Sandbox passed. Owner approved in chat 2026-12-31.
POLICY = '0ff7a12b1b943a383d29f7a234f44367419d18711c82714f0d7f9931463bdb47'
POLICY_FILE = 'Launcher/weplay_network_policy.exe'
PAYLOAD = {'steam_api.dll': STEAM_API, 'mss32.dll': MILES_GATE, 'weplay_network_policy.exe': POLICY}


FILE_ATTRIBUTE_REPARSE_POINT = 0x400
_POLICY_FAILURE = re.compile(rb'Standalone Windows filtering failed: 0x([0-9a-fA-F]{8})')
# The helper names which owned WFP object it rejected (no paths, fixed words).
_POLICY_REASON = re.compile(rb'^Policy (provider|sublayer|shape|address):', re.M)


class NetworkPolicyError(RuntimeError):
    """A Windows network isolation failure with a support code for the launcher.

    ``winerror`` keeps the helper's Win32/HRESULT result as a signed 32-bit
    value so the diagnostics can report the actual Windows cause.
    """
    def __init__(self, code, message, winerror=None, reason=None):
        super().__init__(message)
        self.code = code
        self.winerror = winerror
        self.reason = reason


class NetworkHelperError(NetworkPolicyError, ValueError):
    """The network helper is gone or Windows refuses to open it, as after an antivirus detection.

    Also a ValueError: a copy without its helper was always reported as one.
    """
    def __init__(self, winerror):
        super().__init__('network_helper_blocked',
                         'Der WePlay-Netzhelfer fehlt oder wird von einem Virenscanner blockiert.', winerror)


class MapBuilderError(NetworkPolicyError, ValueError):
    """The same for the map generator of the package (tools/mapsmith); eight_pack.py reports the same code while it runs."""
    def __init__(self, winerror):
        super().__init__('map_builder_blocked',
                         'Der Kartengenerator fehlt oder wird von einem Virenscanner blockiert.', winerror)


# ERROR_VIRUS_INFECTED, ERROR_VIRUS_DELETED. Python's open() reports the first one only as EINVAL.
BLOCKED_BY_ANTIVIRUS = (225, 226)


def require_helper(helper, blocked=NetworkHelperError):
    """Name a missing or blocked helper before a hash check calls the copy changed."""
    try:
        with content.plain(helper).open('rb') as stream:
            stream.read(1)
    except FileNotFoundError as error:
        raise blocked(2) from error
    except OSError as error:
        number = getattr(error, 'winerror', None) or error.errno
        if number in (errno.EINVAL, *BLOCKED_BY_ANTIVIRUS):
            raise blocked(number) from error
        raise


def run_helper(helper, action, executable, **options):
    try:
        return subprocess.run([str(helper), action, str(executable)], capture_output=True, **options)
    except OSError as error:
        if isinstance(error, FileNotFoundError):
            raise NetworkHelperError(2) from error
        if getattr(error, 'winerror', None) in BLOCKED_BY_ANTIVIRUS:
            raise NetworkHelperError(error.winerror) from error
        raise


def policy_reason(output):
    """Return which owned WFP object the helper rejected, if it said so."""
    match = _POLICY_REASON.search(output or b'')
    return match.group(1).decode('ascii') if match else None


def policy_result(output):
    """Return the helper's reported Windows result from its stderr, if any."""
    match = _POLICY_FAILURE.search(output or b'')
    if not match:
        return None
    value = int(match.group(1), 16)
    return value - (1 << 32) if value >= 1 << 31 else value


def reparse_ancestor(executable):
    """True when a folder above the game is a reparse point of any kind.

    The native helper scopes only a plain path and rejects every reparse point,
    including cloud folders (OneDrive) that are neither symlinks nor junctions.
    """
    path = Path(os.path.abspath(executable))
    for folder in path.parents:
        if folder == folder.parent:
            break
        try:
            attributes = getattr(os.lstat(folder), 'st_file_attributes', 0)
        except OSError:
            continue
        if attributes & FILE_ATTRIBUTE_REPARSE_POINT:
            return True
    return False


def require_scopable(executable):
    if reparse_ancestor(executable):
        raise NetworkPolicyError('network_isolation_cloud_path',
            'WePlay liegt in einem Cloud- oder verknüpften Ordner; dort ist keine Windows-Netzisolation möglich.')


def policy_pins(*, refresh=False):
    current = (POLICY,POLICY_SUBLAYER_V1,POLICY_PEER_GRANTS_V1,POLICY_PEER_LEASE_V1,POLICY_REFRESH_V1)
    return current if refresh else (*current,POLICY_V1)


def tool_sources():
    return tuple(('installer/'+name,name) for name in TOOLS) + tuple(('gold/'+name,name) for name in GOLD_SERVICE_TOOLS)


def late_bind_capable(root):
    """True when this History copy's adapter can take a room after it started."""
    try:
        value, _, adapter = load(root)
        return value['files'].get(adapter.relative_to(content.plain(root)).as_posix()) in LATE_BIND_ADAPTERS
    except (OSError, ValueError, KeyError):
        return False


def adapter_pins(*, gold=False):
    current = (GOLD,GOLD_DIRECTORY_CHOICE,GOLD_ROOM_MAPS,GOLD_ROOM_LOCK,GOLD_REBIND,GOLD_UNBIND_GUARDS,GOLD_ROOM_GROWTH,GOLD_COMMAND_RELAY,GOLD_FAILURE_LINE,GOLD_ROOM_START,GOLD_NEXT_ROOM,GOLD_SAVED_LOBBY,GOLD_EIGHT_SEATS,GOLD_SCARCE_GOODS,GOLD_TURN_START,GOLD_SAVED_TASKS,GOLD_SMOOTH_LOD,GOLD_SAVED_ROOM,GOLD_OPEN_ROOM,GOLD_LATE_BIND,GOLD_ROOM_WAIT,GOLD_LOBBY_ROOM,GOLD_ROOM_IPV4,GOLD_SHADOW_BIAS4,GOLD_ON12_MODE,GOLD_AI_READY,GOLD_SHADOW_BIAS,GOLD_BACKGROUND_PACING,GOLD_SAVED_REPLAY,GOLD_LOBBY_WAIT,GOLD_MIXED_START,GOLD_LOD400,GOLD_RC409,LOD_GOLD,GOLD_RC405,GOLD_RC403) if gold else tuple(HISTORY_PINS.values())
    legacy = LEGACY_GOLD_PINS if gold else LEGACY_HISTORY_PINS
    return tuple(dict.fromkeys((*current, *legacy)))


def enabled(root):
    root = content.plain(root)
    if content.plain(root/RECORD).exists():
        return True
    # A missing descriptor must never redirect an installed release back into
    # shared Documents before its guarded DLL refuses the game start.
    for adapter in (root/'Base/Bin/uplay_r1_loader.dll', root/'Launcher/weplay_gold_startup.dll'):
        if adapter.is_file() and content.digest(content.plain(adapter)) in (*adapter_pins(), *adapter_pins(gold=True)):
            raise ValueError('Das Standalone-Manifest fehlt. Die Kopie muss repariert werden.')
    return False


def layout(root, *, gold=False):
    root = content.plain(root)
    executable = root/('Data/Base/_Dbg/Bin/Release/Settlers7R.exe' if gold else 'Base/Bin/Settlers7R.exe')
    adapter = root/('Launcher/weplay_gold_startup.dll' if gold else 'Base/Bin/uplay_r1_loader.dll')
    return executable, adapter


def validate_location(root,*,gold=False):
    profile=Path(root)/'LocalData/ProfileRoot'/('Profiles' if gold else 'THE SETTLERS 7 - History Edition')
    if len(str(profile).encode('utf-16le'))//2+64>=260:
        raise ValueError('destination_too_long')


def marker(executable):
    return ('WePlay network scope v1\n'+content.digest(executable)+'\n').encode('ascii')


def payload(directory, *, allow_legacy=False):
    directory = content.plain(directory)
    for name, expected in PAYLOAD.items():
        accepted = policy_pins() if allow_legacy and name=='weplay_network_policy.exe' else (expected,)
        if content.digest(content.plain(directory/name)) not in accepted:
            raise ValueError('Ungeprüfte Standalone-Laufzeit: '+name)
    return directory


def load(root):
    root = content.plain(root)
    path = content.plain(root/RECORD)
    if path.stat().st_size > 16384:
        raise ValueError('Standalone-Manifest ist zu groß.')
    value = json.loads(path.read_text(encoding='utf-8'))
    if (not isinstance(value, dict) or set(value) != {'format', 'edition', 'files'}
            or value['format'] != FORMAT or value['edition'] not in ('history', 'gold')
            or not isinstance(value['files'], dict)):
        raise ValueError('Unbekanntes Standalone-Manifest.')
    gold = value['edition'] == 'gold'
    executable, adapter = layout(root, gold=gold)
    import isolated_process
    expected_exe = content.digest(executable)
    if expected_exe not in isolated_process.PROFILES or (isolated_process.PROFILES[expected_exe][0] == 3) != gold:
        raise ValueError('Unbekannte Standalone-Spielversion.')
    adapter_name=adapter.relative_to(root).as_posix()
    expected_adapter=value['files'].get(adapter_name)
    if expected_adapter not in adapter_pins(gold=gold):
        raise ValueError('Ungeprüftes Standalone-Adapterprofil.')
    require_helper(root/POLICY_FILE)
    expected_policy=value['files'].get(POLICY_FILE)
    if expected_policy not in policy_pins():
        raise ValueError('Die Standalone-Laufzeit ist unvollständig oder ungeprüft.')
    files = {adapter_name: expected_adapter,
             (executable.parent/'mss32.dll').relative_to(root).as_posix(): MILES_GATE,
             (executable.parent/'weplay_miles_original.dll').relative_to(root).as_posix(): MILES_ORIGINAL,
             POLICY_FILE: expected_policy}
    if isolated_process.PROFILES[expected_exe][0] == 2:
        files[(executable.parent/'steam_api.dll').relative_to(root).as_posix()] = STEAM_API
    if value['files'] != files:
        raise ValueError('Die Standalone-Laufzeit ist unvollständig oder ungeprüft.')
    for name, expected in files.items():
        if content.digest(content.plain(root/name)) != expected:
            raise ValueError('Die Standalone-Datei wurde verändert: '+name)
    if content.plain(executable.with_name('.weplay-isolation')).read_bytes() != marker(executable):
        raise ValueError('Die Windows-Netzisolation gehört nicht zu dieser Kopie.')
    return value, executable, adapter


def prepare(root, runtime, *, gold=False, tracker=None):
    """Install only in the installer's freshly created, closed separate copy."""
    root, runtime = content.plain(root), payload(runtime)
    validate_location(root,gold=gold)
    executable, adapter = layout(root, gold=gold)
    import isolated_process
    profile = isolated_process.PROFILES.get(content.digest(executable))
    adapter_digest=content.digest(adapter)
    if not profile or (profile[0] == 3) != gold or adapter_digest not in ((GOLD,) if gold else tuple(HISTORY_PINS.values())):
        raise ValueError('Ungeprüfter Standalone-Adapter oder Spielstand.')
    miles = content.plain(executable.with_name('mss32.dll'))
    retained = content.plain(executable.with_name('weplay_miles_original.dll'))
    if content.digest(miles) != MILES_ORIGINAL or retained.exists() or (root/RECORD).exists():
        raise ValueError('Die separate Kopie hat keine unveränderte Miles-Bibliothek.')
    if profile[0] == 2 and content.digest(executable.with_name('steam_api.dll')) != STEAM_ORIGINAL:
        raise ValueError('Die originale Steam-SDK-Bibliothek stimmt nicht überein.')

    def copy(source, target):
        source, target = map(content.plain, (source, target))
        shutil.copyfile(source, target)
        if content.digest(source) != content.digest(target):
            raise ValueError('Standalonedatei hat sich beim Kopieren verändert.')
        if tracker: tracker(target, content.digest(target))

    copy(miles, retained)
    copy(runtime/'mss32.dll', miles)
    if profile[0] == 2:
        copy(runtime/'steam_api.dll', executable.with_name('steam_api.dll'))
    copy(runtime/'weplay_network_policy.exe', root/POLICY_FILE)
    scope = executable.with_name('.weplay-isolation')
    scope.write_bytes(marker(executable))
    if tracker: tracker(scope, content.digest(scope))
    files = {adapter.relative_to(root).as_posix(): adapter_digest,
             miles.relative_to(root).as_posix(): MILES_GATE,
             retained.relative_to(root).as_posix(): MILES_ORIGINAL,
             POLICY_FILE: POLICY}
    if profile[0] == 2:
        files[(executable.parent/'steam_api.dll').relative_to(root).as_posix()] = STEAM_API
    record = root/RECORD
    record.write_text(json.dumps({'format': FORMAT, 'edition': 'gold' if gold else 'history', 'files': files}, indent=2)+'\n', encoding='utf-8')
    if tracker: tracker(record, content.digest(record))
    for folder in (root/'LocalData', root/'LocalData/ProfileRoot', options_path(root).parent):
        content.plain(folder).mkdir(exist_ok=True)
    load(root)


def options_path(root):
    value = load(root)[0]
    suffix = 'Profiles' if value['edition'] == 'gold' else 'THE SETTLERS 7 - History Edition'
    return content.plain(Path(root)/'LocalData/ProfileRoot'/suffix/'Options.ini')


def launch(root, *, environment=None, arguments=(),lan=None,on_initialized=None,graphics_options=None,
           crossplay=None,crossplay_catalog=None,before_spawn=None,renderer=None):
    root = content.plain(root)
    value, executable, adapter = load(root)
    import game_language
    on_initialized = game_language.chain(root, on_initialized)
    import on12_pipeline
    # Leftover of an interrupted On12 start: restore DXVK before any renderer choice.
    on12_pipeline.recover_renderer(root,executable)
    environment = launch_environment(value, executable, os.environ if environment is None else environment,graphics_options=graphics_options)
    if crossplay is not None:
        import crossplay_session
        if type(crossplay) not in (crossplay_session.Binding, crossplay_session.RoomBinding) or lan is not None:
            raise ValueError('crossplay_configuration_invalid')
        if value['files'][adapter.relative_to(root).as_posix()] not in crossplay_session.ADAPTER_PINS.get(crossplay.edition, ()):
            raise ValueError('crossplay_adapter_unavailable')
        import crossplay_content
        if type(crossplay_catalog) is not crossplay_content.Catalog:
            raise ValueError('crossplay_catalog_invalid')
        if crossplay.content != crossplay_catalog.verify(root, crossplay.edition):
            raise ValueError('crossplay_content_changed')
        # A mixed game keeps its ordinary loopback-only WFP policy. Remote
        # transport terminates in the broker, never in the game executable.
        environment = crossplay.environment(root, executable, environment)
    elif crossplay_catalog is not None:
        raise ValueError('crossplay_configuration_invalid')
    helper=root/POLICY_FILE
    require_scopable(executable)
    result=run_helper(helper,'check',executable,timeout=15)
    if result.returncode and lan is None:
        print('Windows-Netzisolation für diese Kopie wird eingerichtet ...',flush=True)
        configure(root,'install')
    if before_spawn is not None:
        before_spawn()
    import isolated_process
    scope=restore_renderer=on12_session=None
    try:
        if lan is not None:
            import network_peer_policy
            scope=network_peer_policy.Session(root,lan)
        if renderer is not None and renderer[0]=='on12':
            # On12 (experimental): the launcher already ran the compatibility
            # probe and prepared the session (docs/ON12-PRODUCT-INTEGRATION.md).
            import on12_pipeline
            on12_session=renderer[1]
            if type(on12_session) is not on12_pipeline.Session or on12_session.executable!=content.plain(executable):
                raise ValueError('renderer_payload_invalid')
            # Only the current Gold adapter knows the on12 renderer mode.
            if value['edition']=='gold' and value['files'][adapter.relative_to(root).as_posix()]!=GOLD:
                raise ValueError('update_required')
            on12_session.smooth_lod=value['files'][adapter.relative_to(root).as_posix()] in SMOOTH_LOD_ADAPTERS
            on12_session.prepare()
            if value['edition']=='gold':on12_pipeline.gold_screen_size(options_path(root),on12_session.output)
            on12_pipeline.apply_renderer(root,executable,on12_session.files)
            def restore_renderer():
                try:on12_session.close()
                finally:on12_pipeline.recover_renderer(root,executable,on12_session.files)
            environment={key: setting for key, setting in environment.items() if not key.upper().startswith('DXVK_')}
            # The Gold adapter pins d3d9.dll per renderer mode; on12 = the dxwrapper stub.
            environment['WEPLAY_D3D9_RENDERER']='on12'
            environment.update(on12_session.adapter_environment())
            on_initialized=on12_session.chain(on_initialized)
        elif renderer is not None:
            import graphics_profile as graphics
            mode,package=renderer
            if mode not in (*graphics.ASYNC_RENDERERS,'native'):
                raise ValueError('renderer_payload_invalid')
            if value['edition']=='gold' and value['files'][adapter.relative_to(root).as_posix()] not in (
                    GOLD,GOLD_DIRECTORY_CHOICE,GOLD_ROOM_MAPS,GOLD_ROOM_LOCK,GOLD_REBIND,GOLD_UNBIND_GUARDS,GOLD_ROOM_GROWTH,GOLD_COMMAND_RELAY,GOLD_FAILURE_LINE,GOLD_ROOM_START,GOLD_NEXT_ROOM,GOLD_SAVED_LOBBY,GOLD_EIGHT_SEATS,GOLD_SCARCE_GOODS,GOLD_TURN_START,GOLD_SAVED_TASKS,GOLD_SMOOTH_LOD,GOLD_SAVED_ROOM,GOLD_OPEN_ROOM,GOLD_LATE_BIND,GOLD_ROOM_WAIT,GOLD_LOBBY_ROOM,GOLD_ROOM_IPV4,GOLD_SHADOW_BIAS4,GOLD_ON12_MODE,GOLD_AI_READY,GOLD_MIXED_START,GOLD_LOD400,GOLD_RC409,LOD_GOLD,GOLD_RC405):
                raise ValueError('update_required')
            config = (graphics.prepare_async_config(root / 'LocalData')
                      if mode=='async' else executable.with_name('dxvk.conf'))
            graphics.apply_launch_renderer(root,executable,package,mode)
            restore_renderer=lambda:graphics.recover_launch_renderer(root,executable,package)
            if mode=='native':
                environment={key: setting for key, setting in environment.items() if not key.upper().startswith('DXVK_')}
            else:
                environment['DXVK_CONFIG_FILE']=str(config)
                environment['DXVK_CONFIG']=graphics.SHADER_COMPATIBILITY+'; d3d9.samplerAnisotropy = -1'
            environment[graphics.LAUNCH_RENDERER]=mode
        choice_file = content.plain(root/'LocalData/graphics-choice.json')
        if choice_file.is_file():
            import graphics_choice
            selected = graphics_choice._read_choice(root)
            if selected.get('native_graphics') is not None:
                import native_graphics_runtime
                arguments,on_initialized=native_graphics_runtime.prepare_launch(
                    root,arguments,on_initialized,renderer=renderer[0] if renderer else 'dxvk')
        start=dict(
            dll_sha256=value['files'][adapter.relative_to(root).as_posix()],
            policy=helper, policy_sha256=value['files'][POLICY_FILE],
            environment=environment, arguments=arguments,on_initialized=on_initialized)
        from standalone_entry import NativeStartupError
        try:
            game=isolated_process.launch(executable,adapter,**start)
        except NativeStartupError as error:
            if (start['policy_sha256'] not in policy_pins(refresh=True) or error.native_start_stage!=11 or
                    error.network_probe_failure!=('ipv4_nonloopback_tcp','unexpected_delivery',None)):
                raise
            print('WePlay erneuert den Windows-Netzschutz für diese Kopie ...',flush=True)
            try:
                configure(root,'refresh')
            except (OSError,ValueError,RuntimeError,subprocess.TimeoutExpired) as recovery:
                raise error from recovery
            game=isolated_process.launch(executable,adapter,**start)
        game.network_policy=scope
        game.restore_renderer=restore_renderer
        if on12_session is not None:
            game.on12=on12_session
            on12_session.start(game)
        return game
    except BaseException as primary:
        try:
            if restore_renderer:
                restore_renderer()
        except Exception:
            primary.add_note('renderer_cleanup_failed')
        try:
            if scope:
                scope.close()
        except Exception:
            primary.add_note('windows_network_cleanup_failed')
        raise


def launch_environment(value, executable, inherited, *, graphics_options=None):
    import crossplay_session
    environment = {key: setting for key, setting in crossplay_session.clean_environment(inherited).items()
                   if key.upper() != 'WEPLAY_D3D9_RENDERER'}
    if value['edition'] == 'gold':
        # Gold changes its working directory before D3D9 initializes. DXVK's
        # relative default then misses the verified configuration beside the
        # executable, including the strict float emulation needed by water.
        environment = {key: setting for key, setting in environment.items()
                       if key.upper() not in ('DXVK_CONFIG', 'DXVK_CONFIG_FILE')}
        environment['DXVK_CONFIG_FILE'] = str(content.plain(executable.with_name('dxvk.conf')))
        if graphics_options is not None:
            import unicodedata
            if (not isinstance(graphics_options,dict) or set(graphics_options)!={'device_name','anisotropic_filtering'}
                    or type(graphics_options['anisotropic_filtering']) is not bool):
                raise ValueError('gold_graphics_invalid')
            device=graphics_options['device_name']
            if device is not None and (not isinstance(device,str) or not device.strip() or device!=device.strip()
                    or len(device.encode('utf-8'))>256 or any(unicodedata.category(c).startswith('C') for c in device)):
                raise ValueError('gold_graphics_invalid')
            environment={k:v for k,v in environment.items() if k.upper()!='DXVK_FILTER_DEVICE_NAME'}
            if device is not None:environment['DXVK_FILTER_DEVICE_NAME']=device
            environment['DXVK_CONFIG']=('d3d9.floatEmulation = Strict; d3d9.samplerAnisotropy = '
                + ('16' if graphics_options['anisotropic_filtering'] else '-1'))
    elif graphics_options is not None:raise ValueError('gold_graphics_invalid')
    return environment


def configure(root, action='install', elevate=True):
    """elevate=False: PermissionError where Windows would have to ask the player first."""
    root = content.plain(root)
    value, executable, _ = load(root)
    if action not in ('install','check','remove','refresh') or (
            action=='refresh' and value['files'][POLICY_FILE] not in policy_pins(refresh=True)):
        raise ValueError('Unbekannte Netzisolationsaktion.')
    helper = root/POLICY_FILE
    if action != 'remove':require_scopable(executable)
    result = run_helper(helper, action, executable, timeout=30,
                        creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
    if result.returncode == 5 and action in ('install','remove','refresh'):
        if not elevate:raise PermissionError('cleanup_permission')
        import network_elevation
        try:
            network_elevation.run(helper,executable,action)
        except RuntimeError as error:
            # The elevated helper has no captured output. An unelevated check
            # usually fails at the same step and reports the Windows result.
            failure = diagnose(root) if action != 'remove' else None
            if failure is None:raise
            raise failure from error
        if action in ('install','refresh'):configure(root,'check')
        return
    if result.returncode:
        raise NetworkPolicyError('network_isolation_unavailable',
            'Windows-Netzisolation konnte nicht '+{'install':'eingerichtet','check':'geprüft','remove':'entfernt','refresh':'erneuert'}[action]+' werden.',
            policy_result(result.stderr), policy_reason(result.stderr))
    if action=='refresh':configure(root,'check')


def diagnose(root):
    """Explain a failed isolation step from an unelevated check, or None."""
    try:
        root = content.plain(root)
        _, executable, _ = load(root)
        require_scopable(executable)
        result = run_helper(root/POLICY_FILE, 'check', executable, timeout=30,
                            creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
    except NetworkPolicyError as error:
        return error
    except (OSError,ValueError,RuntimeError,subprocess.TimeoutExpired):
        return None
    code = policy_result(result.stderr)
    # Access denied only says the check needs elevation, not why setup failed.
    if not result.returncode or result.returncode == 5 or code is None:
        return None
    return NetworkPolicyError('network_isolation_unavailable','Windows-Netzisolation ist nicht verfügbar.',code,
                              policy_reason(result.stderr))


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bundle', required=True, type=Path)
    parser.add_argument('action', choices=('install','check','remove','refresh'))
    args = parser.parse_args()
    configure(args.bundle, args.action)
