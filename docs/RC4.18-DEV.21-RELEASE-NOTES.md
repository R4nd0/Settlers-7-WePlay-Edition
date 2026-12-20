# WePlay rc4.18-dev.21 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.20.

- **Mehr Diagnose im Supportpaket.** Bei Partien zwischen zwei echten PCs blieb ein Spiel nach dem Laden im Ladebildschirm oder in der Lobby stehen, während die Welt im Hintergrund weiterlief. Das Supportpaket enthält jetzt auch die Datei `weplay-online.jsonl`, die Statusmarken des WePlay-Adapters (`native-status.txt`) und eine Grafikübersicht: Qualitätsstufen, Effekte, Detailstufe, Schattenoptionen, Fenstermodus und Auflösung. So lassen sich die Einstellungen beider Spieler vergleichen. Das Paket enthält nur Codes und Zahlen, keine Namen, Grafikkartennamen oder Adressen.
- **Kein erneutes Aktualisieren der Spielkopie.** Nur der Launcher ändert sich. Spieler mit rc4.18-dev.16 bis rc4.18-dev.21 können zusammen spielen.

**Bekannte Grenzen:** Eine öffentliche Partie zwischen zwei echten PCs kann nach dem Laden noch hängen bleiben. Unterschiedliche Qualitätsstufen allein sind laut Labortest nicht die Ursache. Spiele, die ohne WePlay Online direkt über die Mehrspieler-Sitzungsliste im LAN erstellt werden, sind auf anderen PCs nicht in dieser Liste zu sehen. Der neue Beitritt ist mit der Gold Edition noch nicht im Spiel geprüft.

**Alle Spieler in einem Mehrspielerraum sollten dieselbe Version nutzen.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.20.

- **More diagnostics in the support package.** In matches between two real PCs one game stayed on the loading screen or in the lobby after loading, while the world kept running behind it. The support package now also holds `weplay-online.jsonl`, the WePlay adapter's status markers (`native-status.txt`) and a graphics summary: quality levels, effects, detail level, shadow options, window mode and resolution. This lets the settings of both players be compared. The package holds only codes and numbers, no names, graphics card names or addresses.
- **No further update of the game copy.** Only the launcher changes. Players on rc4.18-dev.16 to rc4.18-dev.21 can play together.

**Known limits:** A public match between two real PCs can still hang after loading. Different quality levels alone are not the cause according to the lab test. Games created directly in the multiplayer session list on LAN, without WePlay Online, are not shown in that list on other PCs. The new join has not been checked in the game with the Gold Edition yet.

**Everyone in a multiplayer room should use the same version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
