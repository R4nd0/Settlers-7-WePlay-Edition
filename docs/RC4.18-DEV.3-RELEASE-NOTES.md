# WePlay rc4.18-dev.3 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er behebt einen Startfehler der Windows-Netzisolation und enthält alles aus rc4.17, stärkere WePlay-KIs und ein Supportpaket für Fehlermeldungen. Wer nur geprüfte Versionen möchte, bleibt unter **Updates → Release-Kanal** auf **Stable**.

- **Spielstart scheiterte bei manchen Windows-Installationen mit `network_isolation_unavailable` (Windows-Code 13).** Windows meldete die WePlay-Filterschicht mit einer leicht anderen Priorität, und der Launcher hielt sie deshalb für fremd. Jeder Start und jede Neuinstallation scheiterte. Der Launcher erkennt die eigene Filterschicht jetzt unabhängig von dieser Priorität. Das Supportpaket nennt bei solchen Fehlern außerdem, welcher Teil der Netzisolation abgelehnt wurde.
- **Die fünf WePlay-KIs spielen schneller auf Siegpunkte.** Kingfredo, Queen Marry X, Highpriest Fab, Lord George II und Lady Ute haben jede ein eigenes Siegpunktziel und einen eigenen Charakter:
  - Kingfredo baut zuerst die Kirche und forscht früh, Handel kommt bei ihm zuletzt.
  - Queen Marry X und Kingfredo bauen die Kirche früh aus, damit sie Mönche ausbilden können.
  - Alle fünf greifen an, keine spielt mehr passiv.
  - Alle nutzen Fischgründe, mit einer Fischerhütte pro Schritt.
  - Die Lagerziele wachsen im Spielverlauf mit. Baumaterial (Bretter, Stein, Holz, Getreide) wird immer nachgebaut, jede andere Ware, solange sie gebraucht wird. Förster pflanzen nach, wenn die Wälder leer sind.
  - In der Lobby zeigen die Symbole jeder KI ihre Schwerpunkte in der richtigen Reihenfolge.
- **Supportpaket mit einem Klick.** Unter Hilfe/Einrichtung speichert **„Supportpaket speichern…“** die Datei `S7-Supportpaket.zip`. Sie enthält den Diagnosebericht und die Spielprotokolle, Absturzberichte, Wiederholungen und Desync-Speicherstände der letzten 7 Tage, ohne Windows-Benutzer- und Computernamen. Sie bleibt unter der 10-MB-Grenze von Discord. Die Diagnose nennt jetzt auch kürzliche Spielabstürze und Desyncs, den Windows-Stand, Cloud- oder verknüpfte Installationsordner und Sicherheitssoftware.
- **Klarere Meldung bei Spielordnern in OneDrive oder anderen Cloud-Ordnern.** Liegt das Spiel in einem solchen Ordner, kann Windows die Netzisolation des Spiels nicht setzen. Bisher installierte der Launcher trotzdem und jeder Start scheiterte mit `operation_failed`. Jetzt nennen Installation und Start den Grund (`network_isolation_cloud_path`), und andere Fehler der Netzisolation tragen den Windows-Fehlercode in die Diagnose.

**Geprüft:** die automatischen Tests (auch für die Filterschicht), KI-gegen-KI-Partien in einer Gold-Testkopie, die Upgrade-Installation von rc4.17 und eine Mehrspielerpartie mit gemischten Editionen (Gold, Ubisoft History, Steam History) gegen eine WePlay-KI, mit jeder Edition einmal als Gastgeber: Spielstart, Speichern, Neuladen in einem neuen Raum und Weiterspielen ohne Abweichung. Die öffentliche Internet-Lobby wurde für diesen Stand nicht erneut geprüft. Ob der Fehler mit Code 13 bei den betroffenen Spielern verschwindet, bestätigt erst ihre Rückmeldung.

Alle Mitspieler einer Partie müssen dieselbe Version nutzen, weil sich die KIs geändert haben. Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder über `Setup.exe`.

## English

This is a pre-release on the **Development** channel. It fixes a start failure of the Windows network isolation and contains everything from rc4.17, stronger WePlay AIs and a support package for bug reports. If you only want tested versions, stay on **Stable** under **Updates → Release channel**.

- **Starting the game failed on some Windows installations with `network_isolation_unavailable` (Windows code 13).** Windows reported WePlay's filter layer with a slightly different priority, so the launcher treated it as foreign. Every start and every reinstall failed. The launcher now recognises its own filter layer regardless of that priority. The support package also names which part of the network isolation was rejected.
- **The five WePlay AIs go for victory points faster.** Kingfredo, Queen Marry X, Highpriest Fab, Lord George II and Lady Ute each have their own victory point goal and character:
  - Kingfredo builds his church first and researches early; trade comes last for him.
  - Queen Marry X and Kingfredo upgrade the church early so they can train monks.
  - All five attack; none plays passively any more.
  - All use fishing grounds, with one fisher's hut per step.
  - Stock targets grow during the game. Building material (planks, stone, wood, grain) is always rebuilt, every other good while it is needed. Foresters replant when the forests are empty.
  - In the lobby, each AI's icons show its focus in the right order.
- **One-click support package.** **"Save support package…"** under Help/Setup writes `S7-Supportpaket.zip`. It contains the diagnostic report plus the game logs, crash dumps, replays and desync saves of the last 7 days, without Windows user and computer names. It stays below Discord's 10 MB limit. The diagnostics now also list recent game crashes and desyncs, the Windows build, cloud or linked install folders and security software.
- **Clearer message for game folders in OneDrive or other cloud folders.** If the game lies in such a folder, Windows cannot apply the game's network isolation. Until now the launcher installed anyway and every start failed with `operation_failed`. Now install and start name the reason (`network_isolation_cloud_path`), and other network isolation failures carry the Windows error code into the diagnostics.

**Checked:** the automated tests (including the filter layer), AI-only matches in a Gold test copy, the upgrade install from rc4.17 and a multiplayer match across editions (Gold, Ubisoft History, Steam History) against a WePlay AI, with each edition as host once: start, save, reload in a new room and continued play without desync. The public internet lobby was not rechecked for this build. Whether the code 13 failure is gone for affected players needs their confirmation.

Everyone in a match must use the same version because the AIs changed. Close Settlers 7 before updating. Update through the launcher or with `Setup.exe`.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
