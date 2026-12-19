# WePlay rc4.18-dev.14 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.13.

- **Beitreten, solange der Raum offen ist.** Gäste treten der Lobby bei, sobald der Host seine Karte gewählt hat, und sitzen sofort in seiner Lobby: Platz, Team, Bereit. Der Host muss den Raum nicht mehr schließen, damit die Gäste verbunden werden. Weitere Gäste können nachkommen, bis der Host START drückt.
- **START schließt den Raum.** Mit START nimmt der Raum niemanden mehr auf, dann beginnt die Partie für alle.
- **Ende eines Raums als Zeile in der Lobby.** Verlässt der Host die Lobby oder endet der Raum, steht das als Textzeile in der Lobby. Es öffnet sich kein Windows-Fenster mehr, und das Spiel läuft weiter.
- **Karten mit weniger Plätzen.** Wählt der Host eine Karte mit weniger Plätzen, als er geöffnet hat, können Gäste trotzdem beitreten.
- **Partiebeginn nach dem Beitritt.** Ein Gast beendet den Raum nicht mehr beim Start der Partie, weil die Uhr des Hauptmenüs weiterlief.
- **Lobby erst nach der Kartenwahl in der Liste.** Der Host sieht beigetretene Gäste mit Namen, und die Liste flackert nicht mehr.

**Bekannte Grenzen:** Der neue Beitritt wurde im Spiel mit History-Host und History-Gast über das Internet geprüft, mit der Gold Edition noch nicht. Fehlt die Erlaubnis für die Internetverbindung, musst du das Spiel beenden, sie im Launcher geben und neu starten. Als Gast mit der Gold Edition kann nach einer Lobby ein Neustart von Hand nötig sein; das Spiel sagt es dann. Wird der Launcher eines Hosts hart beendet, bleibt seine Lobby bis zu 45 Sekunden gelistet. Mit On12 kann eine Windows-Sicherheitsabfrage während des Spiels das Spiel beenden. Ein Spiel auf einem zugeordneten Netzlaufwerk ist für den Administrator-Launcher unter Umständen nicht sichtbar.

**Alle Spieler in einem Mehrspielerraum brauchen dieselbe Version.** rc4.18-dev.13 und rc4.18-dev.14 spielen nicht miteinander. Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.13.

- **Join while the room is open.** Guests join the lobby as soon as the host has chosen the map, and they sit in the host's lobby at once: seat, team, Ready. The host no longer has to close the room to connect the guests. More guests can join until the host presses START.
- **START closes the room.** With START the room takes nobody else, then the match begins for everyone.
- **The end of a room is a line in the lobby.** When the host leaves the lobby or the room ends, a line of text in the lobby says so. No Windows dialog opens any more, and the game keeps running.
- **Maps with fewer seats.** When the host picks a map with fewer seats than they opened, guests can still join.
- **Match start after joining.** A guest no longer ends the room at the start of the match because the main menu's clock kept running.
- **Lobby listed only after the map choice.** The host sees joined guests by name, and the list no longer flickers.

**Known limits:** The new join was checked in the game with a History host and a History guest over the Internet, not yet with the Gold Edition. Without the permission for the Internet connection you have to quit the game, give it in the launcher and start again. As a guest with the Gold Edition a manual restart can be needed after a lobby; the game then says so. When a host's launcher is killed, its lobby stays listed for up to 45 seconds. With On12 a Windows security prompt during the game can end the game. A game on a mapped network drive may not be visible to the administrator launcher.

**Everyone in a multiplayer room needs the same version.** rc4.18-dev.13 and rc4.18-dev.14 do not play together. Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
