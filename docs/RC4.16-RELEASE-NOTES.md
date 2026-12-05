# WePlay rc4.16 für Windows (Stable)

Neue Stable-Version nach rc4.14. Sie enthält alles aus den Development-Ständen rc4.16-dev.1 bis rc4.16-dev.5.

- Neue Grafik-Pipeline **On12 (experimentell)** im Launcher für Gold, Ubisoft History und Steam History: Direct3D 12 mit AMD FSR 4 und wahlweise Frame Generation (Aus / An / Auto). Standard bleibt DXVK. Der Launcher prüft vor jedem Start, ob On12 funktioniert, und fällt sonst auf DXVK zurück. Geprüft auf einer AMD Radeon RX 9070 XT; andere Grafikkarten sind ungetestet.
- Fünf neue WePlay-KIs (Kingfredo, Queen Marry X, Highpriest Fab, Lord George II, Lady Ute) in allen drei Editionen, im Einzel- und Mehrspieler.
- Mehrspielerpartien laufen weiter, auch wenn niemand Maus oder Tastatur bewegt.
- Unter DXVK volle Bildrate auch ohne Fokus.
- Der Host kann einen KI-Gegner auch nach „Bereit“ hinzufügen.
- Schattenflackern an Felsen und Gebäuden behoben.
- `S7-Diagnose.json` zeigt bei fehlenden oder veränderten EasyTier-Dateien, was im Ordner `Runtime\easytier` abweicht; reine Unterschiede in der Groß-/Kleinschreibung gelten nicht mehr als Veränderung.

Alle Mitspieler einer gemischten Partie brauchen dieselbe Version; ältere Versionen werden im Raum abgewiesen. Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder über `Setup.exe`. Wenn der Launcher danach **Aktualisieren / reparieren** anbietet, übernimmt er deine Spielkopie samt Spielständen und Einstellungen.

## English

New Stable version after rc4.14. It contains everything from the Development builds rc4.16-dev.1 to rc4.16-dev.5.

- New graphics pipeline **On12 (experimental)** in the launcher for Gold, Ubisoft History and Steam History: Direct3D 12 with AMD FSR 4 and optional frame generation (Off / On / Auto). DXVK stays the default. The launcher checks before every start that On12 works and otherwise falls back to DXVK. Tested on an AMD Radeon RX 9070 XT; other graphics cards are untested.
- Five new WePlay AIs (Kingfredo, Queen Marry X, Highpriest Fab, Lord George II, Lady Ute) in all three editions, single player and multiplayer.
- Multiplayer matches keep running when nobody touches mouse or keyboard.
- Full frame rate without focus under DXVK.
- The host can add a computer opponent after everyone is ready.
- Fixed flickering shadows on rocks and buildings.
- `S7-Diagnose.json` shows what differs in `Runtime\easytier` when EasyTier files are missing or changed; differences only in letter case no longer count as a change.

Everyone in a mixed match needs the same version; older versions are refused in the room. Close Settlers 7 before updating. Update through the launcher or run `Setup.exe`. If prompted, choose **Update / repair** to carry over your game copy, saves and settings.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
