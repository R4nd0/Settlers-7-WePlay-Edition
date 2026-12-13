# WePlay rc4.18-dev.9 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.7 und rc4.18-dev.8 (dev.8 ist ersetzt, siehe unten) und bringt einen **vereinfachten Launcher** und eine **gemeinsame Lobby für LAN und öffentliche Spiele**.

- **Wichtige Korrektur gegenüber dev.8:** In dev.8 fehlten zwei Programmdateien (`crossplay_late_join.py`, `crossplay_lan.py`). Dadurch beendete sich das Spiel direkt nach dem Start über „S7 starten“. Das ist behoben. Wer dev.8 installiert hat, aktualisiert einfach auf dev.9.
- **Launcher mit drei Reitern und einem Start.** Start, Einstellungen, Hilfe. Es gibt nur noch einen Knopf „S7 starten“. Einzelspieler, LAN und „WePlay Online“ wählst du im Spiel. Grafik, Netzwerk, Updates und Community liegen unter Einstellungen.
- **Eine gemeinsame Lobby-Liste.** LAN-Spiele im selben Netz und öffentliche Spiele erscheinen zusammen, jede Zeile mit der Art `[LAN]` oder `[Oeffentlich]`.
- **Erstellen: LAN oder Öffentlich.** LAN braucht kein EasyTier und keine Internet-Zustimmung.
- **Die Karte gibt die Plätze vor.** Beim Erstellen wählst du zuerst die Karte, ihre Spielerzahl sind die Plätze. In dieser Version schließt der Host Plätze über die Kartenwahl, nicht im Lobby-Bildschirm.
- **Alle neun Raumkarten starten.** Räume auf Karten mit zwei oder drei Spielern scheiterten beim Start des Hosts an einer festen Annahme von vier Spielern. Das ist behoben. Im Labor geprüft (Steam und Ubisoft in beiden Rollen, zwei Menschen, übrige Plätze mit Computerspielern).
- **Deine Spielkopie wird einmal neu vorbereitet.** Der Spieladapter hat sich geändert; der Launcher baut deine Kopie beim ersten Start nach dem Update einmal neu auf.
- **Gold im öffentlichen Raum und im Spiel:** „WePlay Online“ funktioniert auch bei Gold ohne Neustart.
- **Fehlerbehebung:** Bei Ubisoft und Steam, vom Launcher gestartet, konnte das Erstellen oder Beitreten aus dem laufenden Spiel an einer Sperrdatei scheitern (seit rc4.18-dev.7). Das ist behoben.

**Bekannte Grenzen:** LAN-Lobbys sind nur im Lab über Loopback geprüft, nicht mit echtem Adapter, UDP-Broadcast und Windows-Firewall. Die Listenzeile zeigt die Plätze der Karte, nicht was der Host später schließt. Der Gold-Adapter mit dem Fix ist gebaut, aber bis zur Abnahme in keinem Spiel getestet. Übereinstimmende Spielzüge (Prüfsummen) im Raum wurden im Labor nicht gemessen. Räume mit drei oder mehr Menschen und der Weg über den Launcher (Liste, Erstellen, Beitreten) sind nur durch die Abnahme geprüft. Die Lobby füllt eine Karte mit so vielen Menschen, wie sie Plätze hat; Computerspieler anstelle fehlender Menschen sind in dieser Version nicht möglich.

**Alle Spieler in einem Mehrspielerraum brauchen dieselbe Spielversion.** rc4.18-dev.7 und rc4.18-dev.9 passen nicht zusammen. Schließe Siedler 7 vor dem Update.

## English

This is a pre-release on the **Development** channel. It contains everything from rc4.18-dev.7 and rc4.18-dev.8 (dev.8 is superseded, see below) and brings a **simplified launcher** and a **shared lobby for LAN and public games**.

- **Important fix over dev.8:** dev.8 shipped without two program files (`crossplay_late_join.py`, `crossplay_lan.py`), so the game exited right after starting from "S7 starten". Fixed. If you installed dev.8, just update to dev.9.
- **Launcher with three tabs and one start.** Start, Settings, Help. There is one "S7 starten" button; single player, LAN and "WePlay Online" are chosen in the game. Graphics, network, updates and community moved to Settings.
- **One shared lobby list.** LAN games on the same network and public games appear together, each row marked `[LAN]` or `[Public]`.
- **Create: LAN or Public.** LAN needs no EasyTier and no Internet consent.
- **The map decides the seats.** When creating, you pick the map first; its player count is the seats. In this version the host closes seats by the map choice, not on the lobby screen.
- **All nine room maps start.** Rooms on two- and three-player maps failed at the host's start because of a hard-coded four-player assumption. Fixed. Checked in the lab (Steam and Ubisoft in both roles, two humans, the other seats played by computer players).
- **Your game copy is prepared once more.** The game adapter changed; the launcher rebuilds your copy once at the first start after the update.
- **Gold in public rooms and in the game:** "WePlay Online" also works for Gold without a restart.
- **Fix:** on Ubisoft and Steam started from the launcher, creating or joining from the running game could fail on a lock file (since rc4.18-dev.7). Fixed.

**Known limits:** LAN lobbies were verified in the lab over loopback only, not with a real adapter, UDP broadcast and the Windows firewall. The list row shows the map's seats, not what the host closes later. The Gold adapter with the fix is built but not tested in any game until the acceptance. Matching game turns (checksums) in a room were not measured in the lab. Rooms with three or more humans and the launcher path (list, create, join) are verified only by the acceptance. The lobby fills a map with as many humans as it has seats; computer players in place of missing humans are not possible in this version.

**Everyone in a multiplayer room needs the same game version.** rc4.18-dev.7 and rc4.18-dev.9 do not work together. Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
