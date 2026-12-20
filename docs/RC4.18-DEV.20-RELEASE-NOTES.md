# WePlay rc4.18-dev.20 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.19.

- **Diagnose für hängende oder abgebrochene Partien.** Zwischen zwei PCs im selben Heimnetz blieben beide Spiele nach dem Laden stehen. Über einen Handy-Hotspot endete der Raum kurz nach dem Start. Der Launcher des Hosts schreibt jetzt in die Datei `weplay-online.jsonl` der Spielkopie, warum der Raumdienst eine Verbindung trennt und wie viele Nachrichten in jede Richtung laufen. Die Datei enthält nur Codes und Zahlen, keine Namen oder Adressen.
- **Kein erneutes Aktualisieren der Spielkopie.** Nur der Launcher ändert sich. Spieler mit rc4.18-dev.16 bis rc4.18-dev.20 können zusammen spielen. Für die Diagnose sollte der Host rc4.18-dev.20 haben.

**Bekannte Grenzen:** Eine öffentliche Partie zwischen zwei PCs im selben Heimnetz bleibt nach dem Laden noch stehen. Spiele, die ohne WePlay Online direkt über die Mehrspieler-Sitzungsliste im LAN erstellt werden, sind auf anderen PCs nicht in dieser Liste zu sehen. Der neue Beitritt ist mit der Gold Edition noch nicht im Spiel geprüft.

**Alle Spieler in einem Mehrspielerraum sollten dieselbe Version nutzen.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.19.

- **Diagnostics for matches that hang or end.** Between two PCs in the same home network both games stopped after loading. Over a phone hotspot the room ended shortly after the start. The host's launcher now writes to the game copy's `weplay-online.jsonl` why the room service closes a connection and how many messages go each way. The file holds only codes and numbers, no names or addresses.
- **No further update of the game copy.** Only the launcher changes. Players on rc4.18-dev.16 to rc4.18-dev.20 can play together. For the diagnostics the host should run rc4.18-dev.20.

**Known limits:** A public match between two PCs in the same home network still stops after loading. Games created directly in the multiplayer session list on LAN, without WePlay Online, are not shown in that list on other PCs. The new join has not been checked in the game with the Gold Edition yet.

**Everyone in a multiplayer room should use the same version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
