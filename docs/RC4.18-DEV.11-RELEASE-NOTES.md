# WePlay rc4.18-dev.11 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.10.

- **Die EasyTier-Zustimmung erscheint vor dem Spiel.** Bei „Lobby erstellen“ oder dem Beitritt im Spiel lag das Fenster „EasyTier-Verbindung erlauben“ hinter dem Spielfenster, das Spiel wirkte eingefroren. Das Fenster bleibt jetzt im Vordergrund.
- **Erneut klicken funktioniert.** Wurde die Zustimmung abgebrochen oder ein Beitritt scheiterte, antwortete der Launcher auf weitere Klicks im Spiel nicht mehr („Spieleverzeichnis im Launcher verbinden“). Er nimmt jetzt weitere Anfragen an, solange das Spiel noch an keinen Raum gebunden ist.

**Bekannte Grenzen:** Gold: „Lobby erstellen“ im Spiel ist im Produkt nicht geprüft; die Untersuchung läuft. Die Windows-Abfragen (Netzwerk-Regel beim Spielstart, EasyTier-Administratorrechte beim Raum) sind weiter getrennt.

**Alle Spieler in einem Mehrspielerraum brauchen dieselbe Spielversion.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.10.

- **The EasyTier consent now appears in front of the game.** On "Create lobby" or a join inside the game, the "Allow EasyTier connection" window sat behind the game window and the game looked frozen. The window now stays on top.
- **Clicking again works.** After a cancelled consent or a failed join the launcher no longer answered further clicks in the game ("Connect the directory in the launcher"). It now keeps accepting requests while the game is not bound to a room.

**Known limits:** Gold: "Create lobby" inside the game is not verified in the product; the investigation is ongoing. The Windows prompts (network rule at game start, EasyTier administrator rights per room) remain separate.

**Everyone in a multiplayer room needs the same game version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
