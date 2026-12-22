# WePlay rc4.19 für Windows (Stable)

Neue Stable-Version nach rc4.17. Der Schwerpunkt ist **WePlay Online**: Gold, Ubisoft History und Steam History spielen zusammen, und du erstellst oder findest Partien direkt im Spiel. rc4.18 war nur kurz als Stable verfügbar und ist hier enthalten, ebenso alle Development-Stände bis rc4.18-dev.24.

**Vor dem Update lesen**

- **Es gibt zwei Startknöpfe.** **S7 starten** ist für Einzelspieler und WePlay Online. **Im LAN spielen** ist für Partien im eigenen Heimnetz ohne Internet (nur History Editions). Im Hauptmenü ist jeweils nur der passende Mehrspieler-Eintrag aktiv.
- **Private Internetspiele mit Einladung gibt es nicht mehr.** Internetpartien stehen in der öffentlichen Lobby-Liste. Dort ist auch der Spielername des Hosts zu sehen, solange du im Launcher keinen eigenen Lobby-Titel einträgst.
- **Alle Mitspieler brauchen rc4.19.** Jede Spielkopie muss einmal über **Aktualisieren / reparieren** erneuert werden. Spielstände und Einstellungen bleiben erhalten.

## WePlay Online

- **Crossplay in jeder Mischung.** Alle drei Editionen können beitreten und eine Lobby erstellen.
- **Alles im Spiel.** Unter **WePlay Online** im Hauptmenü siehst du die offenen Lobbys, trittst bei oder erstellst eine eigene. Das Spiel muss dafür nicht neu starten, auch nicht für die nächste Partie.
- **Freie Kartenwahl.** Der Host wählt eine Karte im Karten-Browser des Spiels. Sie gibt die Plätze vor. Freie Plätze kann der Host mit Computerspielern besetzen.
- **Beitreten bis zum Start.** Gäste sitzen sofort in der Lobby des Hosts und können nachkommen, bis er START drückt.
- **Klare Rückmeldungen.** Eine Statuszeile zeigt, was gerade passiert oder warum etwas nicht geklappt hat.

## LAN

- **Im LAN spielen** wie in rc4.17: Alle PCs im selben Heimnetz starten mit diesem Knopf und finden sich im Spiel unter **Mehrspieler**. Eine Internetverbindung ist nicht nötig. Alle brauchen dieselbe History Edition: Ubisoft mit Ubisoft, Steam mit Steam. Verschiedene Editionen spielen über WePlay Online zusammen.
- **WePlay Online und LAN stören sich nicht mehr.** Mehrere PCs im selben Netz können unabhängig voneinander WePlay Online spielen.

## Launcher

- **Aufgeräumte Oberfläche.** Drei Reiter: Start, Einstellungen und Hilfe. Die Startknöpfe sind von überall erreichbar.
- **Windows fragt nur noch einmal, beim Start des Launchers.** Danach laufen Netzwerkregeln und Spielstart ohne weitere Abfrage. Launcher und Spiel laufen dafür mit Administratorrechten.
- **Schnellerer Spielstart.** Der Launcher prüft nur noch Dateien, die sich seit der letzten vollständigen Prüfung geändert haben.
- **Start auch bei wenig freiem Arbeitsspeicher.** Der Launcher verweigert den Start nur noch, wenn Windows insgesamt fast keinen Speicher mehr frei hat.
- **Versionsauswahl.** Unter **Einstellungen → Updates** kannst du auch eine ältere Version installieren und wieder zurückwechseln.
- **Supportpaket mit einem Klick** unter **Hilfe**.

## Spiel

- **Stärkere WePlay-KIs.** Die fünf WePlay-KIs verfolgen Siegpunkte schneller, greifen an und nutzen Fischgründe.
- **Einfaches Hauptmenü als Standard.** Wer das 3D-Menü gewählt hat, behält es. Im Hauptmenü der History Edition sind Münzzähler, Symbole im Namensbanner und **Schnelles Spiel** entfernt.

## Behoben

- In gemischten Partien liefen die Welten auseinander (Desync), sobald ein Spieler baute.
- WePlay-Online-Räume brachen nach START ab, wenn Plätze frei waren. Betroffen waren vor allem Karten mit festen Teams wie Twin Peaks.
- Die NEO-Logistik ging in gemischten Räumen verloren.
- Der Start scheiterte auf manchen Windows-Installationen mit `network_isolation_unavailable`.
- Für Spielordner in OneDrive und anderen Cloud-Ordnern gibt es jetzt eine klare Meldung.

## Geprüft und noch offen

**Geprüft:** eine Partie zwischen zwei PCs, in der beide Spieler gebaut haben, ohne Desync. Dazu auf einem PC fünf Partien hintereinander ohne Neustart zwischen Ubisoft History und Steam History, auf vier Karten, mit und ohne Computergegner und mit beiden als Host, sowie Gold als Gast bei Ubisoft History. Für das LAN der Weg über **Im LAN spielen** bis in die Spielwelt, auf einem PC gegen den Computer.

**Mit dieser Version noch nicht im Spiel geprüft:** Gold als Host, eine LAN-Partie zwischen zwei PCs, Lobbys mit drei oder mehr menschlichen Spielern und das Laden eines Mehrspieler-Spielstands in einer WePlay-Online-Lobby.

**Bekannte Grenzen:** Beim ersten Start einer Partie kann der Ladebildschirm ein bis zwei Minuten dauern, weil die Grafikkarte Shader vorbereitet. Hast du die Internetverbindung im Launcher nicht erlaubt, musst du das Spiel beenden, sie dort erlauben und neu starten.

Schließe Siedler 7 vor dem Update. Aktualisiere über den Launcher oder starte `Setup.exe`.

## English

New Stable version after rc4.17. The focus is **WePlay Online**: Gold, Ubisoft History and Steam History play together, and you create or find matches inside the game. rc4.18 was available as Stable only briefly and is included here, as are all Development builds up to rc4.18-dev.24.

**Read this before updating**

- **There are two start buttons.** **Start S7** is for single player and WePlay Online. **Play on LAN** is for matches on your own home network without Internet (History Editions only). The main menu enables only the matching multiplayer entry.
- **Private Internet matches with an invitation are gone.** Internet matches appear in the public lobby list. It also shows the host's player name unless you enter your own lobby title in the launcher.
- **Every player needs rc4.19.** Each game copy has to be renewed once with **Update / repair**. Saves and settings are kept.

### WePlay Online

- **Crossplay in any mix.** All three editions can join and create a lobby.
- **Everything inside the game.** **WePlay Online** in the main menu lists the open lobbies; join one or create your own. The game does not have to restart, not even for the next match.
- **Free choice of map.** The host picks a map in the game's own map browser. The map sets the seats, and the host can fill free seats with computer players.
- **Join until the start.** Guests sit in the host's lobby at once and can follow until the host presses START.
- **Clear feedback.** A status line says what is happening or why something did not work.

### LAN

- **Play on LAN** as in rc4.17: every PC on the same home network starts with this button and finds the others in the game under **Multiplayer**. No Internet connection is needed. Everyone needs the same History Edition: Ubisoft with Ubisoft, Steam with Steam. Different editions play together through WePlay Online.
- **WePlay Online and LAN no longer get in each other's way.** Several PCs on one network can play WePlay Online independently.

### Launcher

- **Tidier interface.** Three tabs: Start, Settings and Help. The start buttons are within reach from everywhere.
- **Windows asks only once, when the launcher starts.** Network rules and the game start need no further prompt. The launcher and the game run with administrator rights for this.
- **Faster game start.** The launcher only checks files that changed since the last full check.
- **Starts with little free memory too.** The launcher refuses the start only when Windows has almost no memory left overall.
- **Version selection.** Under **Settings → Updates** you can also install an older version and switch back.
- **Support package with one click** under **Help**.

### Game

- **Stronger WePlay AIs.** The five WePlay AIs go for victory points faster, attack and use fishing grounds.
- **Simple main menu by default.** If you chose the 3D menu, you keep it. The coin counter, the icons in the name banner and **Quick game** are gone from the History Edition's main menu.

### Fixed

- In mixed matches the worlds drifted apart (desync) as soon as a player built something.
- WePlay Online rooms dropped after START when seats were free, mostly on maps with fixed teams such as Twin Peaks.
- NEO logistics got lost in mixed rooms.
- The start failed with `network_isolation_unavailable` on some Windows installations.
- Game folders in OneDrive and other cloud folders now get a clear message.

### Checked and still open

**Checked:** a match between two PCs in which both players built, without a desync. Also, on one PC, five matches in a row without a restart between Ubisoft History and Steam History, on four maps, with and without computer opponents and with each of them as host, and Gold as a guest of Ubisoft History. For LAN, the way from **Play on LAN** into the game world, on one PC against the computer.

**Not checked in the game with this version yet:** Gold as host, a LAN match between two PCs, lobbies with three or more human players, and loading a multiplayer save in a WePlay Online lobby.

**Known limits:** the first start of a match can stay on the loading screen for one to two minutes while the graphics card prepares shaders. If you did not allow the Internet connection in the launcher, quit the game, allow it there and start again.

Close Settlers 7 before updating. Update through the launcher or run `Setup.exe`.

Bei Problemen hilft das Supportpaket (`S7-Supportpaket.zip` mit `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (`S7-Supportpaket.zip` with `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
