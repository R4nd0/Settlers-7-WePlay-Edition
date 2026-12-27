# WePlay rc4.21-dev.5 für Windows (Development)

Diese Version behebt einen seltenen Absturz beim Beenden im Grafikmodus **D3D12**.

- **Absturz beim Beenden behoben:** Im Grafikmodus D3D12 konnte Siedler 7 beim Schließen abstürzen. Der Fehler lag in einer mitgelieferten Grafikkomponente, die noch in bereits freigegebenen Speicher schrieb. Spielstände waren nicht betroffen.

Sonst hat sich seit rc4.21-dev.4 nichts geändert. DXVK und D3D9 hatten diesen Fehler nicht.

**Noch offen:** In den ersten drei Sekunden einer Partie läuft das Spiel im D3D12-Modus mit weniger Bildern pro Sekunde. Die automatische Entlastung ist noch auf keiner schwachen Karte geprüft. Über laufenden Siedlern rücken Symbole in kleinen Schritten vor.

Alles Weitere steht in den [Hinweisen zu rc4.21-dev.4](RC4.21-DEV.4-RELEASE-NOTES.md) und [rc4.21-dev.1](RC4.21-DEV.1-RELEASE-NOTES.md).

**WePlay Online:** Am Mehrspieler hat sich nichts geändert, rc4.21-dev.1 bis rc4.21-dev.5 passen zusammen. Für **Im LAN spielen** brauchen alle PCs dieselbe Version.

**Update:** Schließe Siedler 7 vor dem Update. Falls der Launcher es anbietet, klicke einmal auf „Aktualisieren / reparieren“. Wer von einer Version vor rc4.21-dev.4 kommt: Vor dem ersten Start mit dem Remaster erstellt WePlay die Grafikdaten einmal neu. Spielstände bleiben erhalten.

## English

This version fixes a rare crash while closing the game in the **D3D12** graphics mode.

- **Crash while closing fixed:** In the D3D12 graphics mode, Settlers 7 could crash while closing. The fault was in a graphics component we ship, which still wrote into memory that had already been freed. Saves were not affected.

Nothing else has changed since rc4.21-dev.4. DXVK and D3D9 did not have this fault.

**Still open:** In the first three seconds of a game, the D3D12 mode shows fewer frames per second. The automatic relief has not been tested on a weak card yet. Icons above walking settlers advance in small steps.

Everything else is in the notes for [rc4.21-dev.4](RC4.21-DEV.4-RELEASE-NOTES.md) and [rc4.21-dev.1](RC4.21-DEV.1-RELEASE-NOTES.md).

**WePlay Online:** Multiplayer has not changed, rc4.21-dev.1 to rc4.21-dev.5 work together. **Play on LAN** needs the same version on all PCs.

**Update:** Close Settlers 7 before updating. If the launcher offers it, click "Update / repair" once. Coming from a version before rc4.21-dev.4: before the first start with the remaster, WePlay makes the graphics data anew once. Saves are kept.

Bei Problemen hilft das Supportpaket aus dem Launcher (enthält `S7-Diagnose.json`). / If something goes wrong, send us the launcher's support package (it contains `S7-Diagnose.json`).

[Remaster: Anleitung / guide](REMASTER-GUIDE.md) · [Launcher: Anleitung / guide](LAUNCHER-GUIDE.md)
