# WePlay rc4.22-dev.1 für Windows (Development)

Diese Version verbessert das Bild im Grafikmodus **D3D12 Remaster** und bringt **NVIDIA DLSS** für RTX-Karten.

- **NVIDIA DLSS:** Auf RTX-Karten nimmt „Auto“ jetzt zuerst DLSS, auch für Frame Generation. Geht das nicht, folgt FSR. Alle anderen Karten nutzen weiter FSR.
- **Frame Generation „An“** erzeugt jetzt immer Bilder, auch bei niedriger Bildrate.
- **Schatten und Nebel:** Tiefe Schatten sind heller, Schatten dünner Äste und auf Fels besser lesbar. Schatten und Umrisse scheinen nicht mehr durch den Nebel.
- **Wasser:** Flüsse, Wasserfälle und Meer sehen bei Dämmerung, Nacht und Regen richtig aus. Flaches Wasser zeigt Schatten von Bäumen und Felsen.
- **Boden, Fels und Pflanzen:** Steile Hänge sind nicht mehr verschmiert, Pflaster zeigt seine Steine, Laub und Nadeln sind feiner.
- **Schärfe:** Das Bild ist schärfer, wenn die Kamera steht, und ruhiger, wenn sie sich bewegt.

**Noch offen:** DLSS lief im Spiel auf einem Notebook mit RTX 4070, aber noch nicht zusammen mit den neuen Oberflächen des Remasters. Andere RTX-Karten, Intel und schwache Karten sind nicht geprüft. Bei Problemen wähle „DXVK“. In den ersten Sekunden einer Partie kann das Remaster langsamer laufen.

**WePlay Online:** rc4.22-dev.1 und rc4.21 passen zusammen. Für **Im LAN spielen** brauchen alle PCs dieselbe Version.

**Update:** Schließe Siedler 7 vor dem Update und klicke danach einmal auf „Aktualisieren / reparieren“. Vor dem ersten Start mit dem Remaster erstellt WePlay geänderte Grafikdaten neu. Spielstände bleiben erhalten.

## English

This version improves the picture of the **D3D12 Remaster** graphics mode and brings **NVIDIA DLSS** to RTX cards.

- **NVIDIA DLSS:** On RTX cards, "Auto" now takes DLSS first, for frame generation too. If that does not work, FSR follows. All other cards keep using FSR.
- **Frame generation "On"** now always generates pictures, even at a low frame rate.
- **Shadows and mist:** Deep shade is lighter; shadows of thin branches and on rock are easier to read. Shade and outlines no longer shine through mist.
- **Water:** Rivers, waterfalls and the sea look right at dusk, at night and in rain. Shallow water shows shadows of trees and rocks.
- **Ground, rock and plants:** Steep slopes are no longer smeared, paving shows its stones, leaves and needles are finer.
- **Sharpness:** The picture is sharper while the camera rests and calmer while it moves.

**Still open:** DLSS ran in the game on a notebook with an RTX 4070, but not yet together with the new surfaces of the remaster. Other RTX cards, Intel and weak cards are not tested. If you have trouble, choose "DXVK". In the first seconds of a game the remaster may run slower.

**WePlay Online:** rc4.22-dev.1 and rc4.21 work together. **Play on LAN** needs the same version on all PCs.

**Update:** Close Settlers 7 before updating, then click "Update / repair" once. Before the first start with the remaster, WePlay makes changed graphics data anew. Saves are kept.

Bei Problemen hilft das Supportpaket aus dem Launcher (enthält `S7-Diagnose.json`). / If something goes wrong, send us the launcher's support package (it contains `S7-Diagnose.json`).

[Remaster: Anleitung / guide](REMASTER-GUIDE.md) · [Launcher: Anleitung / guide](LAUNCHER-GUIDE.md) · [Lizenzen / licences](../CREDITS.md)
