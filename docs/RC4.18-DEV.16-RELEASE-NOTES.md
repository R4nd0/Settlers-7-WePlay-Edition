# WePlay rc4.18-dev.16 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.15.

- **Zwei WePlay-PCs im selben Netz.** Beim Start von Siedler 7 hat sich der Launcher bisher an den lokalen Sitzungsdienst eines anderen WePlay-PCs im Netz gehängt. Das Spiel des einen PCs hat seine Sitzungen dann auf dem anderen PC angelegt. Erstellte dieser PC eine WePlay-Online-Lobby, konnte das Erstellen der Partie fehlschlagen, und das Spiel stürzte ab, sobald ein Mitspieler beitrat. Jetzt nutzt jeder PC nur seinen eigenen Dienst. WePlay-Lobbys im LAN und im Internet haben ihre eigenen Dienste und funktionieren wie bisher.
- **Andere Versionen im Netz blockieren den Start nicht mehr.** Läuft auf einem anderen PC im Netz eine andere WePlay-Version, startet Siedler 7 trotzdem.

**Bekannte Grenzen:** Spiele, die ohne WePlay Online direkt über die Mehrspieler-Sitzungsliste im LAN erstellt werden, sind auf anderen PCs nicht mehr in dieser Liste zu sehen. Für LAN-Partien die Lobby über WePlay Online erstellen und dort LAN wählen. Der neue Beitritt ist mit der Gold Edition noch nicht im Spiel geprüft. Fehlt die Erlaubnis für die Internetverbindung, musst du das Spiel beenden, sie im Launcher geben und neu starten.

**Alle Spieler in einem Mehrspielerraum sollten dieselbe Version nutzen.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.15.

- **Two WePlay PCs in one network.** When Settlers 7 started, the launcher used to attach to the local session service of another WePlay PC in the network. One PC's game then created its sessions on the other PC. When that PC created a WePlay Online lobby, creating the match could fail, and the game crashed as soon as a player joined. Now every PC uses only its own service. WePlay lobbies on LAN and on the Internet have their own services and work as before.
- **Other versions in the network no longer block the start.** Settlers 7 starts even when another PC in the network runs a different WePlay version.

**Known limits:** Games created directly in the multiplayer session list on LAN, without WePlay Online, are no longer shown in that list on other PCs. For LAN matches, create the lobby through WePlay Online and choose LAN there. The new join has not been checked in the game with the Gold Edition yet. Without the permission for the Internet connection you have to quit the game, give it in the launcher and start again.

**Everyone in a multiplayer room should use the same version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
