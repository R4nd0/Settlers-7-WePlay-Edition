# Local sessions: list, create, change, join, leave

How the History Edition asks its online service for matches (`MatchmakingProtocol`) and how the local service answers.
In use for LAN play and for the game's own lobby. The transport and the RPC frame are in [PROTOCOL.md](PROTOCOL.md);
which PCs may talk to the service is in [LAN-AND-INTERNET.md](LAN-AND-INTERNET.md).

Addresses: Ubisoft `Settlers7R.exe` 1.12.1395, preferred base `0x400000`, hash in PROTOCOL.md.
Look-up table: [PROTOCOL-ADDRESSES.md](PROTOCOL-ADDRESSES.md#sessions).

Code: `Source/LocalSession*.cs`, `LocalStormRoute.cs`, `LocalJoinFailureDescription.cs`. Everything lives in memory, nothing
is saved, and names, routes and IDs are never logged.

| Method | Request after the header | Answer after the header |
| --- | --- | --- |
| `SearchSessions_V1` | classes, space, selector, filters, limit | list of sessions, map ID to route list |
| `GetSession_V1` | classes, space, ID | one session, no count |
| `CreateSession_V1` | see below | u32 ID |
| `UpdateSession_V1` | empty class map, space, ID, attributes, member data | nothing |
| `JoinSession_V1` | classes, space, ID, member data | route list, one session |
| `ReportJoinSuccess_V1` | empty class map, space, kind, ID | nothing |
| `ReportJoinFailure_V1` | empty class map, space, kind, ID, text | not answered, only the transport ACK |
| `LeaveSession_V1` | empty class map, space, ID, flag, string | nothing |

"Classes" is the version map with `MatchmakingSession` = 1 and `MatchmakingSessionMember` = 1. An empty answer still has the
frame with the call ID and the method name with `*`. `CreateSession2_V1` and `JoinSession2_V1` are other methods; do not
reuse these parsers for them. Everything unknown is refused without an answer.

## Session search

Request, writer `E53703`..`E53758`:

| Field | Form | Writer |
| --- | --- | --- |
| class versions | map | `E4EB60`, `EB0D00` |
| space | string | `E5372E` |
| selector, `default_query` | string | `E5373A` |
| filters | map string to Variant, at most 64 (our limit) | `E4EAD0` |
| limit | u32 | `E53758` |

The answer is read at `E56170`: a list (u32 count, sessions, `E53DB0`) and a map (u32 count, u32 session ID, string,
`E54960`). An empty list is two zero counts, 82 bytes in all. The map string holds the **game routes** of the host, joined
with `|` (`E4DD30`). Leave it out and the client cannot join; it is no place for other text.

Filter rules of the service (ours, not Ubisoft's): `search_score` is a hint for ranking and is ignored, all other filters
must match type and value exactly, order is by ID. The group search sets `string4` = `Group`.

## Session record and catalogue

`E4F100` reads one session in this order:

| Object | Form | Meaning |
| --- | --- | --- |
| +08 | u32 | session ID |
| +0C | u32 | unknown, sent as 0 |
| +10 | string | unknown, sent empty |
| +18 | u64 | date, unknown which event, sent as 0 |
| +20, +24 | u32 | unknown, sent as 0 |
| +28, +29 | bool | unknown, sent as 0 |
| +2C | list | members: 16-byte profile, u32 state |
| +38 | map string to Variant | attributes |
| +44 | map string to map profile to Variant | data per member |

The zeros are the values of the game's own constructor (`E4D5B0`).

- **Member state:** 2 is the host (`E4E560`; the list takes its first profile, `E4D800`), 3 a joined member (`E4E570`), 0 the
  default. We use 0 for "is joining".
- **Date:** year from bit 26, month 22, day 17, hour 12, minute 6, second 0 (`E66D70`), local time.
- **Attributes that the list needs** (`D48120`..`D48ABE`): `echo_session_guid` (a string; without it the row is skipped),
  `session_descriptor_type` (Variant tag **6**, not 1), `settlers_session_name`, `settlers_map_name`, `settlers_max_slots`,
  `settlers_free_slots`, `settlers_extra_version_number`. An ID and a title alone show no row.

A record that lacks one of them, or an answer over 64 KiB, fails as a whole; nothing is cut off. Private sessions are never
listed. The launcher reads the public rows of its own host as JSON (`LocalSessionPublicStatus.cs`). There a session whose seats are set to 0 of 0 is "started": the lobby does that right before it starts the match.

## Session creation

Writer `E51940`, after an empty class map:

| Field | Form |
| --- | --- |
| space | string |
| attributes | map string to Variant |
| game routes | string, joined with `\|` |
| identifiers | u32 count, 16 bytes each |
| number | u32, meaning unknown (32 on one path) |
| member data | map string to map profile to Variant |
| flag | u8, always 1 on the seen path |

- The third field is the route list of the game (`D433D0`, `E4DE00`), **not** the session title. Never replace it with the
  address of the login connection: the game's own ports would be lost.
- At most 8 sessions, one per connection. IDs count up and are never reused in a run. An identical repeat gets the same ID,
  another content from the same owner is refused.
- A record ends with its owner's connection. Owner is the connection, never a name or profile from the request.
- Menu: the original disables "Create" when the NAT check fails, on the first visit only. Our menu asks
  `Network.IsLoggedIn()` instead and leaves the NAT check on Quickmatch and Join.

## Session updates

Writer `E53B25`; the answer has no values (`E54C50`). An update replaces single keys and keeps the others. It works on a
copy and is taken over only when all of it is valid. Limits: 64 attributes, 64 member groups, 256 members per group,
64 KiB. Owner, space and ID must match.

## Session join

### Before the request

"Join" first runs the job at `ED6700`: login check `ED672C`, then NAT check `ED673B`. The local adapter replaces only this one
call (`QueryLocalSessionJoin`; Steam `ED5E2B`) and only when the local login, the network objects and the thread are right. The
Quickmatch check `ED652C` stays as it is. Before that, a click failed without any request on the wire.

### Request and answer

Request writer `E52010`. The answer (`E55EF0`) is **first a string, then the session**; the body of GetSession alone does not
fit. The string is the route list again: the game takes `Storm` from it (`D476F2`, `D4D170`) and sends its own join request to
the host (`D4781C`, `BABBD0`). That call needs the engine in state 3, otherwise it returns `FFF0BDC0`.

The service checks, in this order: caller registered, member data only about the caller, not already in a session, session
public and in the same space, host route valid, a free seat on the map. Then it reserves the seat and lowers the
shown free seats. A repeat of the same request gets the same seat. A reservation that nobody confirms ends after two
minutes.

### Host route

What a real host sends is not an address with a port:

```
prudp:/RVCID=<n>#Storm=PeerGUID{..}Version{..}Platform{..}Gw{..}Address{ip:port,ip:port}PeerDescriptorBaseEnd{}ProfileID{..}RoutingOption{..}
```

| Trap | Detail |
| --- | --- |
| `#` section | allowed once; its values are in a map of their own (`E5E465`, `E5E665`) |
| RVCID | written as signed number (`E5DB9B`). `-1` and `4294967295` are the same ID |
| Address | the host lists **all** its adapters. The service passes on only those with the address the host is connected from |
| ProfileID | may be empty (`C8FB60`). It is no proof of identity |
| Gw | two known forms without an address: `v(n)t(-)g()` and `v(0)wk(-)` (`B7B017`) |

An unknown form is refused with a fixed reason, `local-join-storm-...` or `local-join-host-route-...`. This is the first
thing to look at when a join fails on a new PC.

### Report after the join

Order of the fields: space, **kind**, session ID. The kind is 0 on this path (`D48A00`); it is not an error code. The first
reading had the two numbers swapped, and every report was refused.

- Success: the member becomes state 3. It proves that the game's own join worked, not that both see each other in the
  lobby.
- Failure: the seat is freed again; a confirmed member stays. The text (`CC5700`) is sorted into fixed groups and never
  logged.

## Session leave

Writer `E52565`; the answer has no values. The host's leave removes the session, a guest's only its seat. Flag and last
string are checked but mean nothing here. A late "leave" cannot hit a new session, because the ID is new. Before this
existed, the host could not open a second lobby: the old one stayed in the list.

## Rules of the original lobby

- The service accepts maps with up to eight seats (`LocalLobbyAdmission.MaximumMembers`). Until rc4.23 it stopped at four:
  the lobby of a larger map was open, but every join ended with `local-join-no-free-slot`.
- Computer players can only be chosen on maps with more than two seats (`hostLobby.lua`, `GetNbPlayerSlots() ~= 2`).
- START wants at least one other person. A match alone against computer players belongs into skirmish.

So a test of the multiplayer start with one person cannot work.

## Login probe

`S7Patcher --local-config-server --local-login-probe` answers login only, `--local-keepalive-probe` also the empty search and
PING, `--local-catalogue-probe` everything on this page; the launcher uses the last one. Limits and lifetimes:
[Lifetime](PROTOCOL.md#lifetime).

## Session display probe

`--local-session-display-probe` is a lab switch: after "leave" it shows the owner its own last session as a row
`Anzeigetest - kein Beitritt`. It excludes the real catalogue. In the lab the row was delivered but **not shown**; the
callback `C9E8E0` has ways to refuse a double or a row of the same connection. So one client can never test the list. Use
two.

## Open

- The fields marked unknown, and the number in "create".
- Ubisoft's rules for ranking and filters.
- Moving a session to another host does not exist.
