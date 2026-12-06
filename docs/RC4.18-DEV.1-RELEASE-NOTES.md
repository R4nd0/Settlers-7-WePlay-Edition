# WePlay rc4.18-dev.1 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.17, stärkere WePlay-KIs und ein Supportpaket für Fehlermeldungen. Wer nur geprüfte Versionen möchte, bleibt unter **Updates → Release-Kanal** auf **Stable**.

- **Die fünf WePlay-KIs spielen schneller auf Siegpunkte.** Kingfredo, Queen Marry X, Highpriest Fab, Lord George II und Lady Ute haben jede ein eigenes Siegpunktziel und einen eigenen Charakter:
  - Kingfredo baut zuerst die Kirche und forscht früh, Handel kommt bei ihm zuletzt.
  - Queen Marry X und Kingfredo bauen die Kirche früh aus, damit sie Mönche ausbilden können.
  - Alle fünf greifen an, keine spielt mehr passiv.
  - Alle nutzen Fischgründe, mit einer Fischerhütte pro Schritt.
  - Die Lagerziele wachsen im Spielverlauf mit. Baumaterial (Bretter, Stein, Holz, Getreide) wird immer nachgebaut, jede andere Ware, solange sie gebraucht wird. Förster pflanzen nach, wenn die Wälder leer sind.
  - In der Lobby zeigen die Symbole jeder KI ihre Schwerpunkte in der richtigen Reihenfolge.
- **Supportpaket mit einem Klick.** Unter Hilfe/Einrichtung speichert **„Supportpaket speichern…“** die Datei `S7-Supportpaket.zip`. Sie enthält den Diagnosebericht und die Spielprotokolle, Absturzberichte, Wiederholungen und Desync-Speicherstände der letzten 7 Tage, ohne Windows-Benutzer- und Computernamen. Sie bleibt unter der 10-MB-Grenze von Discord. Die Diagnose nennt jetzt auch kürzliche Spielabstürze und Desyncs, den Windows-Stand, Cloud- oder verknüpfte Installationsordner und Sicherheitssoftware.
- **Klarere Meldung bei Spielordnern in OneDrive oder anderen Cloud-Ordnern.** Liegt das Spiel in einem solchen Ordner, kann Windows die Netzisolation des Spiels nicht setzen. Bisher installierte der Launcher trotzdem und jeder Start scheiterte mit `operation_failed`. Jetzt nennen Installation und Start den Grund (`network_isolation_cloud_path`), und andere Fehler der Netzisolation tragen den Windows-Fehlercode in die Diagnose.

**Geprüft:** die automatischen Tests und KI-gegen-KI-Partien in einer Gold-Testkopie. **Noch nicht geprüft:** Mehrspielerpartien mit gemischten Editionen (Gold, Ubisoft History, Steam History) mit diesen KIs und die Upgrade-Installation. Das wird mit rc4.18-dev.2 nachgeholt.

Alle Mitspieler einer Partie müssen dieselbe Version nutzen, weil sich die KIs geändert haben. Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder über `Setup.exe`.

## English

This is a pre-release on the **Development** channel. It contains everything from rc4.17, stronger WePlay AIs and a support package for bug reports. If you only want tested versions, stay on **Stable** under **Updates → Release channel**.

- **The five WePlay AIs go for victory points faster.** Kingfredo, Queen Marry X, Highpriest Fab, Lord George II and Lady Ute each have their own victory point goal and character:
  - Kingfredo builds his church first and researches early; trade comes last for him.
  - Queen Marry X and Kingfredo upgrade the church early so they can train monks.
  - All five attack; none plays passively any more.
  - All use fishing grounds, with one fisher's hut per step.
  - Stock targets grow during the game. Building material (planks, stone, wood, grain) is always rebuilt, every other good while it is needed. Foresters replant when the forests are empty.
  - In the lobby, each AI's icons show its focus in the right order.
- **One-click support package.** **"Save support package…"** under Help/Setup writes `S7-Supportpaket.zip`. It contains the diagnostic report plus the game logs, crash dumps, replays and desync saves of the last 7 days, without Windows user and computer names. It stays below Discord's 10 MB limit. The diagnostics now also list recent game crashes and desyncs, the Windows build, cloud or linked install folders and security software.
- **Clearer message for game folders in OneDrive or other cloud folders.** If the game lies in such a folder, Windows cannot apply the game's network isolation. Until now the launcher installed anyway and every start failed with `operation_failed`. Now install and start name the reason (`network_isolation_cloud_path`), and other network isolation failures carry the Windows error code into the diagnostics.

**Checked:** the automated tests and AI-only matches in a Gold test copy. **Not checked yet:** multiplayer matches across editions (Gold, Ubisoft History, Steam History) with these AIs, and the upgrade install. These follow with rc4.18-dev.2.

Everyone in a match must use the same version because the AIs changed. Close Settlers 7 before updating. Update through the launcher or with `Setup.exe`.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
