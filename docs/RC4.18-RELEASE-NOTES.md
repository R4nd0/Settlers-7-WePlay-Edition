# WePlay rc4.18 für Windows (Stable)

Neue Stable-Version nach rc4.17. Sie enthält alles aus den Development-Ständen rc4.18-dev.1 bis rc4.18-dev.6.

- **Crossplay-Lobby für alle Editionen.** Gold, Ubisoft-History und Steam-History spielen in einem Raum, und jede Edition kann ihn eröffnen. Im Tab **Privat im Internet** wählst du **Crossplay (alle Ausgaben)**, wählst die Karte und teilst die Einladung (`weplayx2.…`). Ein Warteraum zeigt, wer mit welcher Edition da ist; nach dem Spiel bleibt er offen, etwa um einen Spielstand zu laden. Optional erscheint die Lobby in der **Öffentlichen Lobby**, auch für Gold.
- **Versionsauswahl.** Unter **Updates → Versionsauswahl anzeigen** kannst du jede signierte Version installieren, auch eine ältere, und danach wieder auf die neueste wechseln.
- **Stärkere WePlay-KIs.** Die fünf WePlay-KIs verfolgen Siegpunkte schneller, greifen alle an, nutzen Fischgründe und halten wachsende Lagerziele.
- **Schneller Spielstart.** Vor dem Start prüft der Launcher nur noch Dateien, die sich seit der letzten vollen Prüfung geändert haben. Auf Festplatten fällt die Wartezeit von mehreren Minuten weg. Updates zeigen ein kleines Fortschrittsfenster.
- **Supportpaket mit einem Klick** unter Hilfe/Einrichtung, ohne Windows-Benutzer- und Computernamen.
- **Behoben:** Start mit `network_isolation_unavailable` (Windows-Code 13) auf manchen Windows-Installationen; klare Meldung für Spielordner in OneDrive und anderen Cloud-Ordnern; Räume mit freiem Platz brachen beim Start ab; NEO-Logistik ging in Crossplay-Räumen verloren; doppelter START-Klick ließ den Raum scheitern.

**Geprüft:** die automatischen Tests, Updates von rc4.17 und von den Development-Ständen, eine gemischte Partie mit Gold, Ubisoft-History und Steam-History plus Computergegner, in der jede Edition einmal Host war (speichern, in einem neuen Raum laden, synchron weiterspielen), das Auflisten und Beitreten von Crossplay-Lobbys im öffentlichen Verzeichnis sowie der Wechsel zu einer älteren Version und zurück. Crossplay-Räume liefen auf einem PC; ein Test über das Internet zwischen zwei PCs steht noch aus.

**Alle Spieler in einem Mehrspielerraum brauchen dieselbe Version.** Die Spielkopie wird nach dem Update von rc4.17 einmal neu aufgebaut. Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder starte `Setup.exe`.

## English

New Stable version after rc4.17. It contains everything from the Development builds rc4.18-dev.1 to rc4.18-dev.6.

- **Crossplay lobby for every edition.** Gold, Ubisoft History and Steam History play in one room, and any edition can open it. On **Private Internet play**, choose **Crossplay (all editions)**, pick the map and share the invitation (`weplayx2.…`). A waiting room shows who is in and with which edition; it stays open after the match, for example to load a save. Optionally the lobby appears in the **Public lobby**, Gold included.
- **Version selection.** Under **Updates → Show version selection** you can install any signed version, older ones included, and switch back to the newest afterwards.
- **Stronger WePlay AIs.** The five WePlay AIs go for victory points faster, all attack, use fishing grounds and keep growing stock targets.
- **Fast game start.** Before a start the launcher only re-checks files that changed since the last full check. The wait of several minutes on hard disks is gone. Updates show a small progress window.
- **One-click support package** under Help/Setup, without Windows user and computer names.
- **Fixed:** starts failing with `network_isolation_unavailable` (Windows code 13) on some Windows installations; a clear message for game folders in OneDrive and other cloud folders; rooms with a free seat failed at the start; NEO Logistics was lost in crossplay rooms; a double START click made the room fail.

**Checked:** the automated tests, updates from rc4.17 and from the Development builds, a mixed match with Gold, Ubisoft History and Steam History plus a computer opponent with each edition as host once (save, load in a new room, continue in sync), listing and joining crossplay lobbies in the public directory, and switching to an older version and back. Crossplay rooms ran on one PC; a test over the Internet between two PCs is still pending.

**Everyone in a multiplayer room needs the same version.** The game copy is rebuilt once after updating from rc4.17. Close Settlers 7 before updating. Update through the launcher or start `Setup.exe`.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
