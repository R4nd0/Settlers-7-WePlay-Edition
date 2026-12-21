# WePlay rc4.18-dev.23 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.22.

- **Diagnose für abbrechende Räume.** Bei Partien zwischen zwei echten PCs brach der Raum etwa 10 Sekunden nach dem Beitritt ab. Der WePlay-Adapter schreibt den ersten Abbruch einer Partie jetzt als eine Zeile aus Zahlen in die Datei `native-status.txt`: die Stelle im Adapter, den Stand der Raumkonfiguration und wie lange sie lief. Die Datei steckt schon im Supportpaket. Die Zeile enthält nur Codes, keine Namen oder Adressen. Gilt für Gold und History.
- **Einmal „Aktualisieren / reparieren“.** Der WePlay-Adapter ist neu, deshalb muss jede Spielkopie einmal aktualisiert werden. Für die Diagnose sollten alle Spieler rc4.18-dev.23 nutzen.

**Bekannte Grenzen:** Der Raum bricht kurz nach dem Beitritt ab, wenn der beitretende Spieler das einfache Hauptmenü nutzt. Als Umgehung im Launcher beim beitretenden PC „Einfaches Menü“ ausschalten. Spiele, die ohne WePlay Online direkt über die Mehrspieler-Sitzungsliste im LAN erstellt werden, sind auf anderen PCs nicht in dieser Liste zu sehen. Mit der Gold Edition sind der neue Beitritt und die Weitergabe der Spielerbefehle noch nicht im Spiel geprüft.

**Alle Spieler in einem Mehrspielerraum sollten dieselbe Version nutzen.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.22.

- **Diagnostics for dropping rooms.** In matches between two real PCs the room dropped about 10 seconds after the join. The WePlay adapter now writes the first failure of a match as one line of numbers to `native-status.txt`: the place in the adapter, the state of the room configuration and how long it ran. The support package already holds that file. The line holds only codes, no names or addresses. Applies to Gold and History.
- **One "Update / repair".** The WePlay adapter is new, so every game copy needs one update. For the diagnostics every player should use rc4.18-dev.23.

**Known limits:** the room drops shortly after the join when the joining player uses the simple main menu. As a workaround, turn off "Simple menu" in the launcher of the joining PC. Games created directly in the multiplayer session list on LAN, without WePlay Online, are not shown in that list on other PCs. The new join and the relay of player commands have not been checked in the game with the Gold Edition yet.

**Everyone in a multiplayer room should use the same version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
