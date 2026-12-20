# WePlay rc4.18-dev.17 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.16.

- **Siedler 7 startet auch bei wenig freiem Arbeitsspeicher.** Bisher hat der Launcher den Start verweigert, wenn weniger als 4 GiB Arbeitsspeicher frei waren, auch wenn Windows noch viel Platz in der Auslagerungsdatei hatte. Jetzt verweigert er den Start nur noch, wenn Windows insgesamt höchstens 1 GiB Speicherspielraum meldet. Das gilt für Gold, Ubisoft History und Steam History.
- **Spielkopie einmal aktualisieren.** Nach dem Update zeigt der Launcher einmal die Einrichtung. Ein Klick auf „Aktualisieren / reparieren“ aktualisiert die Startdateien deiner Spielkopie, die Spieldaten bleiben. Spieler mit rc4.18-dev.16 und rc4.18-dev.17 können weiter zusammen spielen.

**Bekannte Grenzen:** Spiele, die ohne WePlay Online direkt über die Mehrspieler-Sitzungsliste im LAN erstellt werden, sind auf anderen PCs nicht in dieser Liste zu sehen. Für LAN-Partien die Lobby über WePlay Online erstellen und dort LAN wählen. Der neue Beitritt ist mit der Gold Edition noch nicht im Spiel geprüft. Fehlt die Erlaubnis für die Internetverbindung, musst du das Spiel beenden, sie im Launcher geben und neu starten.

**Alle Spieler in einem Mehrspielerraum sollten dieselbe Version nutzen.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.16.

- **Settlers 7 starts with little free memory.** The launcher used to refuse the start with less than 4 GiB of free memory, even when Windows still had plenty of room in the page file. Now it refuses only when Windows reports at most 1 GiB of memory headroom in total. This applies to Gold, Ubisoft History and Steam History.
- **Update the game copy once.** After the update the launcher shows its setup once. One click on “Update / repair” refreshes the start files of your game copy; the game data stays. Players on rc4.18-dev.16 and rc4.18-dev.17 can still play together.

**Known limits:** Games created directly in the multiplayer session list on LAN, without WePlay Online, are not shown in that list on other PCs. For LAN matches, create the lobby through WePlay Online and choose LAN there. The new join has not been checked in the game with the Gold Edition yet. Without the permission for the Internet connection you have to quit the game, give it in the launcher and start again.

**Everyone in a multiplayer room should use the same version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
