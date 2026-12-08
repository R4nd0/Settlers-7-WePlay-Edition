# Launcher game paths and Internet lobbies

The launcher presents up to three cards on its start page (Solo, LAN and
Internet; Gold shows LAN only when the edition supports it). Since the
crossplay-only change after rc4.18, Internet play is the public crossplay lobby
alone; the former Private Internet card and tab are removed (owner decision,
2026-12-08). Each entire card is a keyboard-accessible button with a readable
title, a distinct symbol, features and a specific action. Color is an additional
cue, not the only distinction.

| Game path | Main symbol | Features and action |
| --- | --- | --- |
| Solo | One player | Campaign, AI and map editor; starts the existing solo path. |
| LAN | Connected PCs | Same home network and automatic group discovery; opens LAN play. |
| Internet (crossplay) | Globe with players | EasyTier, any edition mix; opens the public crossplay lobby. |

The Internet card shows the embedded EasyTier symbol beside its name.
Discord is not the game transport or a requirement for joining. Symbol
provenance is recorded in
[`assets/integrations/README.md`](../assets/integrations/README.md).

On short windows the cards use a compact layout that retains all symbols,
titles, both feature rows and actions above the fold at the tested 880-by-620
minimum window size. Longer summaries remain in each card's accessible
description and the destination pages. Other home-page content can scroll when
screen space is limited. The full layout adds explanatory summaries. Both
layouts support German and English.

**Public lobby** lists crossplay lobbies and provides hosting (player name and
map) and joining. Any edition hosts, any mix joins; the host starts from the
waiting room once two to four players are present. Listings from another
release (for example an older edition-only game) show as "Different WePlay
version" and cannot be joined. Hosting needs no Discord account, and crossplay
lobbies are not announced on Discord. Connections keep their progress, waiting
room and leave controls on this tab.

Both flows retain the EasyTier explanation and explicit consent before each
new room connection. Listing game metadata does not itself join a virtual
network. Leaving while S7 is running still requires the regular game shutdown.

A public directory for everyone does not require one shared EasyTier network
for every match. The existing design keeps a common metadata directory and
automatically joins the host's bounded room after a player chooses a match.
Per-room isolation and the existing restrictive network policy are retained;
this UI change does not widen peer access or deploy a global shared network.

The RC3.14 directory configuration points to the centrally operated neutral
community service. Opening the public tab fetches its game metadata; the visible
list refreshes every 15 seconds and keeps the selected game when still present.
Readers need no linking code. Explicit directory/join codes remain available for
older clients and alternative configured directories. Published RC3.13 packages
still have no automatic default. Service deployment, the one-time address and
publisher-grant migration, and actual two-client test limits are recorded in
[public service operations](PUBLIC-LOBBY-SERVICE.md).

The offscreen WinForms self-test verifies the four cards, their navigation to
LAN/private/public pages without joining a network, text fit and accessible
button semantics. It also checks that all four cards remain within the home
viewport at the minimum window size. These are UI fixture checks; they do not
establish a live multiplayer connection. The deployed service and actual native
client checks are separately documented.
