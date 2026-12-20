# WePlay rc4.18-dev.19 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.18.

- **Die Partie bleibt beim Laden nicht mehr hängen.** Der Launcher des Hosts prüfte die Internetverbindung der Lobby viermal pro Sekunde und startete dafür jedes Mal ein Windows-Hilfsprogramm. War der PC beim Laden der Karte stark ausgelastet, brauchte eine Prüfung zu lange. Dann beendete der Launcher den Raum, und alle Spieler blieben im Ladebildschirm stehen. Jetzt prüft er höchstens alle 2 Sekunden, und eine einzelne zu langsame Prüfung beendet den Raum nicht mehr. Bricht die Verbindung wirklich ab, endet der Raum wie bisher sofort.
- **Kein erneutes Aktualisieren der Spielkopie.** Nur der Launcher ändert sich. Spieler mit rc4.18-dev.16 bis rc4.18-dev.19 können zusammen spielen. Damit eine Partie nicht mehr hängen bleibt, sollte der Host rc4.18-dev.19 haben.

**Bekannte Grenzen:** Spiele, die ohne WePlay Online direkt über die Mehrspieler-Sitzungsliste im LAN erstellt werden, sind auf anderen PCs nicht in dieser Liste zu sehen. Für LAN-Partien die Lobby über WePlay Online erstellen und dort LAN wählen. Der neue Beitritt ist mit der Gold Edition noch nicht im Spiel geprüft. Fehlt die Erlaubnis für die Internetverbindung, musst du das Spiel beenden, sie im Launcher geben und neu starten.

**Alle Spieler in einem Mehrspielerraum sollten dieselbe Version nutzen.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.18.

- **The match no longer hangs while loading.** The host's launcher checked the lobby's Internet connection four times a second and started a Windows helper program for every check. When the PC was very busy loading the map, one check took too long. The launcher then ended the room and every player stayed on the loading screen. Now it checks at most every 2 seconds, and a single slow check no longer ends the room. If the connection really drops, the room still ends at once.
- **No further update of the game copy.** Only the launcher changes. Players on rc4.18-dev.16 to rc4.18-dev.19 can play together. So that a match no longer hangs, the host should run rc4.18-dev.19.

**Known limits:** Games created directly in the multiplayer session list on LAN, without WePlay Online, are not shown in that list on other PCs. For LAN matches, create the lobby through WePlay Online and choose LAN there. The new join has not been checked in the game with the Gold Edition yet. Without the permission for the Internet connection you have to quit the game, give it in the launcher and start again.

**Everyone in a multiplayer room should use the same version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
