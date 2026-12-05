# WePlay rc4.17-dev.1 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.16 und zusätzlich ruhigere Bilder unter **On12 (experimentell)** sowie weniger Schattenflimmern. Wer nur geprüfte Versionen möchte, bleibt unter **Updates → Release-Kanal** auf **Stable**.

- **On12: ruhiges Standbild.** Bei stehender Kamera oder pausiertem Spiel flimmerten Bäume, Felsen und Gebäudekanten. Jetzt bleibt das Bild ruhig.
  - Steht die Kamera still (weniger als ein Renderpixel Bewegung pro Bild), bleibt die Abtastposition für FSR gleich, und das Bild kommt zur Ruhe. Bewegt sich die Kamera, läuft die Abtastung wie bisher weiter. Nach einer Kamerafahrt ist das Bild nach etwa einer halben Sekunde ruhig.
  - FSR nutzt keine automatische Belichtung mehr. Dadurch pulsiert die Helligkeit nicht mehr, wenn Nebel oder Partikel in einer pausierten Partie weiterlaufen.
  - Gemessen bei 2560×1440 mit Frame Generation: flimmernde Bildpunkte von 0,36 % auf unter 0,001 %.
  - Einschränkung: Einheiten, die sich in einem stehenden Bildausschnitt bewegen, bekommen keine zusätzliche Kantenglättung über mehrere Abtastpositionen, bis sich die Kamera wieder bewegt.
- **Schattenflimmern auf Felsen und Gebäuden** weiter verringert: Der Tiefenversatz der Schattenkaskaden ist jetzt vier statt zwei exakte Stufen. Das gilt für alle drei Editionen (Gold, Ubisoft History, Steam History) und für DXVK wie On12. Es ändert nur die Darstellung, keine Spiel-, Spielstand- oder Netzwerkdaten.

**Nicht erneut geprüft:** Für diesen Vorabstand wurden auf Wunsch keine Mehrspieler-Testpartien gespielt (keine gemischte Partie mit drei Editionen, kein Test mit älteren Versionen im selben Raum). Die neuen Adapter ändern nur den Schattenwert; der Mehrspielercode ist gegenüber rc4.16 unverändert. Geprüft wurden die automatischen Tests und die Bildmessungen unter On12.

Alle Mitspieler einer gemischten Partie sollten dieselbe Version nutzen. Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder über `Setup.exe`.

## English

This is a pre-release on the **Development** channel. It contains everything from rc4.16 plus a calmer image under **On12 (experimental)** and less shadow flicker. If you only want tested versions, stay on **Stable** under **Updates → Release channel**.

- **On12: calm still image.** With a still camera or a paused game, trees, rocks and building edges shimmered. The image now stays calm.
  - While the camera is still (less than one render pixel of motion per frame), FSR keeps the same sample position and the image settles. When the camera moves, sampling continues as before. After a camera move the image is calm after about half a second.
  - FSR no longer uses automatic exposure, so brightness no longer pulses while mist or particles keep running in a paused game.
  - Measured at 2560×1440 with frame generation: flickering pixels down from 0.36 % to below 0.001 %.
  - Limitation: units moving inside a still view get no extra edge smoothing across sample positions until the camera moves again.
- **Shadow flicker on rocks and buildings** reduced further: the shadow cascade depth bias is now four exact steps instead of two. This applies to all three editions (Gold, Ubisoft History, Steam History) and to both DXVK and On12. It changes rendering only, no game, save or network data.

**Not re-tested:** at the owner's request, no multiplayer test matches were played for this pre-release (no mixed three-edition match, no test with older versions in the same room). The new adapters change only the shadow value; the multiplayer code is unchanged from rc4.16. Automated tests and the On12 image measurements were checked.

All players in a mixed match should use the same version. Close Settlers 7 before updating. Update through the launcher or with `Setup.exe`.

Bei Problemen hilft die Datei `S7-Diagnose.json` aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's `S7-Diagnose.json` helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
