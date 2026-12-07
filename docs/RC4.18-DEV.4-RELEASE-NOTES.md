# WePlay rc4.18-dev.4 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er macht den Spielstart und Updates deutlich schneller und zeigt während eines Updates, was gerade passiert. Er enthält alles aus rc4.18-dev.3. Wer nur geprüfte Versionen möchte, bleibt unter **Updates → Release-Kanal** auf **Stable**.

- **Der Spielstart hing minutenlang bei „Spiel- und Patchdateien werden geprüft“.** Vor jedem Start las der Launcher die ganze Spielkopie (etwa 6 GB) neu ein, oft sogar zweimal. Auf einer Festplatte dauerte das 3 bis 7 Minuten, ohne Fortschrittsanzeige, und Abbrechen half nicht. Der Launcher meldete dann `backend_unresponsive`. Jetzt prüft der Launcher beim Start nur Dateien neu, die sich seit der letzten vollständigen Prüfung verändert haben (Größe, Änderungszeit, Datei-ID). Ist nichts verändert, startet das Spiel ohne Wartezeit. Nur der erste Start nach diesem Update prüft noch einmal vollständig, jetzt mit Fortschrittsanzeige. Fehlende, zusätzliche oder veränderte Dateien werden weiterhin erkannt.
- **Die vollständige Prüfung bleibt** nach jeder Installation, jedem Update und jeder Reparatur sowie unter **„Installation prüfen“**. Sie zeigt jetzt den Fortschritt in GB und lässt sich sofort abbrechen.
- **Updates sind sichtbar.** Während der Launcher für ein Update geschlossen ist, zeigt ein kleines Fenster, was gerade passiert, mit Fortschrittsbalken. Danach startet WePlay automatisch neu.
- **Updates einer Standalone-Kopie sind schneller.** Vor dem Austausch des Launchers prüft das Setup die Standalone-Spielkopie nur noch anhand ihrer Dateiliste, statt alle 7 GB neu einzulesen. Auf einer Festplatte spart das 1 bis 2 Minuten.

**Geprüft:** die automatischen Tests und auf einer Festplatte gemessen: Die Prüfung einer unveränderten Spielkopie dauert 0,07 Sekunden statt 206 Sekunden. Spieldateien, Spielregeln und KIs sind gegenüber rc4.18-dev.3 unverändert, daher können Spieler mit rc4.18-dev.3 und rc4.18-dev.4 zusammen spielen.

Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder über `Setup.exe`.

## English

This is a pre-release on the **Development** channel. It makes game starts and updates much faster and shows what is happening during an update. It contains everything from rc4.18-dev.3. If you only want tested versions, stay on **Stable** under **Updates → Release channel**.

- **The game start hung for minutes at "Checking game and patch files".** Before every start the launcher re-read the whole game copy (about 6 GB), often twice. On a hard disk this took 3 to 7 minutes, with no progress display, and cancelling did not help. The launcher then reported `backend_unresponsive`. Now the launcher only re-checks files that changed since their last full check (size, modification time, file ID). If nothing changed, the game starts without waiting. Only the first start after this update runs one more full check, now with a progress display. Missing, extra or changed files are still detected.
- **The full check remains** after every install, update and repair and under **"Check installation"**. It now shows its progress in GB and can be cancelled at once.
- **Updates are visible.** While the launcher is closed for an update, a small window shows what is happening, with a progress bar. WePlay restarts automatically afterwards.
- **Updates of a standalone copy are faster.** Before replacing the launcher, Setup now checks the standalone game copy by its file list instead of re-reading all 7 GB. On a hard disk this saves 1 to 2 minutes.

**Checked:** the automated tests, and measured on a hard disk: checking an unchanged game copy takes 0.07 seconds instead of 206 seconds. Game files, game rules and AIs are unchanged from rc4.18-dev.3, so players on rc4.18-dev.3 and rc4.18-dev.4 can play together.

Close Settlers 7 before updating. Update through the launcher or with `Setup.exe`.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
