# WePlay rc4.18-dev.11 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.10.

- **Die EasyTier-Zustimmung erscheint vor dem Spiel.** Bei „Lobby erstellen“ oder dem Beitritt im Spiel lag das Fenster „EasyTier-Verbindung erlauben“ hinter dem Spielfenster, das Spiel wirkte eingefroren. Das Fenster bleibt jetzt im Vordergrund.
- **„Lobby erstellen“ und Beitritt im Spiel funktionieren auch mit On12.** Bei einem On12-Start legt der Launcher Renderer-Dateien neben das laufende Spiel. Die Inhaltsprüfung hielt das für eine Änderung und brach mit „crossplay_content_changed“ ab, der Raum kam nie zustande. Die festgelegten On12-Dateien sind jetzt erlaubt, alles andere bleibt streng geprüft.
- **Erneut klicken funktioniert.** Wurde die Zustimmung abgebrochen oder ein Beitritt scheiterte, antwortete der Launcher auf weitere Klicks im Spiel nicht mehr („Spieleverzeichnis im Launcher verbinden“). Er nimmt jetzt weitere Anfragen an, solange das Spiel noch an keinen Raum gebunden ist.

**Bekannte Grenzen:** „Lobby erstellen“ im Spiel ist mit On12 noch nicht in einem Produkt-Lauf geprüft. Die Windows-Abfragen (Netzwerk-Regel beim Spielstart, EasyTier-Administratorrechte beim Raum) sind weiter getrennt.

**Alle Spieler in einem Mehrspielerraum brauchen dieselbe Spielversion.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.10.

- **The EasyTier consent now appears in front of the game.** On "Create lobby" or a join inside the game, the "Allow EasyTier connection" window sat behind the game window and the game looked frozen. The window now stays on top.
- **"Create lobby" and joining inside the game work with On12 too.** An On12 start places renderer files beside the running game. The content check took that for a change and stopped with "crossplay_content_changed", so the room never came up. The pinned On12 files are now allowed, everything else stays strictly checked.
- **Clicking again works.** After a cancelled consent or a failed join the launcher no longer answered further clicks in the game ("Connect the directory in the launcher"). It now keeps accepting requests while the game is not bound to a room.

**Known limits:** "Create lobby" inside the game with On12 is not yet verified in a product run. The Windows prompts (network rule at game start, EasyTier administrator rights per room) remain separate.

**Everyone in a multiplayer room needs the same game version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
