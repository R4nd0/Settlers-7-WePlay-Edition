# One-click Join and play-from-the-game: plan (2026-12-08)

Status: plan, nothing implemented. Owner direction of 2026-12-08:

> The player has the launcher, sees the open lobby, clicks Join and that
> actually starts the game for him. Also there is an in-game "WePlay" thing,
> we want to use this, too. In theory, I don't even want all these different
> launch options – just start S7 and then decide inside the game whether solo,
> LAN or WePlay. The launcher's lobby is additional.

Builds on [PUBLIC-CROSSPLAY-LOBBY.md](PUBLIC-CROSSPLAY-LOBBY.md) (crossplay
is the only Internet path, any edition mix) and
[NATIVE-THREE-EDITION-ROOM.md](NATIVE-THREE-EDITION-ROOM.md) (room transport
and native admission).

## What the player sees (target)

| Where | Action | Result |
| --- | --- | --- |
| Launcher | **Start S7** (one main button) | S7 opens to its main menu. Solo, LAN or WePlay is chosen in the game. |
| Launcher, lobby list (extra) | **Join** on an open lobby | S7 starts and the player is in the host's game lobby. Nothing else to click. |
| In game, Multiplayer | **WePlay Online** | Lists the open crossplay lobbies, with **Join** and **Create lobby**. |
| In game, WePlay Online | **Join** | The player is in the host's game lobby. |
| In game, WePlay Online | **Create lobby** | The host's game lobby opens and is listed for everyone. |
| Host's game lobby | Ready, AI, NEO, save, **Start** | As in any original multiplayer lobby. No launcher waiting room. |

The game lobby is the waiting room. Players can join until the host starts
the match. Leaving before the start frees the seat.

## What stands in the way today

1. **The room is fixed before S7 starts.** The launcher builds a
   `RoomBinding` per player (slot, host slot, map, capacity, generation, keys)
   and hands it to the game in its environment at process start
   (`platform_standalone.launch(crossplay=…)`,
   `WEPLAY_CROSSPLAY_ROOM_V2`). The broker (`CrossplayRoomBroker`) takes the
   full list of launches in its constructor and sends the roster only after
   every expected member has authenticated. Nobody can join later.
2. **Every game starts at the host's launcher Start.** `LobbyService` waits for
   Start, then all launchers start S7 together (`next_start`). This is the
   launcher waiting room the owner finds complicated.
3. **The in-game WePlay Online browser uses the old path.** Its Join
   (`tools/game-directory/session_list.lua`) closes S7, the launcher restarts
   it in the host's EasyTier room and the player still picks the LAN game by
   hand. It lists edition-only games, not crossplay lobbies.
4. **Native admission expects the whole roster at once.**
   `RoomLobbyAdmission` exchanges participant metadata after all members are
   present and needs agreement on the map slots before enqueuing member events.

## Plan

Each phase ends with a test gate. Report observed game behaviour separately
from synthetic results, as always.

### Phase 1 – Open rooms (the base; largest part)

Goal: a room starts with the host alone. Members join and leave while the
host's game is in its lobby, until the host starts the match.

- **Broker:** start with the host's launch only. Accept a new member
  (fresh key, next free transport slot) while the room is in the lobby state;
  close admission at the native match start. Send roster changes
  (member added / member left) to every member as a new event kind. Keep all
  existing bounds, authentication and per-member keys.
- **Binding:** a joiner's `RoomBinding` is created at Join time from the
  current roster (its own slot, host slot, map, capacity, generation). The
  host's binding no longer implies the final member count.
- **Native adapters (Gold, Ubisoft History, Steam History):** turn the
  one-shot admission into incremental admission. On "member added": run the
  original participant event for that member, its acknowledgement barrier and
  roster readback, and place it in the next free human map slot. On "member
  left" before the start: the original leave event, seat freed. The started
  roster stays fixed exactly as today (turn routing, CRC, save are unchanged).
- **Lobby service:** `LobbyHost` starts the host's S7 when the lobby is
  created. `LobbyGuest` starts the guest's S7 right after Join. The launcher
  Start button and `next_start` round trip go away; the in-game Start is the
  only Start.
- **Reload:** the host loads the save in the game lobby; players who are in the
  room get the save as today. A new room generation is only needed after the
  match ends.

Gate: unit tests for broker and lobby; loopback lab (T5 style) with late
joins in every order – each edition as host, guests arriving one by one, a
guest leaving and another taking the seat, then save and reload with matching
checksums.

### Phase 2 – One-click Join in the launcher

- Join in the lobby list = EasyTier consent (first time) → join the lobby →
  S7 starts in the host's game lobby. No waiting-room screen; the launcher
  shows only progress and a Leave button while S7 runs.
- **Öffentliches Spiel anbieten** = create the lobby and start the host's S7
  straight into its game lobby.

Gate: launcher self-test; T9 over EasyTier (host on this PC, guest in Windows
Sandbox or the second PC).

### Phase 3 – WePlay Online in the game

- The existing in-game **WePlay Online** button lists crossplay lobbies
  (same rules as the launcher list: only crossplay rows are joinable).
- **Join** and **Create lobby** in the game call the launcher backend over the
  existing local bridge (fixed commands, nonce, rate limit; no secrets in Lua).
- Remove the old "restart, then pick the LAN game" text and path.

Two ways to get the joining S7 into the room (decision needed, see below):

- **3a – Restart (smaller):** the game closes and the launcher starts it
  again straight into the host's lobby (one loading screen; no manual steps).
- **3b – Late binding (bigger):** the running S7 receives its room binding
  from the launcher through the local bridge instead of the environment, so
  no restart. Needs the adapters to set up the room transport after process
  start, under the same image/ABI guards.

Gate: in-game join and create on each edition, observed in the game.

### Phase 4 – Launcher reduced to "Start S7"

- Home page: one main **Start S7** button. The Solo/LAN/Internet cards go away;
  LAN and WePlay are chosen in the game's Multiplayer menu.
- The lobby list stays as an extra tab. Graphics, updates and help stay.
- LAN: the game's own LAN browser needs the LAN room (`lan_hub`) running.
  Either start it with every **Start S7**, or start it from an in-game LAN
  entry through the bridge. Decide after phase 3.

Gate: launcher self-test, T4 upgrade test, release tests per the release skill.

### Clean-up after phase 4

Remove the backend actions that are no longer reachable: `internet-create`,
`internet-join`, `directory-join`, Discord publishing of lobbies, the launcher
waiting-room UI and the old in-game restart path.

## Risks

- **Native incremental admission** is the hard part. Each edition's original
  lobby must accept a participant event while it already has members, with the
  same guards as today. It needs fresh lab evidence on all three editions.
- **EasyTier consent and UAC** at the first Join cannot be skipped; it stays
  one dialog per copy.
- **Late leave and rejoin** during the lobby must not leave stale native
  routes. The started roster must still be exactly the native one.
- **Release gates:** T5 and T9 must be rerun with late joins; the existing
  "all members at once" evidence does not cover it.

## Decisions needed from the owner

1. In-game Join: **3a restart** first (smaller) or go straight to **3b late
   binding** (no restart, bigger)?
2. Map choice: in the game lobby only (as in normal S7), or still also in the
   launcher when offering a lobby?
3. LAN in phase 4: start the LAN room with every **Start S7**, or only when LAN
   is chosen in the game?
4. Order: phase 1 to 4 as listed, or phase 3 (in-game list) earlier with the
   current waiting room as a stopgap?
