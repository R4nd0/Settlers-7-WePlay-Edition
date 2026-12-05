# WePlay rc4.16-dev.5 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.16-dev.4 und zusätzlich die neue Grafik-Pipeline **On12 (experimentell)**. Wer nur geprüfte Versionen möchte, bleibt unter **Updates → Release-Kanal** auf **Stable**.

- Neue Pipeline **On12 (experimentell)** in den Grafikeinstellungen des Launchers für Gold, Ubisoft History und Steam History: Siedler 7 läuft über Direct3D 12 mit AMD FidelityFX Super Resolution 4 und wahlweise Frame Generation (**Aus / An / Auto**). Standard bleibt DXVK.
  - On12 verlangt den Fenstermodus mit fester Größe und hohe Shader-Qualität; der Launcher setzt das beim Speichern.
  - Vor jedem Start prüft der Launcher, ob On12 auf diesem Windows funktioniert. Wenn nicht, startet das Spiel mit DXVK und sagt warum. Windows selbst wird nicht verändert.
  - Das Spiel läuft unter On12 wie unter DXVK mit höchstens 60 Bildern pro Sekunde (mit Frame Generation entsprechend mehr angezeigte Bilder).
  - Geprüft auf einer AMD Radeon RX 9070 XT: frische Installation, On12 im Launcher speichern, Spielen in allen drei Editionen und eine gemischte Partie mit allen drei Editionen unter On12, jeweils als Host mit Speichern und Laden. Andere Grafikkarten sind ungetestet, daher „experimentell“.
  - Mitgeliefert werden ein von WePlay angepasster Microsoft D3D9On12 (MIT-Lizenz), dxwrapper und die AMD-FidelityFX-Bibliotheken, jeweils mit Lizenztext.
- EasyTier-Laufzeitdateien, die sich nur in der Groß-/Kleinschreibung des Namens unterscheiden, werden in `S7-Diagnose.json` nicht mehr als verändert gemeldet.
- Weiterhin aus rc4.16-dev.4: die WePlay-KIs, Mehrspielerpartien ohne Eingabe, volle Bildrate ohne Fokus (DXVK), KI nach „Bereit“ hinzufügbar, Schattenflackern behoben.

Bekannt bei On12: Wird das Spielfenster maximiert, schaltet sich die Frame Generation ab. Läuft ein Spiel unter On12 im Hintergrund ohne Fokus, kann seine Bildrate in einer laufenden Partie deutlich sinken.

Alle Mitspieler einer gemischten Partie brauchen dieselbe Version; ältere Versionen werden im Raum abgewiesen. Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder über `Setup.exe`. Wenn der Launcher danach **Aktualisieren / reparieren** anbietet, übernimmt er deine Spielkopie samt Spielständen und Einstellungen.

## English

This is a pre-release on the **Development** channel. It contains everything from rc4.16-dev.4 plus the new **On12 (experimental)** graphics pipeline. If you only want tested versions, stay on **Stable** under **Updates → Release channel**.

- New pipeline **On12 (experimental)** in the launcher's graphics settings for Gold, Ubisoft History and Steam History: Settlers 7 runs through Direct3D 12 with AMD FidelityFX Super Resolution 4 and optional frame generation (**Off / On / Auto**). DXVK stays the default.
  - On12 needs windowed mode with a fixed size and high shader quality; the launcher sets both when you save.
  - Before every start the launcher checks that On12 works on this Windows. If not, the game starts with DXVK and says why. Windows itself is not changed.
  - Like DXVK, the game runs at up to 60 frames per second under On12 (more displayed frames with frame generation).
  - Tested on an AMD Radeon RX 9070 XT: fresh install, saving On12 in the launcher, playing all three editions, and a mixed match of all three editions on On12 with each as host, including save and load. Other graphics cards are untested, hence "experimental".
  - Ships a WePlay build of Microsoft D3D9On12 (MIT license), dxwrapper and the AMD FidelityFX libraries, each with its license text.
- EasyTier runtime files that differ only in the case of their name are no longer reported as changed in `S7-Diagnose.json`.
- Still included from rc4.16-dev.4: the WePlay AIs, multiplayer without input, full frame rate without focus (DXVK), adding an AI after Ready, shadow flicker fixed.

Known with On12: maximizing the game window turns frame generation off. A game running on On12 in the background without focus can drop to a much lower frame rate in a running match.

Everyone in a mixed match needs the same version; older versions are refused in the room. Close Settlers 7 before updating. Update through the launcher or run `Setup.exe`. If prompted, choose **Update / repair** to carry over your game copy, saves and settings.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
