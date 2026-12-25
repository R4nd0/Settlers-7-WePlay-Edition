# The public lobby service

One small server holds the list of open games and passes invitations on. It never carries game data. Current state: in use
for WePlay Online; the lobbies in the list are crossplay rooms of the launcher
([PUBLIC-CROSSPLAY-LOBBY.md](../PUBLIC-CROSSPLAY-LOBBY.md)).

Code: `tools/discord-worker` (server, Cloudflare Worker with a D1 database), `tools/installer/game_directory.py`,
`public_directory.py`, `crossplay_directory.py` (launcher), `ingame_directory.py` with `native/game_directory_bridge.inc` (game).

## Public lobby service

Address: `https://weplay-multiplayer.weplay-community.workers.dev`, set in `tools/installer/directory-service.json`. State:
`/health`. It runs on the free plan. Setup, secrets and deployment: [operator's README](../../tools/discord-worker/README.md).

- No account is needed to host, to look or to join. Discord is only an extra.
- **Discord:** only a launcher that was linked with `/weplay-hilfe` may post there. The answer of the bot is seen by the one
  who asked. A room secret is never posted in a channel. Games of unlinked hosts are not on the Discord board. The current
  launcher no longer offers Discord posts for crossplay lobbies.
- **Bounds:** a modified launcher can report a false title or seat number. The limits below keep the service small; they do
  not prove what a client says.
- Before a new Worker is deployed, all migrations in `migrations/` must be applied, in order: `0001_directory`,
  `0002_join_directory`, `0003_public_hosts`, `0004_public_source`. A deployment needs the owner.
- Keep account IDs, database ID and personal host names out of the repository.
- If the address changes, the interaction address at Discord must change too, and linked launchers need a new code.

| Limit | Value |
| --- | --- |
| hosts at the same time | 64 (`directory_full` after that) |
| hosts from one network (IPv4 address or IPv6 /64) | 6, and 6 new ones per minute |
| a host's permission without renewal | 5 min |
| a host's lease | 35 s |
| rows in one answer | 128 |
| open join requests | 64, 45 s each |
| join requests from one network | 12 per minute |

The network of a host is kept only as a keyed hash for a short time. Once a minute the service removes what has run out. The
launcher reports an unchanged lobby every 80 s; a report ends after 180 s. It asks for waiting guests every 2.5 s
in the first five minutes, then every 5 s, after 30 minutes every 10 s.

## Shared game directory

### Routes

| Route | Who and what |
| --- | --- |
| `GET /v1/directory/games` | everybody: the list |
| `POST /v1/directory/register` | host: get or renew a permission |
| `POST`, `PUT`, `DELETE /v1/directory/report` | host: title, state, seats of the own game |
| `PUT`, `DELETE /v1/directory/host` | host: lease, ask for guests, take back |
| `PUT /v1/directory/host/<run>/requests/<id>` | host: encrypted answer or refusal |
| `POST /v1/directory/join` | guest: ask to join |
| `GET`, `DELETE /v1/directory/join/<id>` | guest, with its own token: fetch and remove the answer |

A row holds: a derived game ID, title, state, seats, content ID, network revision (7), version and end time. It never holds an
address, a room secret, an invitation or the owner's ID. The content ID of a crossplay lobby is the catalogue digest, so old
launchers show it as another version. The server treats it as 64 characters without meaning.

### How a guest gets in

1. The guest makes an RSA-3072 key pair and a token for this one request.
2. The server stores the public key, a challenge and the hash of the token, and hands the request to the host of this game.
3. The host checks that its lobby is still open and has a seat. It encrypts the invitation with AES-256-GCM and the AES key
   with RSA-OAEP (SHA-256). Request, game, challenge and end time are bound in as additional data.
4. The guest checks them and looks at the list once more before it connects.
5. Fetching removes the answer. The server only ever holds the encrypted form.

A held seat here is no seat in the game; the lobby decides. Anything old, closed, full or not matching is refused.
Keys and invitations go between launcher and helper through pipes, never through arguments or logs.

### The list inside the game

The launcher writes the list as plain data into `LocalData`; the game reads at most 32 KiB of it. Titles are text and are never
run as Lua. The click goes back through a file with a nonce of this start. The game's thread and its callback are checked;
other console calls are passed on unchanged. Ubisoft and Steam have separate addresses. State lines and requests of today:
[CROSSPLAY-USABILITY-PLAN.md](../CROSSPLAY-USABILITY-PLAN.md), "Stage 2 design".

The adapter needs `-GameDirectory` in `native/build.ps1`.

### What was seen

Two real games on one PC: the lobby of the first was in the list of the second, through the real service; the encrypted
invitation arrived, two EasyTier processes connected, and both players sat in the lobby. The game data went over loopback
there. A complete path between two home networks is not covered by this.

Tests: `tools/discord-worker/tests` (routes, limits, a run with the real `workerd` and two independent crypto clients).
