# WePlay rc4.17 für Windows (Stable)

Neue Stable-Version nach rc4.16. Sie enthält alles aus den Development-Ständen rc4.17-dev.1 und rc4.17-dev.2.

- **Mehrspieler-Speichern funktioniert wieder, wenn beim Start ein Platz frei war.** Blieb in der Lobby ein Platz offen (zum Beispiel zwei Spieler, eine KI und ein leerer Platz), scheiterte in dieser Partie jede Sicherung mit „Die Mehrspieler-Sicherung konnte nicht vorbereitet werden“. Ein beim Start offener Platz zählt jetzt als geschlossen, wie im Spiel selbst.
- **Die Meldung erscheint beim automatischen Speichern nur noch einmal pro Partie** statt alle fünf Minuten. Eine gescheiterte manuelle Sicherung meldet das Spiel weiterhin jedes Mal.
- **Gemischte Partien auf PCs ohne IPv6.** „Privates Internetspiel“ brach direkt nach „Spiel wird gestartet“ ab (`operation_failed`, Startstufe 15), wenn IPv6 abgeschaltet war. Die Netzsperre des Spiels muss jetzt nur für die Adressarten bestätigt werden, die der PC hat; IPv4 bleibt Pflicht. Lehnt der Starter einen Start in dieser Stufe ab, steht der genaue Grund in der Diagnose.
- **Erster Verbindungsaufbau auf frisch installiertem Windows.** Fehlte anfangs das Stammzertifikat für Lobby-Verzeichnis und Update-Dienst, lässt der Launcher Windows es jetzt einmal nachladen und prüft die Verbindung danach wieder vollständig.
- **Versionsanzeige** ohne vorangestelltes `2.0.0`, also zum Beispiel `rc4.17`. Ältere Launcher finden Updates und öffentliche Lobbys weiterhin.
- **Weniger Schattenflimmern** auf Felsen und Gebäuden in allen drei Editionen, unter DXVK und On12.
- **On12 (experimentell): ruhiges Standbild.** Bei stehender Kamera oder Pause flimmern Bäume, Felsen und Kanten nicht mehr; nach einer Kamerafahrt ist das Bild nach etwa einer halben Sekunde ruhig.

**Geprüft:** die automatischen Tests, die Testsuiten beider Startadapter, ein Update von rc4.16 mit erhaltenen Einstellungen und Spielständen, eine gemischte Partie mit Gold, Ubisoft History und Steam History, in der jede Edition einmal Host war (speichern, neu laden, weiterspielen ohne Abweichung), und eine Partie über eine öffentliche EasyTier-Lobby mit zwei Spielern, einer KI und einem offenen Platz mit automatischer und manueller Sicherung.

Alle Mitspieler einer gemischten Partie brauchen dieselbe Version. Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder starte `Setup.exe`. Wähle bei Nachfrage **Aktualisieren / Reparieren**, damit Spielkopie, Spielstände und Einstellungen übernommen werden.

## English

New Stable version after rc4.16. It contains everything from the Development builds rc4.17-dev.1 and rc4.17-dev.2.

- **Multiplayer saving works again when a slot was open at the start.** If a lobby slot stayed open (for example two players, one AI and an empty slot), every save in that match failed with "the multiplayer save could not be prepared". A slot that is open at the start now counts as closed, as it does in the game itself.
- **The message appears once per match for autosaves** instead of every five minutes. A failed manual save is still reported every time.
- **Mixed matches on PCs without IPv6.** "Private Internet play" stopped right after "Starting game" (`operation_failed`, start stage 15) when IPv6 was turned off. The game's network lock now has to be confirmed only for the address types the PC has; IPv4 stays required. If the starter refuses a start at this stage, the diagnostics name the exact reason.
- **First connection on a freshly installed Windows.** If the root certificate for the lobby directory and the update service was missing at first, the launcher now lets Windows fetch it once and then verifies the connection in full again.
- **Version label** without a leading `2.0.0`, for example `rc4.17`. Older launchers still find updates and public lobbies.
- **Less shadow flicker** on rocks and buildings in all three editions, under DXVK and On12.
- **On12 (experimental): calm still image.** With a still camera or a paused game, trees, rocks and edges no longer shimmer; after a camera move the image is calm after about half a second.

**Checked:** the automated tests, the test suites of both starter adapters, an update from rc4.16 with settings and saves kept, a mixed match with Gold, Ubisoft History and Steam History where each edition hosted once (save, reload, continue without divergence), and a match through a public EasyTier lobby with two players, one AI and an open slot with autosave and manual save.

Everyone in a mixed match needs the same version. Close Settlers 7 before updating. Update through the launcher or run `Setup.exe`. If prompted, choose **Update / repair** to carry over your game copy, saves and settings.

Bei Problemen hilft die Datei `S7-Diagnose.json` aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's `S7-Diagnose.json` helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
