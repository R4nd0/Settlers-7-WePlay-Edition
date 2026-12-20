# WePlay rc4.18-dev.18 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.17.

- **Lobby erstellen und beitreten geht schneller, wenn das Spiel auf einer Festplatte liegt.** Beim Erstellen einer WePlay-Online-Lobby hing „Verbinden“ bisher bis zu 40 Sekunden, wenn die Spielkopie auf einer Festplatte lag, die sich im Leerlauf abschaltet. Die meiste Zeit ging für das Lesen der Startdateien von der schlafenden Platte verloren. Jetzt liest der Launcher diese Dateien im Hintergrund vor, solange das Spiel läuft, und hält die Platte wach. Das Spiel hat dabei Vorrang. Auf einer SSD ändert sich kaum etwas.
- **Kein erneutes Aktualisieren der Spielkopie.** Nur der Launcher ändert sich. Spieler mit rc4.18-dev.16, rc4.18-dev.17 und rc4.18-dev.18 können zusammen spielen.

**Bekannte Grenzen:** Spiele, die ohne WePlay Online direkt über die Mehrspieler-Sitzungsliste im LAN erstellt werden, sind auf anderen PCs nicht in dieser Liste zu sehen. Für LAN-Partien die Lobby über WePlay Online erstellen und dort LAN wählen. Der neue Beitritt ist mit der Gold Edition noch nicht im Spiel geprüft. Fehlt die Erlaubnis für die Internetverbindung, musst du das Spiel beenden, sie im Launcher geben und neu starten.

**Alle Spieler in einem Mehrspielerraum sollten dieselbe Version nutzen.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.17.

- **Creating and joining a lobby is faster when the game sits on a hard disk.** Creating a WePlay Online lobby used to hang in "Connecting" for up to 40 seconds when the game copy was on a hard disk that spins down when idle. Most of that time went into reading the start files from the sleeping disk. Now the launcher reads these files ahead in the background while the game runs and keeps the disk awake. The game always comes first. On an SSD little changes.
- **No further update of the game copy.** Only the launcher changes. Players on rc4.18-dev.16, rc4.18-dev.17 and rc4.18-dev.18 can play together.

**Known limits:** Games created directly in the multiplayer session list on LAN, without WePlay Online, are not shown in that list on other PCs. For LAN matches, create the lobby through WePlay Online and choose LAN there. The new join has not been checked in the game with the Gold Edition yet. Without the permission for the Internet connection you have to quit the game, give it in the launcher and start again.

**Everyone in a multiplayer room should use the same version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
