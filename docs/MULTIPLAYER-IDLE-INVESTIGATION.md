# Late multiplayer save: idle and simulation timing, 2026-11-28

The reported five-second input-idle block is **not reproduced or established as
fixed**. A separate cooperative reload error was reproduced and corrected in
the UI sources. A guarded native read optimization improved simulation timing
in a local two-client comparison. It is an experimental source candidate, not
an installer, release qualification or a demonstrated fix for the original
block. Production adapter and content fingerprints are deliberately unchanged.

[Derived measurements](receipts/rc414-idle-investigation-20261128.json)

The subsequent per-comparison optimization and its limited camera result are
recorded in the [follow-up receipt](receipts/rc414-logistics-pair-comparison-20261128.json)
and the section below. The measurements in the initial sections describe the
first native candidate, not that follow-up build.

## Report and save

The report describes late multiplayer play, roughly 350 residents, stopping
after input is left idle and resuming with mouse or camera movement. Large
sausage stocks are an observation, not a demonstrated cause. The supplied
shutdown log was clarified as an intentional save and exit, not a crash.

The original native player records in the supplied manual save contain two
human players and two AI opponents. This is not inferred from the lobby picture
or profile cache. The save resumes at replay turn 44008 on Throne of Tandria
with NEO metadata. Its bytes were not edited. The host world initially displayed
344/383 residents and 639 sausages; the second client controlled the other human
seat. The original save and archive remain private under ignored `work/`.

## Controlled observations

The source base is `406186af1c84c831759924e84975be4ca1fc4e46` on
`codex/rc4.14-stable`. Steam History hosted Ubisoft History in windowed, isolated
copies on one Windows PC. The room used authenticated loopback transport and
the original native saved-file, Ready and world-start paths. An exactly pinned
private controller allowed this History/History pair; the public mixed-room
entry still requires Gold. This is not a two-PC or Internet test.

The installed renderer was DXVK 3.1.1. Initially DXVK selected the integrated
AMD Radeon Graphics device. The original-adapter comparison on that device
displayed about 22-26 FPS and high observed game 3D utilization. Selecting the
RX 9070 XT for both child processes raised the original host to 40.29 displayed
FPS. Observed game 3D utilization then averaged 7.95%, peaking at 9.2%. The
simulation still advanced unevenly. The earlier system snapshot did not show
exhausted total CPU, RAM or commit. These measurements do not identify the
reporter's GPU or prove that the reporter used the same graphics path.

Twenty-millisecond read-only samples of each original replay clock distinguish
simulation progress from presentation. The stored turn duration remained 100 ms,
but the original adapter's observed clock changes averaged 363.70 ms on the
guest and 364.82 ms on the host. All 47 host frame intervals above 50 ms in that
20-second sample ended within 30 ms of a clock change. This supports game-work
bursts as a contributor to the jerky presentation; FPS alone misses it.

The candidate was loaded into fresh, fully verified test copies. No loaded
adapter was overwritten. Its same-scene, host-foreground idle sample displayed
43.95 FPS and advanced 126 shared completed turns in 25.077 seconds, against
86 in 25.075 seconds for the original-adapter RX comparison. Clock changes in
the candidate's separate 20-second sample averaged 207.16/210.00 ms
(guest/host). This is one comparison between separate runs, not a randomized
benchmark or a promise of the same speedup on other machines.

The candidate's additional 25-second phases produced:

| Phase | Displayed FPS | Shared completed turns | CRC mismatches |
| --- | ---: | ---: | ---: |
| Host idle, initial castle view | 43.95 | 126 | 0 |
| Short arrow-input pulses | 42.40 | 143 | 0 |
| Visible intermittent camera drags | 41.86 | 106 | 0 |
| Guest foreground, idle | 45.03 | 78 | 0 |
| Host foreground again, idle | 41.73 | 103 | 0 |

The arrow pulses did not establish sustained camera motion. The drag phase
did visibly change the view. Different views and progressing world state limit
direct FPS comparisons between these phases. No phase contained a captured
frame interval exceeding one second. Displayed FPS here uses positive
`DisplayedTime` values from PID-targeted PresentMon 2.6.0, not its CPU frame-rate
metric. No ETW events were lost; the collector emitted its privilege warning.

Focus is a separate confounder in this local setup. In a bounded read-only
sample, the Ubisoft native network scheduler dispatched about 80 times/second
in the foreground and 16 in the background. Both original clients also use
the same four-core affinity mask. This can constrain the local pair even with
spare overall CPU capacity. The original native latency ring had no known
samples, so there is no defensible ping estimate. Common turns, continuity,
CRC comparisons and connection state are the available network evidence.

Across the candidate world run, 1,623 consecutive shared completed-turn
checksums matched over 366.968 seconds. Both clocks continued with measured
system input-idle reaching 147.828 seconds. No five-second input-idle block was
observed. There were no broker rejections during the measured gameplay; one
was recorded only in the final sample after both processes had exited.

## Source corrections and guards

Creating the cooperative host lobby reset the saved human teams. The original
Start check then refused the otherwise restored save as a same-team room.
`restoreSavedTeams` reapplies only the validated saved team IDs after the
original successful `ChangeSavegame`, with host, session, map and slot-count
guards. AI roles, Ready and world start remain owned by the native mixed-room
loader. The host restored teams I/III and the original world started in the
windowed test. The runtime and panel suite executed 49 tests without skips.

Sparse owned-thread samples in the original run repeatedly reached the shared
NEO comparator and its readable-memory checks. The candidate batches adjacent
native header fields into bounded reads instead of performing a separate
`VirtualQuery` for each field. It keeps executable, object type, registry
generation, inverse binding, player, ownership and parent-chain checks. There
is no cache across calls or turns and no change to ordering keys or simulation
state. A split-region fallback retains readable headers spanning different
page protections and rejects an unreadable page.

The native suite passed 219 shared-policy checks, 42 bounded-read checks with
real page-protection changes, Gold/History bridge ABI checks and intent checks.
The candidate build also passed the bootstrap, NEO option/state, FIFO and local
platform fixtures listed in the receipt. Synthetic checks do not establish
working multiplayer; the real world run above supplies that narrower evidence.

## Follow-up: capture each comparison pair once

The next source candidate removes repeated request capture inside one History
comparison. The ledger captures both original records, validates their complete
registry identities and task headers, and derives the two keys from those fresh
values. Its private key helper reuses only the already captured first node;
parent nodes still undergo the original bounded identity, ownership and cycle
checks. Public request-based entry points still recapture their inputs and now
also require the original record pointer to match. Adjacent consumer fields
are read together. No request, key or permission is cached between comparisons.

The original replay-clock reader and the live-world checks remain. A caller's
stack-local world snapshot can be reused by `Advance`, whose ledger operations
still validate it against the current world after the readiness callback and
clock read. The compiled comparator bridge continues to call the original once
and preserve its registers, flags, floating-point state and error value.

The same synthetic compiled History bridge used 54 readable-region queries
with source commit `300c437` and 26 with the new path, using the fixture's
synthetic clock callback. Both versions passed the same original-call/ABI and
next-call field/intent changes. The updated suite passed 222 shared-policy
checks, including both request and direct-record paths, 57 bounded-read checks,
104 priority/replay cases, and the Gold/History bridge ABI fixtures. The full
candidate's bootstrap, NEO state, FIFO and local-platform fixtures also passed.

The repeat used the same protected copies, unmodified late save, two human
seats, two AI opponents, initial castle view and RX 9070 XT/DXVK path. The new
host's sampled clock changes averaged 191.34 ms, against the previous candidate's
210.00 ms; the guest averaged 190.96 ms against 207.16 ms. The initial
25-second idle sample advanced 132 shared turns, against 126 previously.
These separate single runs suggest a modest simulation improvement, not a
speedup proportional to the synthetic query reduction.

| Follow-up phase | Displayed FPS | Shared completed turns | CRC mismatches |
| --- | ---: | ---: | ---: |
| Host idle, initial castle view | 42.20 | 132 | 0 |
| Intermittent visible camera drags | 41.96 | 135 | 0 |
| Host idle after camera movement | 42.64 | 121 | 0 |
| Guest foreground, idle | 45.30 | 72 | 0 |

The initial same-view displayed FPS did **not** improve over the preceding
43.95 FPS result. The camera phase still contained a 366.96-ms displayed
interval. Later camera positions and world state differ, so these phases are
not a controlled before/after camera benchmark. A three-second sparse thread
sample still included renderer waits, original game code and the comparator;
it does not isolate the next bottleneck. The sample saved only module-relative
code addresses, balanced every brief thread suspension, and was excluded from
the frame-time measurement phases.

The repeat matched 1,684 consecutive shared completed-turn checksums over
368.693 seconds, with input-idle reaching 207.422 seconds and no observed idle
block. There were no broker rejections in the observed active world. One was
recorded after both clients exited. Both exited zero, restoration verified the
profiles/options/assets and retained newer saves, and temporary rule cleanup
reported zero failures and zero active rules. The GPU/desktop slot was then
released for the separate graphics work; no further graphics series was run.

This is a measured reduction in comparison work with a small simulation timing
benefit in this setup. It does not establish smoother camera rendering, resolve
the original reported input-idle block or qualify a production installer.

## Commit triage: the seven days before this investigation

The audit covers 21 November 2026, 20:42 CET through 28 November, 20:42 CET.
There are 152 commits in that interval reachable from the reported rc4.14
source `406186a`; 31 touch the native directory, including laboratory and test
code. Later investigation commits and later On12 work were excluded as causes
of the original report. The histories and affected paths were inventoried,
then the relevant runtime, settings, lease, window and loading diffs inspected.
[Commit identities and CPU comparison](receipts/rc414-idle-commit-triage-20261128.json)

The evidence does **not** identify a proven culprit among those 152 commits.
The strongest source lead for the measured logistics cost is older:

- `6b5b41c` (16 November) introduces the shared guarded binding, ledger and
  comparator component.
- `5f053af` (16 November) wires its installation into runtime `InstallNeo`
  and adds the live-world predicate, while still keeping world execution
  gated. Installation alone is not proof of active gameplay comparison.
- `d0b6798` (16 November) connects fresh original worlds and native turns;
  `7cf193d` (18 November) adds the running room-world controller and its
  `RoomStarted` predicate. `dc17631` (19 November) connects saved room-world
  restoration. These later gates matter for actual gameplay activation.
- `897124e` (18 November) adds deterministic consumer-identity tie-breaking
  and its additional consumer-field reads.

To test whether the comparison cost was newly introduced during the requested
week, the same synthetic compiled History bridge fixture was built against
the core headers from `262c1ea` (19 November, the last ancestor before the
window) and from rc4.14. **Both used 132 readable-region queries per steady
leaf comparison.** Both passed the fixture's original-call/ABI and next-call
field/intent checks. The binding, ledger policy, native clock, FIFO policy and
CPU-affinity source files are byte-identical between those two commits.
These are synthetic work counts, not a historical game-performance benchmark
or a reproduction of the reported hang.

The following newer changes were relevant to inspect:

| Commit | What changed | Relation to the report |
| --- | --- | --- |
| `3ff3296`, 23 November | Adds the optional +400% model-detail-distance step | A possible load amplifier **if selected**. Existing profiles are not all raised to this value. No evidence establishes that the reporter selected it. |
| `472d16f`, 23 November | Adds selectable native D3D9 and Async renderer paths | Can change driver/device behavior when selected. The ordinary DXVK 3.1.1 payload hash stays unchanged. The reporter's active renderer is unknown. |
| `494fe2f`, 24 November | Also strips inherited `DXVK_FILTER_DEVICE_UUID` | Can affect automatic device choice only where that inherited filter mattered. No supplied evidence establishes such an environment on the reporter's PC. |
| `6626582`, 27 November | Moves lobby deadlines and adds a failed-lobby notice | No new input-idle wait in the running-world pump. The notice is armed for failure during connection/admission, rather than normal late gameplay. |
| `0d206e9`, 27 November | Changes Gold guest preparation and roster timing at Start | Setup-path changes; weak fit for a late running History world. |
| `ca5102b`, 27 November | Admits standard-logistics saves and validates replay time at first restoration | The changed restoration branch runs before the resumed world proceeds. The ongoing active-NEO comparison bodies are unchanged. |
| `aa18b92` / `24b8e46`, 26 November | Retain/retry live Windows peer grants through sharing failures | The five-second lease lifetime already existed. An expired stopped lease is not restored by moving the mouse; the similar duration alone is not evidence of this cause. |

The window changes were also inspected. Their new readiness checks are bounded
startup checks; placement preserves `NOACTIVATE`. They do not add a perpetual
mouse-dependent simulation pump. The runtime's 20-ms `SetTimer` integration
originates in `8f520b4` on 16 November and is present before this window as well
as in rc4.14. Its age is established; its correctness under the reporter's
unreproduced condition is not established by this audit.

The many recent On12, supersampling, motion and shader laboratory commits are
poor candidates for a normal rc4.14 installation. The inspected published
package fully verifies, declares `native_graphics` false, and has no On12 or
supersampling payload. In particular, `56d2d80` records accepted recipes behind
the existing qualification gate; it does not activate those laboratory modules
in that package. Optional ReShade/alternate-renderer capabilities are a
separate matter and were not mistaken for native On12 activation.

The older shared NEO integration is therefore the best-supported commit lead
for the **measured comparison overhead**. Optional newer graphics choices
remain possible amplifiers. Neither finding proves the source of the
**input-dependent five-second block**. That attribution still requires an
observable failing condition for a direct before/after comparison; a blind
rollback of the newest lobby or save fix is not justified by these findings.

## Initial-run cleanup and remaining limits

The initial original-adapter RX run ended with two access-violation exit codes
on a normal close. That is recorded separately from the reported idle block.
Following explicit authorization, the candidate used new independent copies;
an initial transfer attempt expired before world start and was not counted as
gameplay verification. Keeping the host foreground for source preparation and
then the guest foreground for receipt allowed the repeat to finish within the
unchanged native timeout.

Both candidate clients exited normally with code zero. The isolated options,
profiles, original adapter/descriptors and interface archive were restored;
newer diagnostic saves were retained. Shared user profiles were unchanged.
The temporary isolation helper reported zero active rules and zero cleanup
failures. No memory-pressure gate was added.

Gold mixed-edition loading of this supplied late save previously diverged at
world start. This candidate has not qualified that case, all three host roles,
the final installed package, another renderer, or the original two-PC setup.
The private candidate hashes must not be admitted as production fingerprints
on the strength of this one History/History test. Original clips and the
reporter's exact GPU/renderer remain unavailable. A future investigation must
first reproduce the input-dependent stop and distinguish its clock/network
behavior; remaining pauses alone do not establish that original cause.
