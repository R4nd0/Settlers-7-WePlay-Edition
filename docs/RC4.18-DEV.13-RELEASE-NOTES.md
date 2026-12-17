# WePlay rc4.18-dev.13 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.11.

- **WePlay Online ohne Zwischenfenster.** Lobby erstellen und beitreten läuft im Spiel mit zwei Klicks. Eine Statuszeile sagt, was gerade passiert oder warum es nicht geklappt hat; danach kannst du es sofort noch einmal versuchen.
- **Internetverbindung einmal erlauben.** Der Launcher fragt vor dem ersten Start einmal und merkt sich die Antwort. Über dem laufenden Spiel öffnet sich kein Dialog mehr.
- **Nächste Lobby ohne Neustart.** Nach einer Lobby oder Partie kannst du im selben Spiel wieder eine Lobby erstellen oder einer beitreten. Geht das im Einzelfall nicht, startet WePlay das Spiel auf einen Klick neu.
- **Als Host direkt zur Kartenwahl.** Nach „Lobby erstellen“ landest du auf dem Karten- und Platz-Bildschirm statt im Sitzungsbrowser.
- **Nur beitretbare Lobbys in der Liste.** Eine Lobby erscheint erst, wenn der Raum des Hosts steht, und verschwindet, wenn der Host sie verlässt.
- **Nur noch eine Windows-Abfrage.** Der Launcher fragt beim Start einmal nach Administratorrechten. Danach laufen Netzwerkregel, privates LAN, Internetraum und Spielstart ohne weitere Abfrage; das Spiel läuft dabei ebenfalls mit Administratorrechten. Lehnst du die Abfrage ab, startet der Launcher nicht.
- **Firewall-Regeln vorab.** Der Launcher legt die Windows-Firewall-Regeln für Spiel, LAN und Internetraum vor dem Spielstart an, auch für die neue Spielkopie nach jedem Update, damit Windows während des Spiels nicht nachfragt. Bei der Einrichtung abwählbar; dann kann Windows im Spiel fragen.
- **Neutraler Lobby-Titel.** In der Liste steht nicht mehr dein Spielername, sondern „WePlay Lobby“ mit einer Kennung. Erlaubnis und eigener Titel: Einstellungen, Netzwerk.

**Bekannte Grenzen:** Fehlt die Erlaubnis für die Internetverbindung, musst du das Spiel beenden, sie im Launcher geben und neu starten. Als Gast mit der Gold Edition kann nach einer Lobby ein Neustart von Hand nötig sein; das Spiel sagt es dann. Wird der Launcher eines Hosts hart beendet, bleibt seine Lobby bis zu 45 Sekunden gelistet. Mit On12 kann eine Windows-Sicherheitsabfrage während des Spiels das Spiel beenden. Ein Spiel auf einem zugeordneten Netzlaufwerk ist für den Administrator-Launcher unter Umständen nicht sichtbar.

**Alle Spieler in einem Mehrspielerraum brauchen dieselbe Spielversion.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.11.

- **WePlay Online without windows in between.** Creating and joining a lobby takes two clicks inside the game. A status line says what is happening or why it did not work; you can then try again at once.
- **Allow the Internet connection once.** The launcher asks once before the first start and remembers the answer. No dialog opens on top of the running game.
- **Next lobby without a restart.** After a lobby or a match you can create or join another lobby in the same game. Where that is not possible, WePlay restarts the game with one click.
- **As host straight to the map choice.** After "Create lobby" you land on the map and seat screen instead of the session browser.
- **Only joinable lobbies in the list.** A lobby appears once the host's room exists and disappears when the host leaves it.
- **Only one Windows prompt.** The launcher asks for administrator rights once at start. After that the network rule, private LAN, the Internet room and the game start run without further prompts; the game then runs with administrator rights too. If you decline the prompt, the launcher does not start.
- **Firewall rules up front.** The launcher creates the Windows Firewall rules for the game, LAN and the Internet room before the game starts, also for the new game copy after every update, so Windows does not ask while the game runs. Can be deselected during setup; Windows may then ask inside the game.
- **Neutral lobby title.** The list no longer shows your player name but "WePlay Lobby" with a tag. Permission and a title of your own: Settings, Network.

**Known limits:** Without the permission for the Internet connection you have to quit the game, give it in the launcher and start again. As a guest with the Gold Edition a manual restart can be needed after a lobby; the game then says so. When a host's launcher is killed, its lobby stays listed for up to 45 seconds. With On12 a Windows security prompt during the game can end the game. A game on a mapped network drive may not be visible to the administrator launcher.

**Everyone in a multiplayer room needs the same game version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
