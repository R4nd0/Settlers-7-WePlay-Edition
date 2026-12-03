# WePlay rc4.16-dev.3 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alle Korrekturen, die seit rc4.14 fertig sind, ist aber noch nicht vollständig abgenommen. Wer nur geprüfte Versionen möchte, bleibt unter **Updates → Release-Kanal** auf **Stable**.

- Ubisoft History und Steam History: Mehrspielerpartien laufen weiter, auch wenn niemand Maus oder Tastatur bewegt. Bisher konnte eine Partie stocken, bis jemand die Maus oder die Kamera bewegte.
- Gold, Ubisoft History und Steam History laufen ohne Fokus mit voller Bildrate weiter. Bisher fiel Siedler 7 auf etwa 5 Bilder pro Sekunde, sobald ein anderes Fenster aktiv war.
- Gemischte Lobbys: Der Host kann einen KI-Gegner auch noch hinzufügen, nachdem alle Mitspieler bereit sind. Bisher ließ sich die Partie danach nicht mehr starten.
- Schattenflackern (Acne) an Felsen und Gebäuden behoben, besonders unter On12.
- Wenn Crossplay mit **EasyTier-Dateien fehlen oder wurden verändert** abbricht, zeigt `S7-Diagnose.json` jetzt, ob im Ordner `Runtime\easytier` eine Datei fehlt, eine zusätzliche Datei oder ein Unterordner liegt, eine Datei verändert wurde oder nur die Groß-/Kleinschreibung eines Namens abweicht. Dateinamen landen dabei nicht in der Diagnose.

Alle Mitspieler einer gemischten Partie brauchen dieselbe Version. Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder über `Setup.exe`. Wenn der Launcher danach **Aktualisieren / reparieren** anbietet, übernimmt er deine Spielkopie samt Spielständen und Einstellungen.

## English

This is a pre-release on the **Development** channel. It contains every fix finished since rc4.14, but has not been fully accepted yet. If you only want tested versions, stay on **Stable** under **Updates → Release channel**.

- Ubisoft History and Steam History: multiplayer matches keep running when nobody moves the mouse or presses a key. Previously a match could stall until someone moved the mouse or the camera.
- Gold, Ubisoft History and Steam History keep their full frame rate while another window has focus. Previously Settlers 7 dropped to about 5 frames per second in the background.
- Mixed lobbies: the host can add a computer opponent even after every player is ready. Previously the match could then no longer be started.
- Fixed flickering shadow acne on rocks and buildings, especially under On12.
- If crossplay stops with **EasyTier files are missing or changed**, `S7-Diagnose.json` now shows whether the `Runtime\easytier` folder is missing a file, holds an extra file or subfolder, has a changed file, or only differs in the letter case of a name. File names stay out of the report.

Everyone in a mixed match needs the same version. Close Settlers 7 before updating. Update through the launcher or run `Setup.exe`. If prompted, choose **Update / repair** to carry over your game copy, saves and settings.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
