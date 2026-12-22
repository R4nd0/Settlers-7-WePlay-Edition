# WePlay rc4.20-dev.1 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.19. Der Schwerpunkt ist ein stabilerer offener Raum in **WePlay Online**.

- **Der Raum hält Änderungen während eines Beitritts aus.** Bisher konnte er schließen, wenn der Host einen Computerspieler hinzufügte, während gerade jemand beitrat. Der Platz eines beitretenden Spielers bleibt jetzt für ihn reserviert.
- **Computerspieler auf Platz 2.** Bisher verloren Gäste dadurch den Raum. Das ist behoben, mit der Einschränkung unten.
- **Farbe, Team und Startposition** lassen sich im offenen Raum ändern und sind bei allen Spielern gleich.
- **Ein einzelner Gast beendet den Raum nicht mehr.** Verlässt er den Raum, reagiert er nicht mehr oder schickt er ungültige Daten, bleibt der Raum offen.
- **Volle Lobbys** werden in der Liste als voll angezeigt, auch wenn Computerspieler oder geschlossene Plätze sie füllen.
- **Gold kehrt nach einer Partie ins Hauptmenü zurück** und bleibt nicht mehr auf einer leeren Spielliste stehen.
- **Verschobene Streifen an der Minimap** bei Bildbreiten über 3276 Pixeln sollen behoben sein. Das ist noch nicht im Spiel geprüft.
- **Einmal „Aktualisieren / reparieren“.** Der WePlay-Adapter und das Spielmenü sind neu, deshalb muss jede Spielkopie einmal aktualisiert werden.

Im Spiel geprüft, auf einem PC zwischen Ubisoft History und Steam History: Beitritt, während der Host einen Computerspieler hinzufügt, viele schnelle Änderungen während eines Beitritts mit beiden als Host, erneuter Beitritt sowie Verlassen nach START. Alle Partien liefen ohne Desync.

**Bekannte Grenzen**

- Verlässt einer von mehreren Gästen den Raum, kann auch ein anderer Gast seinen Platz verlieren. Er kann wieder beitreten.
- Sitzt schon vor dem Beitritt ein Computerspieler auf Platz 2, fehlt dem Gast unter Umständen der READY-Knopf. Besetze Platz 2 deshalb erst, wenn alle da sind.
- Spielen Gold und History zusammen, kann ein geänderter Lagerhaus-Auftrag die Partie mit einem Desync beenden.
- Noch nicht im Spiel geprüft: eine ganze Partie mit drei oder mehr Spielern und Gold als Host. Das Laden eines Mehrspieler-Spielstands in WePlay Online folgt im nächsten Development-Stand.

**Alle Spieler in einem WePlay-Online-Raum brauchen rc4.20-dev.1.** Mit rc4.19 kannst du solchen Räumen nicht beitreten. Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.19. The focus is a more stable open room in **WePlay Online**.

- **The room survives changes during a join.** It could close when the host added a computer player while somebody was joining. The seat of a joining player is now kept for them.
- **Computer players on seat 2.** Guests used to lose the room because of this. It is fixed, with the limit below.
- **Colour, team and start position** can be changed in the open room and are the same for every player.
- **A single guest no longer ends the room.** A guest that leaves, stops responding or sends invalid data leaves the room open.
- **Full lobbies** are listed as full, also when computer players or closed seats fill them.
- **Gold returns to the main menu after a match** instead of staying on an empty session list.
- **Displaced strips at the minimap** on pictures wider than 3276 pixels should be fixed. This has not been checked in the game yet.
- **One "Update / repair".** The WePlay adapter and the game menu are new, so every game copy needs one update.

Checked in the game, on one PC between Ubisoft History and Steam History: a join while the host adds a computer player, many quick changes during a join with either as host, joining again, and leaving after START. All matches ran without a desync.

**Known limits**

- When one of several guests leaves the room, another guest can lose their seat too. They can join again.
- If a computer player already sits on seat 2 before the join, the guest may have no READY button. Fill seat 2 only when everybody is there.
- When Gold and History play together, a changed storehouse order can end the match with a desync.
- Not checked in the game yet: a whole match with three or more players, and Gold as host. Loading a multiplayer save in WePlay Online follows in the next Development build.

**Everyone in a WePlay Online room needs rc4.20-dev.1.** You cannot join such rooms with rc4.19. Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (`S7-Supportpaket.zip` mit `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (`S7-Supportpaket.zip` with `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
