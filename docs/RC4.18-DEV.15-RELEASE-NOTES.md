# WePlay rc4.18-dev.15 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.14.

- **Lobbyname mit Spiel-ID, Host und Karte.** Eine Lobby steht jetzt als `4E4E - Hostname - Monhaim Valley` in der Liste. Die Karte erscheint, sobald der Host sie im Spiel gewählt hat. Ein selbst eingegebener Lobbyname im Launcher hat weiter Vorrang. Der Spielername des Hosts ist damit öffentlich in der Liste zu sehen.
- **Lobby erstellen und beitreten geht schneller.** Beim Klick auf „Lobby erstellen“ oder „Beitreten“ wurden alle Crossplay-Spieldateien (rund 6 GB) zweimal komplett gelesen, obwohl der Launcher sie beim Spielstart schon geprüft hatte. Jetzt werden nur noch Dateien gelesen, die sich seit dem Spielstart geändert haben (Größe, Änderungszeit oder Datei-ID). Auf langsamen Laufwerken dauerten „Spieldateien werden geprüft“ und „Verbindung wird aufgebaut“ bisher jeweils über eine Minute.
- **Protokoll für WePlay Online.** Jeder Schritt beim Erstellen und Beitreten, jeder Fehlercode und der Grund, warum ein Raum endete, stehen jetzt in `LocalData\weplay-online.jsonl` der Spielkopie. Die Datei enthält nur Zustände und Codes, keine Namen, Titel oder Adressen. Sie hilft bei der Fehlersuche, wenn ein Beitritt scheitert.

**Bekannte Grenzen:** Wie in rc4.18-dev.14 ist der neue Beitritt mit der Gold Edition noch nicht im Spiel geprüft. Ein Beitritt eines zweiten Spielers endete in einem Test mit „Der Raum wurde beendet“; die Ursache ist noch offen, das neue Protokoll soll sie zeigen. Fehlt die Erlaubnis für die Internetverbindung, musst du das Spiel beenden, sie im Launcher geben und neu starten. Wird der Launcher eines Hosts hart beendet, bleibt seine Lobby bis zu 45 Sekunden gelistet.

**Alle Spieler in einem Mehrspielerraum sollten dieselbe Version nutzen.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.14.

- **Lobby name with game ID, host and map.** A lobby is now listed as `4E4E - Host name - Monhaim Valley`. The map appears once the host has chosen it in the game. A lobby name typed in the launcher still takes priority. The host's player name is therefore publicly visible in the list.
- **Creating and joining a lobby is faster.** A click on "Create lobby" or "Join" read all crossplay game files (about 6 GB) twice, although the launcher had already checked them at game start. Now only files that changed since the game start (size, modification time or file ID) are read. On slow drives "Checking the game files" and "Connecting" each took over a minute before.
- **WePlay Online log.** Every step of creating and joining, every failure code and the reason a room ended are now written to `LocalData\weplay-online.jsonl` of the game copy. The file holds states and codes only, no names, titles or addresses. It helps to find out why a join failed.

**Known limits:** As in rc4.18-dev.14, the new join has not been checked in the game with the Gold Edition yet. In one test a second player's join ended with "the room ended"; the cause is still open, and the new log is meant to show it. Without the permission for the Internet connection you have to quit the game, give it in the launcher and start again. When a host's launcher is killed, its lobby stays listed for up to 45 seconds.

**Everyone in a multiplayer room should use the same version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
