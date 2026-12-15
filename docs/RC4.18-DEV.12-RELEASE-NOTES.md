# WePlay rc4.18-dev.12 für Windows (Development)

Dies ist ein Vorabstand auf dem Kanal **Development**. Er enthält alles aus rc4.18-dev.11.

- **Nur noch eine Windows-Abfrage.** Der Launcher fragt beim Start einmal nach Administratorrechten. Danach laufen Netzwerkregel (Netzisolation), privates LAN, EasyTier-Internetraum und Spielstart ohne weitere Abfrage. Das Spiel läuft dabei ebenfalls mit Administratorrechten. Lehnst du die Abfrage ab, startet der Launcher nicht.

**Bekannte Grenzen:** „Lobby erstellen“ im Spiel ist mit On12 noch nicht in einem Produkt-Lauf geprüft. Ein Spiel auf einem zugeordneten Netzlaufwerk ist für einen Administrator-Launcher unter Umständen nicht sichtbar. Die Abfrage selbst nennt weiterhin „Python“ für den EasyTier-Helfer nur, wenn der Launcher ohne Administratorrechte gestartet wurde.

**Alle Spieler in einem Mehrspielerraum brauchen dieselbe Spielversion.** Schließe Siedler 7 vor dem Update.

## English

Pre-release on the **Development** channel. Contains everything from rc4.18-dev.11.

- **Only one Windows prompt.** The launcher asks for administrator rights once at start. After that the network rule (network isolation), private LAN, the EasyTier Internet room and game start run without further prompts. The game then runs with administrator rights too. If you decline the prompt, the launcher does not start.

**Known limits:** "Create lobby" inside the game with On12 is not yet verified in a product run. A game on a mapped network drive may not be visible to an administrator launcher. The EasyTier helper only shows up as "Python" in a prompt when the launcher was started without administrator rights.

**Everyone in a multiplayer room needs the same game version.** Close Settlers 7 before updating.

Bei Problemen hilft das Supportpaket (oder die Datei `S7-Diagnose.json`) aus dem Launcher bei der Fehlersuche. / If something goes wrong, the launcher's support package (or `S7-Diagnose.json`) helps with troubleshooting.

[Launcher-Anleitung / Launcher guide](LAUNCHER-GUIDE.md)
