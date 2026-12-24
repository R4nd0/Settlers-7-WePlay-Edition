# WePlay rc4.20-dev.2 für Windows (Development)

Dieser Vorabstand auf dem Kanal **Development** enthält alles aus rc4.20-dev.1.

- **Mehrspieler-Spielstand laden.** Der Host kann in WePlay Online einen Spielstand laden. Jeder Spieler bekommt den Platz mit seinem Namen, und die Lobby zeigt, wer noch fehlt.
- **Gold als Host und drei Spieler.** Ubisoft History, Steam History und Gold spielen zusammen, jede Edition kann hosten.
- **Der Raum bleibt offen, wenn ein Gast geht.** Die anderen Gäste behalten ihren Platz, auch nach einem Absturz oder einer kurzen Verbindungsstörung.
- **Computerspieler auf jedem Platz.** Der Host kann sie vor, während und nach einem Beitritt hinzufügen.
- **Neue Partie ohne Neustart**, auch nach einer geladenen Partie und mit Gold.
- **Desync zwischen Gold und History behoben**, der nach einem Lagerhaus-Auftrag auftrat.
- **Kein Hängen im Ladebildschirm mehr** nach einem geladenen Spielstand. Das betraf auch LAN-Partien.
- **Klarere Lobby.** Sie nennt den Grund, wenn ein Beitritt oder START nicht klappt, und erscheint in der Sprache des Spiels.
- **Launcher.** Schnellerer Start, bessere Darstellung bei Windows-Skalierung und verständlichere Meldungen. Eine gelöschte alte Spielkopie blockiert ihn nicht mehr.
- **Deinstallation.** Sie zeigt ihren Fortschritt und lässt sich wiederholen.

Im Spiel geprüft, auf einem PC: alle drei Editionen als Host, Partien zu dritt mit Computerspieler, Laden eines Spielstands, Verlassen und erneuter Beitritt. Alle Partien liefen ohne Desync.

**Bekannte Grenzen**

- Noch nicht im Spiel geprüft: eine Partie dieses Stands über das Internet, das Entfernen eines Spielers durch den Host sowie Partien mit festen Teams als Online-Host.
- Verliert ein Gast die Verbindung, während der Spielstand übertragen wird, endet der Raum.
- Die Korrektur verschobener Streifen an der Minimap bei Bildbreiten über 3276 Pixeln ist noch nicht im Spiel bestätigt.

**Alle Spieler in einem WePlay-Online-Raum brauchen denselben Stand.** Schließe Siedler 7 vor dem Update und klicke danach einmal auf „Aktualisieren / reparieren“.

## English

This pre-release on the **Development** channel contains everything from rc4.20-dev.1.

- **Load a multiplayer save.** The host can load a save in WePlay Online. Every player gets the seat with their name, and the lobby shows who is missing.
- **Gold as host, and three players.** Ubisoft History, Steam History and Gold play together, and each edition can host.
- **The room stays open when a guest leaves.** The other guests keep their seats, also after a crash or a short connection problem.
- **Computer players on any seat.** The host can add them before, during and after a join.
- **New match without a restart**, also after a loaded match and with Gold.
- **Desync between Gold and History fixed**, which followed a storehouse order.
- **No more hanging loading screen** after a loaded save. This also affected LAN matches.
- **Clearer lobby.** It names the reason when a join or START fails and uses the game's language.
- **Launcher.** Faster start, better display with Windows scaling and clearer messages. A deleted old game copy no longer blocks it.
- **Uninstall.** It shows its progress and can be repeated.

Checked in the game on one PC: all three editions as host, three-player matches with a computer player, loading a save, leaving and joining again. All matches ran without a desync.

**Known limits**

- Not checked in the game yet: a match of this build over the Internet, the host removing a player, and matches with fixed teams as online host.
- If a guest loses the connection while the save is being sent, the room ends.
- The fix for displaced strips at the minimap on pictures wider than 3276 pixels is not confirmed in the game yet.

**Everyone in a WePlay Online room needs the same build.** Close Settlers 7 before updating, then click "Update / repair" once.

Bei Problemen hilft das Supportpaket (`S7-Supportpaket.zip` mit `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (`S7-Supportpaket.zip` with `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
