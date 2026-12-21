# WePlay rc4.18-dev.24 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.23.

- **Der Raum bricht nach dem Beitritt nicht mehr ab.** Trat ein Spieler mit der History Edition über WePlay Online einer Lobby auf einer Karte mit mehr als zwei Plätzen bei, konnte ihn sein eigenes Spiel wieder von seinem Platz nehmen. Der Host beendete den Raum dann nach etwa 10 Sekunden.
- **Der Ladebildschirm bleibt nicht mehr hängen.** Mit dem einfachen Hauptmenü lief die Partie nach dem Start hinter dem Ladebildschirm weiter, ohne dass er sich schloss. Die Korrektur aus rc4.18-dev.22 hat das nicht behoben. Du kannst „Einfaches Menü“ jetzt eingeschaltet lassen.
- **Mehr Diagnose im Supportpaket.** `native-status.txt` nennt jetzt auch, worauf ein beitretendes Spiel wartet und warum ein Partiestart abgelehnt wurde. Die Zeilen enthalten nur Codes, keine Namen oder Adressen.
- **Einmal „Aktualisieren / reparieren“.** Der WePlay-Adapter und das Spielmenü sind neu, deshalb muss jede Spielkopie einmal aktualisiert werden.

Geprüft mit Ubisoft History und Steam History, jede Edition einmal als Host: Beitritt im Spiel, Start, Bauen auf beiden Seiten, kein Desync. Beide Spiele liefen dabei auf einem PC, nicht über das Internet.

**Bekannte Grenzen:** Mit der Gold Edition sind der Beitritt im Spiel und die Weitergabe der Spielerbefehle noch nicht im Spiel geprüft. Spiele, die ohne WePlay Online direkt über die Mehrspieler-Sitzungsliste im LAN erstellt werden, sind auf anderen PCs nicht in dieser Liste zu sehen.

**Alle Spieler in einem Mehrspielerraum müssen dieselbe Version nutzen.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.23.

- **The room no longer drops after the join.** When a player with the History Edition joined a WePlay Online lobby on a map with more than two seats, their own game could take them off their seat again. The host then closed the room after about 10 seconds.
- **The loading screen no longer stays.** With the simple main menu the match ran on behind a loading screen that never closed. The change in rc4.18-dev.22 did not fix this. You can leave "Simple menu" turned on now.
- **More diagnostics in the support package.** `native-status.txt` now also says what a joining game waits for and why the start of a match was refused. The lines hold only codes, no names or addresses.
- **One "Update / repair".** The WePlay adapter and the game menu are new, so every game copy needs one update.

Checked with Ubisoft History and Steam History, each edition once as host: join in the game, start, building on both sides, no desync. Both games ran on one PC, not over the Internet.

**Known limits:** the join in the game and the relay of player commands have not been checked in the game with the Gold Edition yet. Games created directly in the multiplayer session list on LAN, without WePlay Online, are not shown in that list on other PCs.

**Everyone in a multiplayer room must use the same version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
