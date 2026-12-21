# WePlay rc4.18-dev.22 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.21.

- **Hängender Ladebildschirm behoben.** Mit dem einfachen Hauptmenü (ohne 3D-Welt) blieb ein Spiel nach dem Start einer öffentlichen Partie im Ladebildschirm oder in der Lobby stehen. Die Welt lief dahinter weiter. Das Spiel baute die Spieloberfläche nur auf, wenn beim Start schon eine Karte geladen war. Mit dem 3D-Menü war das zufällig die Menüwelt. Jetzt wartet das Spiel auf die Karte des Raums und baut die Oberfläche danach genau einmal auf. Gilt für Gold und History.
- **Einfaches Menü ist Standard.** Neue und bestehende Spielkopien ohne gespeicherte Wahl starten mit dem einfachen Hauptmenü. Wer das 3D-Menü gewählt hat, behält es.
- **Aufgeräumtes Hauptmenü (History).** Die Symbole oben rechts im Namensbanner, der Münzzähler und der Knopf „Schnelles Spiel“ sind entfernt.
- **Lobby:** Der Knopf „Einladen“ hatte in WePlay keine Funktion und ist ausgeblendet. Die WePlay-Statuszeilen (Beitritte, NEO-Logistik) erscheinen jetzt als Zeilen im Lobby-Chat.
- **Einmal „Aktualisieren / reparieren“.** Die Menüdateien aller Editionen sind neu. **Alle Spieler brauchen rc4.18-dev.22.**

**Bekannte Grenzen:** Spielen zwei PCs im selben Netzwerk, kann der Raum kurz nach dem Beitritt abbrechen. Die Ursache ist noch offen. Spiele, die ohne WePlay Online direkt über die Mehrspieler-Sitzungsliste im LAN erstellt werden, sind auf anderen PCs nicht in dieser Liste zu sehen. Mit der Gold Edition sind der neue Beitritt und die Weitergabe der Spielerbefehle noch nicht im Spiel geprüft.

**Alle Spieler in einem Mehrspielerraum sollten dieselbe Version nutzen.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.21.

- **Hanging loading screen fixed.** With the simple main menu (no 3D world), a game stayed on the loading screen or in the lobby after a public match started, while the world kept running behind it. The game built its interface only when a map was already loaded at the start. With the 3D menu that happened to be the menu world. Now the game waits for the room's map and then builds the interface exactly once. Applies to Gold and History.
- **Simple menu is the default.** New and existing game copies without a saved choice start with the simple main menu. A saved choice of the 3D menu is kept.
- **Tidier main menu (History).** The icons at the top right of the name banner, the coin counter and the "Quick game" button are removed.
- **Lobby:** the "Invite" button did nothing in WePlay and is hidden. The WePlay status lines (joins, NEO-Logistics) now show as lines in the lobby chat.
- **One "Update / repair".** The menu files of all editions are new. **Every player needs rc4.18-dev.22.**

**Known limits:** when two PCs play in the same network, the room can drop shortly after the join; the cause is still open. Games created directly in the multiplayer session list on LAN, without WePlay Online, are not shown in that list on other PCs. The new join and the relay of player commands have not been checked in the game with the Gold Edition yet.

**Everyone in a multiplayer room should use the same version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
