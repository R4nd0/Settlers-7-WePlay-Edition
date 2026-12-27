# WePlay rc4.21-dev.4 für Windows (Development)

Der **D3D12 Remaster** ist schneller, sieht ruhiger aus und ist jetzt von Anfang an eingeschaltet.

- **Remaster als Standard:** Wer den Grafikmodus D3D12 wählt, bekommt das Remaster auf „Voll“. Wer es in rc4.21-dev.1 bis dev.3 ausgeschaltet hatte, bekommt einmal wieder „Voll“ und kann es danach dauerhaft auf „Aus“ stellen.
- **Schneller:** Der Prozessor braucht pro Bild 12 bis 14 % weniger Zeit, gemessen auf einem PC bei Detailstufe +400 %. Auch die Effekte kosten weniger Grafikleistung.
- **Start einer Partie:** Schärfe, Licht und Schatten sind ab den ersten Bildern da. Vorher kamen sie etwa drei Sekunden später mit einem sichtbaren Sprung.
- **Schwächere Grafikkarten:** Reicht die Leistung nicht, schaltet das Remaster von selbst die Effekte ab, die am wenigsten auffallen.
- **Frame Generation** pausiert, wenn das Spiel unter 40 echte Bilder pro Sekunde fällt, und kommt von selbst zurück.
- **Fels, Putz und Wasser** sind näher am Original: weniger Zeichnung im Fels, ruhigerer Putz, weniger türkises Wasser.
- **Supportpaket:** Es enthält jetzt auch Bildfehler und Bildrate des Remasters.

**Noch offen:** In den ersten drei Sekunden einer Partie läuft das Spiel im D3D12-Modus mit weniger Bildern pro Sekunde. Die automatische Entlastung ist noch auf keiner schwachen Karte geprüft. Über laufenden Siedlern rücken die Symbole weiter in kleinen Schritten vor.

Alles Weitere ist wie in rc4.21-dev.1, auch die bekannten Grenzen: [Hinweise zu rc4.21-dev.1](RC4.21-DEV.1-RELEASE-NOTES.md).

**WePlay Online:** Am Mehrspieler hat sich nichts geändert, rc4.21-dev.1 bis rc4.21-dev.4 passen zusammen. Für **Im LAN spielen** brauchen alle PCs dieselbe Version.

**Update:** Schließe Siedler 7 vor dem Update. Falls der Launcher es anbietet, klicke einmal auf „Aktualisieren / reparieren“. Vor dem ersten Start mit dem Remaster erstellt WePlay die Grafikdaten einmal neu, wie bei der ersten Einrichtung. Spielstände bleiben erhalten.

## English

The **D3D12 Remaster** is faster, looks calmer and is now on from the start.

- **Remaster by default:** Choosing the D3D12 graphics mode gives you the remaster at "Full". If you had switched it off in rc4.21-dev.1 to dev.3, it returns to "Full" once; after that "Off" stays off.
- **Faster:** The processor needs 12 to 14 % less time per frame, measured on one PC at the +400 % detail step. The effects take less graphics power too.
- **Start of a game:** Sharpness, light and shadow are there from the first frames. Before, they came about three seconds later with a visible jump.
- **Weaker graphics cards:** If the card is too slow, the remaster switches off the least visible effects by itself.
- **Frame generation** pauses when the game falls below 40 real frames per second and returns by itself.
- **Rock, plaster and water** are nearer to the original: less drawing in the rock, calmer plaster, less turquoise water.
- **Support package:** It now holds picture faults and the frame rate of the remaster.

**Still open:** In the first three seconds of a game, the D3D12 mode shows fewer frames per second. The automatic relief has not been tested on a weak card yet. Above walking settlers the icons still advance in small steps.

Everything else is as in rc4.21-dev.1, including the known limits: [notes for rc4.21-dev.1](RC4.21-DEV.1-RELEASE-NOTES.md).

**WePlay Online:** Multiplayer has not changed, rc4.21-dev.1 to rc4.21-dev.4 work together. **Play on LAN** needs the same version on all PCs.

**Update:** Close Settlers 7 before updating. If the launcher offers it, click "Update / repair" once. Before the first start with the remaster, WePlay makes the graphics data anew once, as in the first setup. Saves are kept.

Bei Problemen hilft das Supportpaket aus dem Launcher (enthält `S7-Diagnose.json`). / If something goes wrong, send us the launcher's support package (it contains `S7-Diagnose.json`).

[Remaster: Anleitung / guide](REMASTER-GUIDE.md) · [Launcher: Anleitung / guide](LAUNCHER-GUIDE.md)
