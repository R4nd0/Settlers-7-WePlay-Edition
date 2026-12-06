# WePlay rc4.17-dev.2 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.17-dev.1 und behebt Fehler beim Speichern von Mehrspielerpartien, beim Erstellen gemischter Partien und beim ersten Verbindungsaufbau. Wer nur geprüfte Versionen möchte, bleibt unter **Updates → Release-Kanal** auf **Stable**.

- **Mehrspieler-Speichern funktioniert wieder, wenn beim Start ein Platz frei war.** Blieb in der Lobby ein Platz offen (zum Beispiel zwei Spieler, eine KI und ein leerer Platz), scheiterte in dieser Partie jede Sicherung, automatisch wie manuell, mit der Meldung „Die Mehrspieler-Sicherung konnte nicht vorbereitet werden“. Ein beim Start offener Platz zählt jetzt als geschlossen, wie im Spiel selbst.
- **Diese Meldung erscheint beim automatischen Speichern nur noch einmal pro Partie.** Bisher kam sie alle fünf Minuten erneut. Scheitert eine manuelle Sicherung, meldet das Spiel das weiterhin jedes Mal.
- **Gemischte Partien auf PCs ohne IPv6.** „Privates Internetspiel“ brach direkt nach „Spiel wird gestartet“ ab (`operation_failed`, Startstufe 15), wenn auf dem PC IPv6 abgeschaltet war. Die Netzsperre des Spiels muss jetzt nur für die Adressarten bestätigt werden, die der PC tatsächlich hat. IPv4 bleibt Pflicht. Lehnt der Starter einen Start in dieser Stufe ab, steht der genaue Grund jetzt in der Diagnose.
- **Erster Verbindungsaufbau auf frisch installiertem Windows.** Auf einem neuen Windows fehlte anfangs das Stammzertifikat für das Lobby-Verzeichnis und den Update-Dienst; der erste Abruf schlug mit „Verzeichnis nicht erreichbar“ fehl. Der Launcher lässt Windows das fehlende Stammzertifikat jetzt einmal nachladen und prüft die Verbindung danach wieder vollständig.
- **Versionsanzeige.** Launcher und Lobby-Verzeichnis zeigen den Stand jetzt genau so wie das Release, also zum Beispiel `rc4.17-dev.2`, ohne vorangestelltes `2.0.0`. Ältere Launcher finden Updates und öffentliche Lobbys weiterhin.

**Geprüft:** die automatischen Tests, die Testsuiten beider neuen Startadapter und eine Partie über eine öffentliche EasyTier-Lobby mit zwei Spielern, einer KI und einem offenen Platz, in der vorher jede Sicherung scheiterte.

Alle Mitspieler einer Partie sollten dieselbe Version nutzen. Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder über `Setup.exe`.

## English

This is a pre-release on the **Development** channel. It contains everything from rc4.17-dev.1 and fixes multiplayer saving, starting mixed matches and the first connection. If you only want tested versions, stay on **Stable** under **Updates → Release channel**.

- **Multiplayer saving works again when a slot was open at the start.** If a lobby slot stayed open (for example two players, one AI and an empty slot), every save in that match failed, automatic and manual, with "the multiplayer save could not be prepared". A slot that is open at the start now counts as closed, as it does in the game itself.
- **The message now appears once per match for autosaves.** Until now it came back every five minutes. A failed manual save is still reported every time.
- **Mixed matches on PCs without IPv6.** "Private Internet play" stopped right after "Starting game" (`operation_failed`, start stage 15) when IPv6 was turned off on the PC. The game's network lock now has to be confirmed only for the address types the PC actually has. IPv4 stays required. If the starter refuses a start at this stage, the diagnostics now name the exact reason.
- **First connection on a freshly installed Windows.** A new Windows lacked the root certificate for the lobby directory and the update service at first, so the first request failed with "directory unavailable". The launcher now lets Windows fetch the missing root certificate once and then verifies the connection in full again.
- **Version label.** The launcher and the lobby directory now show the version exactly as the release, for example `rc4.17-dev.2`, without a leading `2.0.0`. Older launchers still find updates and public lobbies.

**Checked:** the automated tests, the test suites of both new starter adapters and a match through a public EasyTier lobby with two players, one AI and an open slot, where every save used to fail.

All players in a match should use the same version. Close Settlers 7 before updating. Update through the launcher or with `Setup.exe`.

Bei Problemen hilft die Datei `S7-Diagnose.json` aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's `S7-Diagnose.json` helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
