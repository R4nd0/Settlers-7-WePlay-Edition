# WePlay rc4.18-dev.5 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er bringt die **Crossplay-Lobby**: Gold, Ubisoft-History und Steam-History spielen in einem gemeinsamen Raum, und jede Edition kann ihn eröffnen. Er enthält alles aus rc4.18-dev.4. Wer nur geprüfte Versionen möchte, bleibt unter **Updates → Release-Kanal** auf **Stable**.

- **Crossplay-Lobby für alle Editionen.** Im Tab **Privat im Internet** wählst du **Crossplay (alle Ausgaben)**. Wer eröffnet, wählt die Karte und teilt die Einladung (`weplayx2.…`); alle anderen treten mit dieser Einladung bei. Auch die Gold Edition kann jetzt eröffnen.
- **Warteraum.** Alle sehen im Launcher, wer im Raum ist und mit welcher Edition. Wer eröffnet hat, startet das Spiel mit **Partie starten**, sobald genug Spieler da sind. Nach dem Spiel bleibt der Warteraum offen. So lässt sich zum Beispiel ein Spielstand laden und weiterspielen, ohne den Raum neu aufzubauen.
- **Öffentlich auflisten (optional).** Eine Crossplay-Lobby kann in der **Öffentlichen Lobby** erscheinen. Dort sieht jede Edition, ob sie beitreten kann. Gold zeigt die Öffentliche Lobby jetzt ebenfalls, wenn Crossplay verfügbar ist.
- **Behoben:** Ein Raum mit einem freien Platz brach beim Start nach etwa 10 Sekunden ab. Das passierte, wenn eine History-Edition eröffnet hatte.
- **Behoben:** NEO-Logistik, die auf dem Kartenbildschirm gewählt wurde, ging in Crossplay-Räumen verloren.
- **Behoben:** Ein zweiter Klick auf START, während der Start noch vorbereitet wurde, ließ den Raum scheitern.
- **Karten:** Die Lobby bietet Monhaim Valley, Grassland Mesa, Twin Peaks, Glacier Vale und Tower Island an. Geprüft im Raum ist bisher Monhaim Valley.

**Geprüft:** die automatischen Tests sowie im Spiel über die Lobby: History eröffnet, Gold tritt bei, mit Computergegner und NEO-Logistik. Beide Seiten liefen synchron (318 Runden). Danach wurde der Spielstand im selben Warteraum geladen, und es ging synchron weiter (331 Runden), mit wiederhergestellter NEO-Logistik. Dieser Test lief auf einem PC über eine lokale Verbindung, nicht über das Internet.

**Alle Spieler im Crossplay-Raum brauchen rc4.18-dev.5.** Die neuen Einladungen beginnen mit `weplayx2.`, und ältere Versionen können ihnen nicht beitreten. Spiele nur mit History-Editionen funktionieren wie bisher.

Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder über `Setup.exe`.

## English

This is a pre-release on the **Development** channel. It brings the **crossplay lobby**: Gold, Ubisoft History and Steam History play in one room, and any edition can open it. It contains everything from rc4.18-dev.4. If you only want tested versions, stay on **Stable** under **Updates → Release channel**.

- **Crossplay lobby for every edition.** On the **Private Internet play** tab, choose **Crossplay (all editions)**. Whoever opens the lobby picks the map and shares the invitation (`weplayx2.…`); everyone else joins with it. The Gold Edition can now open a lobby too.
- **Waiting room.** Everyone sees in the launcher who is in the room and with which edition. The player who opened it starts the game with **Start match** once enough players are in. The waiting room stays open after the match. For example, you can load a save and continue without rebuilding the room.
- **Public listing (optional).** A crossplay lobby can appear in the **Public lobby**. There every edition sees whether it can join. Gold now shows the Public lobby too when crossplay is available.
- **Fixed:** a room with a free seat failed about 10 seconds into the start. This happened when a History edition had opened the room.
- **Fixed:** NEO Logistics chosen on the map screen was lost in crossplay rooms.
- **Fixed:** a second START click while the start was still being prepared made the room fail.
- **Maps:** the lobby offers Monhaim Valley, Grassland Mesa, Twin Peaks, Glacier Vale and Tower Island. Monhaim Valley is so far the only one tested in a room.

**Checked:** the automated tests, and in game through the lobby: History opened the lobby and Gold joined, with a computer opponent and NEO Logistics. Both sides stayed in sync (318 turns). The save was then loaded in the same waiting room and play continued in sync (331 turns), with NEO Logistics restored. This test ran on one PC over a local connection, not over the Internet.

**Everyone in a crossplay room needs rc4.18-dev.5.** The new invitations start with `weplayx2.`, and older versions cannot join them. History-only games work as before.

Close Settlers 7 before updating. Update through the launcher or with `Setup.exe`.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
