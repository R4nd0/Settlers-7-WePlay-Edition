# Settlers 7: WePlay Edition

**[Windows x64 — rc4.20 Stable](https://github.com/R4nd0/Settlers-7-WePlay-Edition/releases/download/rc4.20/Setup.exe)** · **[Linux x64 — rc4.11](https://github.com/R4nd0/Settlers-7-WePlay-Edition/releases/download/rc4.11/WePlay-rc4.11-Linux-x64.tar.gz)**

[Windows release notes](https://github.com/R4nd0/Settlers-7-WePlay-Edition/releases/tag/rc4.20) · [Windows SHA-256](https://github.com/R4nd0/Settlers-7-WePlay-Edition/releases/download/rc4.20/SHA256SUMS) · [Linux SHA-256](https://github.com/R4nd0/Settlers-7-WePlay-Edition/releases/download/rc4.11/SHA256SUMS) · [Discord](https://discord.gg/j2eQgVzssc)

The Windows launcher defaults to **Stable**. Switch to **Development** under **Updates → Release channel**. [Release channels and branches](docs/RELEASE-CHANNELS.md)

WePlay is a community launcher for **The Settlers 7 Gold Edition 1.12.1396, Ubisoft History Edition and Steam History Edition**. One Windows installer prepares a separate game copy with its own profile. You supply the original game files.

## Install or update

### Windows

1. Close WePlay and the game, then run **Setup.exe**.
2. For an update, select your existing WePlay folder. For a standalone export, select the entire export folder or its **App** folder.
3. In WePlay, select your original game or existing WePlay copy. Use **Install game** or **Update / repair**. If setup reports a long path, use **Change…** to select a shorter writable location. **Help / diagnostics** is available on the setup screen.

Requires Windows 10 build 19045 or newer, or Windows 11, on x64. Allow about 7 GB for each game copy and extra space during repair.

For support after a launcher error, a crash or a desync, choose **Save support package** in Help or Setup and share `S7-Supportpaket.zip`. It contains the diagnostic report `S7-Diagnose.json` plus the game logs, crash reports, replays and desync save of the last 7 days. If the Windows network isolation check (startup stage 11) fails during LAN or private internet startup, the report identifies the first failed socket test, the operation and any Winsock error code. If a mixed room start is refused at startup stage 15, the report names the exact reason.

The Windows setup updates the game copy's network filters to use explicit IPv4 and IPv6 address boundaries. WePlay verifies isolation at startup for every address type the PC has; IPv4 is required, IPv6 is optional, so PCs with IPv6 turned off can play too. The launcher also keeps the last confirmed graphics configuration for recovery after an early startup failure.

### Linux

Extract the Linux archive to a Linux filesystem, then run `./WePlay.sh`.
Choose your original Ubisoft or Steam History Edition or an existing WePlay
copy, and prepare a new folder. Install Wine 11 with 32-bit support and a
32-bit Vulkan driver for DXVK. Linux multiplayer uses matching Linux copies.
[Linux setup and compatibility](docs/LINUX.md)

## Play

- **Solo** for the campaign and skirmishes.
- **WePlay Online** connects Gold, Ubisoft History and Steam History in one public lobby list, in any mix. Create a lobby or join one inside the game under **WePlay Online**; no restart is needed. It needs an Internet connection. Every player needs the same WePlay version.
- **Play on LAN** needs no Internet: every PC on the same home network starts with this launcher button and finds the others in the game under **Multiplayer**. Everyone needs the same History Edition (Ubisoft with Ubisoft, Steam with Steam). [LAN guide](docs/LAN-PLAYERS.md)
- **WePlay AIs**: five new computer opponents (Kingfredo, Queen Marry X, Highpriest Fab, Lord George II, Lady Ute) in all three editions, in single player and multiplayer.
- **DXVK (compatible graphics)** is what a new installation starts with (DXVK 3.1.1), with optional ReShade effects and model detail distances up to `+400%`. Under **Settings → Graphics → Graphics mode**, choose DXVK-Async 1.10.3, DXVK-GPLAsync 2.6.2-1, or **D3D9 (legacy)**, which works without Vulkan.
- **D3D12 Remaster (recommended)** shows the game with Direct3D 12, new surfaces and light, AMD FidelityFX Super Resolution and optional frame generation (**Off / On / Auto**). It needs a fixed resolution; the launcher checks compatibility before every start and falls back to DXVK. Tested on an AMD Radeon RX 9070 XT only.

### D3D12 Remaster

New surfaces for ground, rock, water, plants and buildings, richer light and shadow, and soft changes between coarse and fine models when you zoom, all drawn while the game runs. Story, rules, models, sound and videos stay original, and players with and without it can play together. It belongs to the **Development** channel; older versions do not have it yet.

[Player guide to the remaster](docs/REMASTER-GUIDE.md#english) · [Developer documentation](docs/REMASTER.md)

[Launcher guide (German)](docs/LAUNCHER-GUIDE.md) · [Graphics help](docs/VISUAL-QUALITY.md) · [Multiplayer saves](docs/network/SAVED-GAMES.md#for-players) · [All documents](docs/README.md) · [Changelog](CHANGELOG.md)

## Modding

- [AI opponents and behavior](docs/MODDING-AI.md) explains how to extract the
  AI configuration, find a specific opponent's strategy and repack a change.
- [S7Packer 1.2](tools/s7packer/README.md) unpacks and rebuilds `.bba`
  archives, including map archives.

## Deutsch

Mit **[Setup.exe für rc4.20 Stable](https://github.com/R4nd0/Settlers-7-WePlay-Edition/releases/download/rc4.20/Setup.exe)** installierst oder aktualisierst du WePlay für **Gold Edition 1.12.1396, Ubisoft History Edition und Steam History Edition**. WePlay verwendet deine Originaldateien, um eine getrennte Spielkopie mit eigenem Profil anzulegen.

Unter **Updates → Release-Kanal** kannst du zwischen **Stable** und **Development** wechseln.

Schließe WePlay und das Spiel vor dem Update. Wähle im Installer den bisherigen WePlay-Ordner oder den vollständigen Standalone-Export. Im Launcher kannst du die vorhandene Kopie über **Aktualisieren / reparieren** übernehmen. Bei einem zu langen Zielpfad wähle über **Ändern…** einen kürzeren Ordner. **Hilfe / Diagnose** steht direkt in der Einrichtung.

Benötigt werden Windows 10 ab Build 19045 oder Windows 11 (x64) und rund 7 GB Speicherplatz für die getrennte Kopie. Bei einer Reparatur wird vorübergehend mehr Platz benötigt. Unter **Einstellungen → Grafik → Grafikmodus** kannst du für ältere Vulkan-Treiber DXVK-Async oder DXVK-GPLAsync wählen. **D3D9 (legacy)** läuft ohne Vulkan. Eine neue Installation startet mit **DXVK (kompatible Grafik)**. Empfohlen ist **D3D12 Remaster**: Direct3D 12 mit neuen Oberflächen, neuem Licht, AMD FidelityFX Super Resolution und wahlweise Frame Generation (**Aus / An / Auto**), mit fester Auflösung. Der Launcher prüft vor jedem Start, ob dieser Modus funktioniert, und startet sonst mit DXVK. Bisher nur auf einer AMD Radeon RX 9070 XT getestet.

Fünf neue **WePlay-KIs** (Kingfredo, Queen Marry X, Highpriest Fab, Lord George II, Lady Ute) stehen in allen drei Editionen im Einzel- und Mehrspieler zur Verfügung.

**WePlay Online** verbindet Gold, Ubisoft History und Steam History in einer öffentlichen Lobby-Liste, in jeder Mischung. Du erstellst eine Lobby oder trittst bei, direkt im Spiel unter **WePlay Online** und ohne Neustart. Das braucht eine Internetverbindung. **Im LAN spielen** geht ohne Internet: Alle PCs im selben Heimnetz starten mit diesem Launcher-Knopf und finden sich im Spiel unter **Mehrspieler** (alle mit derselben History Edition: Ubisoft mit Ubisoft, Steam mit Steam, [LAN-Anleitung](docs/LAN-SPIELER.md)). Alle Spieler brauchen dieselbe WePlay-Version.

Nach einem Launcher-Fehler, Absturz oder Desync speicherst du unter **Hilfe** oder direkt in der **Einrichtung** mit **Supportpaket speichern** die Datei `S7-Supportpaket.zip` für den Support. Sie enthält den Diagnosebericht `S7-Diagnose.json` und die Spiel-Logs, Absturzberichte, Replays und den Desync-Spielstand der letzten 7 Tage. Scheitert beim LAN- oder Privatraumstart die Windows-Netzisolationsprüfung (Startstufe 11), enthält er den ersten fehlgeschlagenen Socket-Test, den konkreten Aufruf und den verfügbaren Winsock-Code. Lehnt der Starter eine gemischte Partie in Startstufe 15 ab, nennt der Bericht den genauen Grund.

Die Windows-Einrichtung aktualisiert die Netzfilter der Spielkopie auf explizite IPv4- und IPv6-Adressgrenzen. WePlay prüft die Isolation beim Spielstart für jede Adressart, die der PC hat. IPv4 ist Pflicht, IPv6 optional, daher funktionieren auch PCs mit abgeschaltetem IPv6. Der Launcher sichert zudem die letzte bestätigte Grafikkonfiguration.

### D3D12 Remaster

Neue Oberflächen für Boden, Fels, Wasser, Pflanzen und Gebäude, reicheres Licht und Schatten und weiche Übergänge zwischen groben und feinen Modellen beim Zoomen, alles gezeichnet, während das Spiel läuft. Geschichte, Regeln, Modelle, Ton und Videos bleiben original, und Spieler mit und ohne Remaster können zusammen spielen. Es gehört zum Kanal **Development**; ältere Versionen haben es noch nicht.

[Anleitung zum Remaster](docs/REMASTER-GUIDE.md)

[Launcher-Anleitung](docs/LAUNCHER-GUIDE.md) · [Update und Wiederherstellung](docs/UPDATE-RECOVERY.md) · [Alle Dokumente](docs/README.md) · [Änderungen je Version](CHANGELOG.md)

**Modding:** [KI-Gegner und Verhalten bearbeiten](docs/MODDING-AI.md) · [Spielarchive entpacken und neu packen](tools/s7packer/README.md)

**Linux:** Das [rc4.11-Linux-Paket](https://github.com/R4nd0/Settlers-7-WePlay-Edition/releases/download/rc4.11/WePlay-rc4.11-Linux-x64.tar.gz) entpacken und `./WePlay.sh` starten. Es unterstützt History Edition unter Wine oder Proton. Die gemischten Gold-/History-Räume sind eine Windows-Funktion. [Linux-Anleitung](docs/LINUX.md)

## Credits

[Release archive](https://github.com/R4nd0/Settlers-7-WePlay-Edition/releases)

Thanks to **[Eisenmonoxid](https://github.com/Eisenmonoxid)** for [S7Patcher](https://github.com/Eisenmonoxid/S7Patcher) and [S7Packer](https://github.com/Eisenmonoxid/S7Packer). An independent community project maintained by **R4nd0 / WePlay Community**. [Credits and third-party notices](CREDITS.md) · [MIT license](LICENSE)
