# WePlay rc4.18-dev.8 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.7 und bringt einen **vereinfachten Launcher** und eine **gemeinsame Lobby für LAN und öffentliche Spiele**.

- **Launcher mit drei Reitern und einem Start.** Start, Einstellungen, Hilfe. Es gibt nur noch einen Knopf „S7 starten“. Einzelspieler, LAN und „WePlay Online“ wählst du im Spiel. Grafik, Netzwerk, Updates und Community liegen unter Einstellungen.
- **Eine gemeinsame Lobby-Liste.** LAN-Spiele im selben Netz und öffentliche Spiele erscheinen zusammen, jede Zeile mit der Art `[LAN]` oder `[Oeffentlich]`.
- **Erstellen: LAN oder Öffentlich.** LAN braucht kein EasyTier und keine Internet-Zustimmung.
- **Die Karte gibt die Plätze vor.** Beim Erstellen wählst du zuerst die Karte, ihre Spielerzahl sind die Plätze. In dieser Version schließt der Host Plätze über die Kartenwahl, nicht im Lobby-Bildschirm.
- **Gold im öffentlichen Raum und im Spiel:** „WePlay Online“ funktioniert auch bei Gold ohne Neustart.
- **Fehlerbehebung:** Bei Ubisoft und Steam, vom Launcher gestartet, konnte das Erstellen oder Beitreten aus dem laufenden Spiel an einer Sperrdatei scheitern (seit rc4.18-dev.7). Das ist behoben.

**Bekannte Grenzen:** LAN-Lobbys sind nur im Lab über Loopback geprüft, nicht mit echtem Adapter, UDP-Broadcast und Windows-Firewall. Die Listenzeile zeigt die Plätze der Karte, nicht was der Host später schließt.

**Alle Spieler in einem Mehrspielerraum brauchen dieselbe Spielversion.** rc4.18-dev.7 und rc4.18-dev.8 passen nicht zusammen. Schließe Siedler 7 vor dem Update.

## English

This is a pre-release on the **Development** channel. It contains everything from rc4.18-dev.7 and brings a **simplified launcher** and a **shared lobby for LAN and public games**.

- **Launcher with three tabs and one start.** Start, Settings, Help. There is one "S7 starten" button; single player, LAN and "WePlay Online" are chosen in the game. Graphics, network, updates and community moved to Settings.
- **One shared lobby list.** LAN games on the same network and public games appear together, each row marked `[LAN]` or `[Public]`.
- **Create: LAN or Public.** LAN needs no EasyTier and no Internet consent.
- **The map decides the seats.** When creating, you pick the map first; its player count is the seats. In this version the host closes seats by the map choice, not on the lobby screen.
- **Gold in public rooms and in the game:** "WePlay Online" also works for Gold without a restart.
- **Fix:** on Ubisoft and Steam started from the launcher, creating or joining from the running game could fail on a lock file (since rc4.18-dev.7). Fixed.

**Known limits:** LAN lobbies were verified in the lab over loopback only, not with a real adapter, UDP broadcast and the Windows firewall. The list row shows the map's seats, not what the host closes later.

**Everyone in a multiplayer room needs the same game version.** rc4.18-dev.7 and rc4.18-dev.8 do not work together. Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
