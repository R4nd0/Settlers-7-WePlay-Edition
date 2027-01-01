# Changelog

What changed for players, newest version first. Dates are the dates of the Git tags. Downloads: [release archive](https://github.com/R4nd0/Settlers-7-WePlay-Edition/releases).

- From rc4.00 on every version is described in German and English. Most older versions exist in English only, rc3.26 in German only; they are not translated afterwards.
- Development builds (`-dev.N`) are folded into the Stable version they led to. Numbers without notes (for example rc4.15) are left out.
- **Rule for every version: all players in one multiplayer match need the same WePlay version.** After most updates the launcher offers **Update / repair** once; it renews your separate game copy and keeps saves and settings. Close Settlers 7 before updating.
- Regel für jede Version: Alle Spieler einer Mehrspielerpartie brauchen dieselbe WePlay-Version. Nach den meisten Updates bietet der Launcher einmal **Aktualisieren / reparieren** an; Spielstände und Einstellungen bleiben erhalten. Schließe Siedler 7 vor dem Update.

## rc4.24 (2027-01-01)

Stable. [Notes](docs/RC4.24-RELEASE-NOTES.md)

**Deutsch**

- **Im LAN spielen:** Auf Karten mit mehr als vier Plätzen konnte niemand dem Spiel beitreten. Das geht jetzt mit bis zu acht Spielern.
- **WePlay Online:** Räume mit mehr als vier Plätzen fehlten in der Partieliste („nicht erreichbar oder voll“). Der Listendienst ist seit dem 1. Januar 2027 aktualisiert, dafür ist kein Update nötig.

**English**

- **Play on LAN:** nobody could join a game on a map with more than four seats. This now works with up to eight players.
- **WePlay Online:** rooms with more than four seats were missing in the game list ("cannot be reached or is full"). The list service was updated on 1 January 2027; that needs no update of WePlay.

## rc4.23 (2027-01-01)

Stable. [Notes](docs/RC4.23-RELEASE-NOTES.md)

**Deutsch**

- **Bis zu acht Spieler:** Menschen und Computerspieler, Ubisoft, Steam und Gold gemischt. Lobby, Handelsbrett, Siegpunkte und Bericht zeigen alle acht. Neue Farben: Orange und Weiß.
- **Neue Karten:** WP_Fünfte Krone, WP_Sandhafen (5 Spieler), WP_Zwillingsküste, WP_Zwei Tafelberge (6), WP_Vier Vulkane, WP_Klostergrat (8).
- **Map-Forge-Regeln** gelten jetzt für alle: Der Gastgeber schickt seine Siegpunkte und Startbedingungen an die Mitspieler, auch beim Laden eines Spielstands.
- **WePlay-KIs:** Jede folgt klarer ihrem Stil. Sie bauen feste Fleischketten und erfüllen Quests für Siegpunkte.
- **NEO Logistik:** Fehlt einem Hof nur noch eine Ware, bekommt er sie zuerst. Deine Prioritäten gehen immer vor.
- **Verlässt ein Mitspieler die Partie,** übernimmt eine KI, und es geht weiter. Verlässt der Gastgeber sie, endet sie.
- **Stabiler:** Abstürze beim Verlassen einer Partie und bei Transportaufträgen behoben, ebenso ein Auseinanderlaufen von Gold mit Ubisoft oder Steam.
- **Kampagne:** Handels- und Forschungstafel öffnen wieder auf Karten, auf denen sie leer blieben.

**English**

- **Up to eight players:** people and computer players, Ubisoft, Steam and Gold mixed. Lobby, trade board, victory points and report show all eight. New colours: orange and white.
- **New maps:** WP_Fifth Crown, WP_Sand Harbour (5 players), WP_Twin Coast, WP_Two Mesas (6), WP_Four Volcanoes, WP_Monastery Ridge (8).
- **Map Forge rules** now apply to everyone: the host sends its victory points and start conditions to the other players, also when loading a save.
- **WePlay AIs:** Each follows its style more clearly. They build fixed meat chains and do quests for victory points.
- **NEO logistics:** A yard that lacks only one more good gets it first. Your priorities always go before that.
- **If a player leaves the match,** an AI takes over and it goes on. If the host leaves, it ends.
- **More stable:** crashes when leaving a match and with transport orders fixed, also Gold drifting apart from Ubisoft or Steam.
- **Campaign:** The trade and research boards open again on maps where they stayed empty.

## rc4.22 (2026-12-28)

Stable. [Notes](docs/RC4.22-RELEASE-NOTES.md)

**Deutsch**

- **Spielstände mit der Gold Edition:** Der Raum endet nach dem Laden nicht mehr.
- **WePlay Online mit abweichenden Spieldateien:** „Aktualisieren / reparieren“ bringt die Spielkopie in Ordnung oder nennt den Grund. Mods im Spielordner kommen nicht in die WePlay-Kopie.
- **D3D12 Remaster:** NVIDIA DLSS für RTX-Karten, hellere und besser lesbare Schatten, Wasser bei Dämmerung, Nacht und Regen, schärferes Bild bei ruhender Kamera.
- **Frame Generation „An“** erzeugt auch bei niedriger Bildrate Bilder.

**English**

- **Saves with the Gold Edition:** The room no longer ends after loading.
- **WePlay Online with differing game files:** "Update / repair" puts the game copy in order or names the reason. Mods in the game folder do not get into the WePlay copy.
- **D3D12 Remaster:** NVIDIA DLSS for RTX cards, lighter and clearer shadows, water at dusk, at night and in rain, sharper picture while the camera rests.
- **Frame generation "On"** also generates pictures at a low frame rate.

## rc4.21 (2026-12-27)

Stable. [Notes](docs/RC4.21-RELEASE-NOTES.md)

**Deutsch**

- **D3D12 Remaster:** neuer Grafikmodus mit neuen Oberflächen, Licht und Schatten, FSR und Zwischenbildern. Du schaltest ihn unter **Einstellungen → Grafik → Grafikmodus** ein; neue Installationen starten weiter mit DXVK. Hattest du bisher „On12“ gewählt, ist das Remaster eingeschaltet.
- **Einmalige Vorbereitung:** Vor dem ersten Start mit dem Remaster erstellt WePlay Grafikdaten aus deinem Spiel, mit Fortschritt, Abbrechen und Fortsetzen.
- **Neue Namen:** „DXVK (kompatible Grafik)“ war „Standard“, „D3D9 (legacy)“ war „Ohne Vulkan“.
- **Spielsprache:** Deutsch, Englisch und Polnisch mit Stimmen, weitere Sprachen als Text.
- **Gold-Spielstände:** Mit einem Gold-Spieler konnte der Raum nach dem Laden für alle enden (seit rc4.17). Die Spielstände sind nicht beschädigt und lassen sich jetzt laden.
- **Gold mit Gold:** Ein Gold-Spieler bleibt im Raum eines Gold-Hosts nicht mehr bei „Joining the lobby…“ hängen.
- **DXVK** nutzt mit „Automatisch“ die stärkere Grafikkarte.
- Getestet nur auf einem PC mit AMD RX 9070 XT, nicht mit NVIDIA, Intel oder schwachen Karten. Bei Problemen wähle DXVK.
- Mit dem Remaster läuft eine Partie in den ersten drei Sekunden langsamer, und Symbole über laufenden Siedlern rücken in kleinen Schritten vor.
- Mehrspieler wurde auf einem PC geprüft, nicht über das Internet oder zwischen zwei PCs im LAN.

**English**

- **D3D12 Remaster:** a new graphics mode with new surfaces, light and shadow, FSR and frame generation. Switch it on under **Settings → Graphics → Graphics mode**; new installations still start with DXVK. If you had chosen "On12", the remaster is on.
- **One-time preparation:** Before the first start with the remaster, WePlay makes graphics data from your game, with progress, cancel and resume.
- **New names:** "DXVK (compatible graphics)" was "Standard", "D3D9 (legacy)" was "Without Vulkan".
- **Game language:** German, English and Polish with voices, more languages as text.
- **Gold saves:** With a Gold player, the room could end for everyone after loading (since rc4.17). The saves are not damaged and can now be loaded.
- **Gold with Gold:** A Gold player no longer gets stuck at "Joining the lobby..." in a Gold host's room.
- **DXVK** uses the stronger graphics card on "Automatic".
- Tested on only one PC with an AMD RX 9070 XT, not with NVIDIA, Intel or weak cards. If you have trouble, choose DXVK.
- With the remaster, the first three seconds of a game run slower, and icons above walking settlers advance in small steps.
- Multiplayer was checked on one PC, not over the Internet or between two PCs on a LAN.

## rc4.20 (2026-12-24)

**Deutsch**

- **Mehrspieler-Spielstand in WePlay Online laden.** Jeder Spieler bekommt den Platz mit seinem Namen, und die Lobby zeigt, wer noch fehlt.
- **Jede Edition kann hosten, auch Gold.** Partien zu dritt mit Ubisoft History, Steam History und Gold.
- **Der Raum bleibt offen**, wenn ein Gast geht, abstürzt oder kurz die Verbindung verliert oder wenn der Host während eines Beitritts etwas ändert. Computerspieler auf jedem Platz, Farbe, Team und Startposition lassen sich im offenen Raum ändern.
- **Neue Partie ohne Neustart**, auch nach einer geladenen Partie und mit Gold.
- **Behoben:** Desync zwischen Gold und History nach einem Lagerhaus-Auftrag; Hängen im Ladebildschirm nach einem geladenen Spielstand (auch im LAN); verschobene Streifen an der Minimap bei Bildbreiten über 3276 Pixeln.
- **Klarere Lobby:** nennt den Grund, wenn Beitritt oder START nicht klappt, zeigt volle Lobbys als voll an und erscheint in der Sprache des Spiels.
- **Launcher:** schnellerer Start, bessere Darstellung bei Windows-Skalierung, verständlichere Meldungen; die Deinstallation zeigt ihren Fortschritt und lässt sich wiederholen.
- **Grenzen:** Alle in einem Online-Raum brauchen rc4.20. Verliert ein Gast die Verbindung, während der Spielstand übertragen wird, endet der Raum. **Im LAN spielen** wurde mit dieser Version nicht zwischen zwei PCs geprüft, zuletzt mit rc4.19.

**English**

- **Load a multiplayer save in WePlay Online.** Every player gets the seat with their name, and the lobby shows who is missing.
- **Every edition can host, Gold included.** Three-player matches with Ubisoft History, Steam History and Gold.
- **The room stays open** when a guest leaves, crashes or briefly loses the connection, or when the host changes something during a join. Computer players on any seat, colour, team and start position can be changed in the open room.
- **New match without a restart**, also after a loaded match and with Gold.
- **Fixed:** desync between Gold and History after a storehouse order; hanging loading screen after a loaded save (also on LAN); displaced strips at the minimap on pictures wider than 3276 pixels.
- **Clearer lobby:** it names the reason when a join or START fails, lists full lobbies as full and uses the game's language.
- **Launcher:** faster start, better display with Windows scaling, clearer messages; uninstall shows its progress and can be repeated.
- **Limits:** everyone in an online room needs rc4.20. If a guest loses the connection while the save is being sent, the room ends. **Play on LAN** was not checked between two PCs with this version, last with rc4.19.

## rc4.19 (2026-12-22)

**Deutsch**

- **WePlay Online:** Gold, Ubisoft History und Steam History spielen in jeder Mischung zusammen. Lobbys findest und erstellst du direkt im Spiel, ohne Neustart. Der Host wählt eine beliebige Karte im Karten-Browser und kann freie Plätze mit Computerspielern füllen. Gäste können nachkommen, bis er START drückt.
- **Private Internetspiele mit Einladung gibt es nicht mehr.** Internetpartien stehen in der öffentlichen Liste, mit Spiel-ID, Spielername des Hosts und Karte. Einen eigenen Lobby-Titel gibst du im Launcher ein.
- **Zwei Startknöpfe:** **S7 starten** für Einzelspieler und WePlay Online, **Im LAN spielen** für das Heimnetz ohne Internet. Im LAN brauchen alle dieselbe History Edition (Ubisoft mit Ubisoft, Steam mit Steam); Gold spielt über WePlay Online mit.
- **Aufgeräumter Launcher** mit Start, Einstellungen und Hilfe. Windows fragt nur noch einmal nach Administratorrechten, beim Start des Launchers; das Spiel läuft dann ebenfalls mit diesen Rechten. Die Internetverbindung erlaubst du einmal vorab.
- **Start auch bei wenig freiem Arbeitsspeicher.** Verweigert wird er nur noch, wenn Windows insgesamt höchstens 1 GiB Spielraum meldet. Lobbys lassen sich schneller erstellen, besonders auf Festplatten.
- **Einfaches Hauptmenü als Standard;** wer das 3D-Menü gewählt hat, behält es. Münzzähler, Symbole im Namensbanner und **Schnelles Spiel** sind im History-Menü entfernt.
- **Behoben:** Desync, sobald in gemischten Partien jemand baute; Räume, die nach dem Beitritt oder nach START abbrachen; Ladebildschirm, der sich mit dem einfachen Menü nicht schloss; zwei WePlay-PCs im selben Netz, die sich gegenseitig störten.
- **Grenzen:** Alle brauchen rc4.19, jede Spielkopie muss einmal erneuert werden. Beim ersten Start einer Partie kann der Ladebildschirm ein bis zwei Minuten dauern (Shader). Ein Spiel auf einem Netzlaufwerk sieht der Administrator-Launcher unter Umständen nicht.

**English**

- **WePlay Online:** Gold, Ubisoft History and Steam History play together in any mix. You find and create lobbies inside the game, without a restart. The host picks any map in the game's map browser and can fill free seats with computer players. Guests can follow until the host presses START.
- **Private Internet matches with an invitation are gone.** Internet matches are in the public list, with game ID, the host's player name and the map. You can enter your own lobby title in the launcher.
- **Two start buttons:** **Start S7** for single player and WePlay Online, **Play on LAN** for the home network without Internet. On LAN everyone needs the same History Edition (Ubisoft with Ubisoft, Steam with Steam); Gold plays through WePlay Online.
- **Tidier launcher** with Start, Settings and Help. Windows asks for administrator rights only once, when the launcher starts; the game then runs with these rights too. You allow the Internet connection once in advance.
- **Starts with little free memory too.** It is refused only when Windows reports at most 1 GiB of headroom in total. Lobbies are created faster, mostly on hard disks.
- **Simple main menu by default;** a saved choice of the 3D menu is kept. The coin counter, the icons in the name banner and **Quick game** are gone from the History menu.
- **Fixed:** desync as soon as someone built in a mixed match; rooms that dropped after a join or after START; a loading screen that never closed with the simple menu; two WePlay PCs on one network getting in each other's way.
- **Limits:** everyone needs rc4.19, and each game copy has to be renewed once. The first start of a match can stay on the loading screen for one to two minutes (shaders). The administrator launcher may not see a game on a mapped network drive.

## rc4.18 (2026-12-08)

Only briefly available as Stable; everything in it is part of rc4.19. / Nur kurz als Stable verfügbar; alles daraus steckt in rc4.19.

**Deutsch**

- **Erste Crossplay-Lobby für alle Editionen**, mit Einladung (`weplayx2.…`) oder öffentlich gelistet. Die Einladungen wurden in rc4.19 durch die Lobby im Spiel ersetzt.
- **Versionsauswahl:** Unter **Updates** kannst du jede signierte Version installieren, auch eine ältere, und danach wieder auf die neueste wechseln.
- **Stärkere WePlay-KIs:** Alle fünf verfolgen Siegpunkte schneller, greifen an, nutzen Fischgründe und halten wachsende Lagerziele.
- **Schneller Spielstart:** Der Launcher prüft nur Dateien, die sich seit der letzten vollen Prüfung geändert haben. Auf Festplatten entfallen mehrere Minuten Wartezeit. Updates zeigen ein Fortschrittsfenster.
- **Supportpaket mit einem Klick** (`S7-Supportpaket.zip`) mit Protokollen, Absturzberichten, Wiederholungen und Desync-Spielständen der letzten 7 Tage, ohne Windows-Benutzer- und Computernamen.
- **Behoben:** Start mit `network_isolation_unavailable` (Windows-Code 13); klare Meldung für Spielordner in OneDrive und anderen Cloud-Ordnern; Räume mit freiem Platz; NEO-Logistik in Crossplay-Räumen; doppelter START-Klick.

**English**

- **First crossplay lobby for every edition**, by invitation (`weplayx2.…`) or publicly listed. In rc4.19 the lobby inside the game replaced the invitations.
- **Version selection:** under **Updates** you can install any signed version, older ones included, and switch back to the newest afterwards.
- **Stronger WePlay AIs:** all five go for victory points faster, attack, use fishing grounds and keep growing stock targets.
- **Fast game start:** the launcher only checks files that changed since the last full check. On hard disks this saves several minutes. Updates show a progress window.
- **One-click support package** (`S7-Supportpaket.zip`) with logs, crash reports, replays and desync saves of the last 7 days, without Windows user and computer names.
- **Fixed:** starts failing with `network_isolation_unavailable` (Windows code 13); a clear message for game folders in OneDrive and other cloud folders; rooms with a free seat; NEO Logistics in crossplay rooms; a double START click.

## rc4.17 (2026-12-06)

**Deutsch**

- **Mehrspieler-Speichern funktioniert wieder, wenn beim Start ein Platz frei war.** Die Fehlermeldung erscheint beim automatischen Speichern nur noch einmal pro Partie.
- **Gemischte Partien auf PCs ohne IPv6** brechen beim Spielstart nicht mehr ab (`operation_failed`, Startstufe 15). IPv4 bleibt Pflicht.
- **Erster Verbindungsaufbau auf frischem Windows:** Der Launcher lässt Windows ein fehlendes Stammzertifikat einmal nachladen.
- **Versionsanzeige** ohne `2.0.0`, also zum Beispiel `rc4.17`.
- **Weniger Schattenflimmern** auf Felsen und Gebäuden in allen Editionen, unter DXVK und On12.
- **On12 (experimentell): ruhiges Standbild.** Bei stehender Kamera oder Pause flimmern Bäume, Felsen und Kanten nicht mehr.

**English**

- **Multiplayer saving works again when a slot was open at the start.** The error message appears once per match for autosaves.
- **Mixed matches on PCs without IPv6** no longer stop at the game start (`operation_failed`, start stage 15). IPv4 stays required.
- **First connection on a fresh Windows:** the launcher lets Windows fetch a missing root certificate once.
- **Version label** without `2.0.0`, for example `rc4.17`.
- **Less shadow flicker** on rocks and buildings in all editions, under DXVK and On12.
- **On12 (experimental): calm still image.** With a still camera or a paused game, trees, rocks and edges no longer shimmer.

## rc4.16 (2026-12-05)

**Deutsch**

- **Neue Grafik-Pipeline On12 (experimentell):** Direct3D 12 mit AMD FSR 4 und wahlweise Frame Generation (Aus / An / Auto). Sie braucht den Fenstermodus mit fester Größe und hohe Shader-Qualität. Der Launcher prüft sie vor jedem Start und fällt sonst auf DXVK zurück, das Standard bleibt. Nur auf einer AMD Radeon RX 9070 XT geprüft.
- **Fünf neue WePlay-KIs in allen Editionen:** Kingfredo (Eroberer), Queen Marry X (Forschung und Handel), Highpriest Fab (Militär), Lord George II (Handel) und Lady Ute (Verteidigung und Siegpunkte).
- **Mehrspielerpartien laufen weiter**, auch wenn niemand Maus oder Tastatur bewegt. Unter DXVK bleibt die volle Bildrate auch ohne Fokus.
- **Der Host kann einen KI-Gegner auch nach „Bereit“ hinzufügen.**
- **Behoben:** Schattenflackern an Felsen und Gebäuden. Die Diagnose zeigt, was im Ordner `Runtime\easytier` abweicht.
- **Bekannt bei On12:** Ein maximiertes Fenster schaltet Frame Generation ab; im Hintergrund kann die Bildrate deutlich sinken.

**English**

- **New graphics pipeline On12 (experimental):** Direct3D 12 with AMD FSR 4 and optional frame generation (Off / On / Auto). It needs windowed mode with a fixed size and high shader quality. The launcher checks it before every start and otherwise falls back to DXVK, which stays the default. Tested on an AMD Radeon RX 9070 XT only.
- **Five new WePlay AIs in all editions:** Kingfredo (conqueror), Queen Marry X (research and trade), Highpriest Fab (military), Lord George II (trade) and Lady Ute (defence and victory points).
- **Multiplayer matches keep running** when nobody touches mouse or keyboard. Under DXVK the full frame rate also stays without focus.
- **The host can add a computer opponent after everyone is ready.**
- **Fixed:** flickering shadows on rocks and buildings. The diagnostics show what differs in `Runtime\easytier`.
- **Known with On12:** a maximized window turns frame generation off; in the background the frame rate can drop a lot.

## rc4.14 (2026-11-27)

**Deutsch**

- Gemischte Lobbys bleiben während der Profil-, Karten- und Spielstandauswahl offen. Endet die Verbindung, erklärt WePlay, wie du den Raum neu öffnest oder wieder beitrittst.
- Gold, Ubisoft History und Steam History können gemischte Partien als Host speichern und in einem neuen Raum fortsetzen, jetzt auch mit Standardlogistik.
- Unter **Updates → Release-Kanal** wählst du zwischen **Stable** und **Development**. Standard ist Stable.

**English**

- Mixed lobbies stay open while players choose profiles, maps or saved games. If the connection ends, WePlay tells you how to reopen or rejoin the room.
- Gold, Ubisoft History and Steam History can each host, save and resume a mixed match in a new room, now also with standard logistics.
- Choose **Stable** or **Development** under **Updates → Release channel**. The default is Stable.

## rc4.13 (2026-11-25)

**Deutsch**

- **Forschung und Handelsrouten:** Nach dem Laden eines History-Spielstands prüft WePlay die Kartendaten, bevor sich die beiden Ansichten öffnen.
- Bricht der Aufbau ab, räumt WePlay das Fenster auf. Die Partie bleibt bedienbar, und du kannst die Ansicht erneut öffnen.

**English**

- **Research and trade routes:** after loading a History save, WePlay checks the map data before opening either board.
- If a board fails to open, WePlay clears the incomplete window. You can continue the match and open the board again.

## rc4.12 (2026-11-24)

**Deutsch**

- **LAN und private Interneträume:** Die Windows-Netzfilter der Spielkopie verwenden jetzt ausdrückliche IPv4- und IPv6-Adressgrenzen. Das behebt den Startabbruch in Stufe 11.
- Ist Siedler 7 noch offen, sagt der Launcher vor einem Update direkt, dass du das Spiel schließen musst.

**English**

- **LAN and private Internet rooms:** the Windows network filters of the game copy now use explicit IPv4 and IPv6 address boundaries. This corrects starts that stopped at stage 11.
- If Settlers 7 is still open, the launcher asks you to close it before installing an update.

## rc4.11 (2026-11-24)

Windows and Linux. The Linux package supports the History Editions under Wine or Proton.

**Deutsch**

- **LAN und Interneträume:** WePlay wartet auf den passenden Raumdienst und wiederholt den Beitritt einmal, wenn die erste Antwort verloren geht. Abgebrochene Beitritte geben ihren Platz frei.
- **Verbindungsverlust:** Der Launcher meldet Ausfälle von Tunnel oder Raum und deren Rückkehr und lässt das Spiel geöffnet. Kurze Statusfehler trennen Gäste nicht mehr sofort.
- **Grafik:** Zuverlässigere Erkennung der Grafikkarten, Prüfung des randlosen Starts am gewählten Bildschirm, Rückfall auf die Kantenglättung des Spiels ohne ReShade-SMAA.
- Verbesserungen an Reparatur, Update-Übernahme und Fehlerbehandlung.

**English**

- **LAN and Internet rooms:** WePlay waits for the matching room service and retries a join once if the first reply is lost. Abandoned joins release their seat.
- **Connection loss:** the launcher reports loss and return of the tunnel or room and leaves the game open. Short status errors no longer disconnect guests at once.
- **Graphics:** graphics cards are identified more reliably, borderless startup checks the selected display, and the game's own antialiasing is used when ReShade SMAA is unavailable.
- Improvements to repair, update migration and error handling.

## rc4.10 (2026-11-23)

**Deutsch**

- **Netzfilter-Reparatur:** Schlägt die Isolationsprüfung in Stufe 11 fehl, erneuert WePlay die vier Windows-Regeln der Spielkopie und versucht den Start einmal erneut.
- **Grafikwiederherstellung:** Scheitert der Start mit neuen Grafikeinstellungen früh, stellt der Launcher die letzte bestätigte Konfiguration wieder her.
- **Modelldetails `+400 %`:** Entfernungsgrenzen auf das Fünffache des Originals, auf Wunsch auch für die Schatten.

**English**

- **Network filter recovery:** if the isolation check at stage 11 fails, WePlay refreshes the four Windows rules of the game copy and retries once.
- **Graphics recovery:** if the game fails early with new graphics settings, the launcher restores the last confirmed configuration.
- **Model detail `+400%`:** distance thresholds at five times the original, optionally for shadows too.

## rc4.09 (2026-11-23)

**Deutsch**

- `S7-Diagnose.json` nennt bei einem Abbruch der Netzisolationsprüfung (Startstufe 11) den ersten fehlgeschlagenen Socket-Test, den Aufruf und den Winsock-Code.
- Den Bericht speicherst du unter **Hilfe** oder in der **Einrichtung**.

**English**

- If the network isolation check (startup stage 11) fails, `S7-Diagnose.json` names the first failed socket test, the operation and the Winsock code.
- Save the report from **Help** or **Setup**.

## rc4.08 (2026-11-23)

**Deutsch**

- **Privater Raum:** Scheitert der Spielstart, beendet WePlay den dafür gestarteten Raumdienst und gibt den LAN-Suchport frei.
- **LAN-Suchport** (UDP, Standard `9112`) ist einstellbar. Alle PCs im LAN müssen denselben Port verwenden.
- Der Diagnosebericht enthält Startstufe, Exitcode und den Winsock-Code des Suchports.

**English**

- **Private rooms:** if the game fails to start, WePlay stops the room service of that attempt and releases the LAN discovery port.
- **LAN discovery port** (UDP, default `9112`) can be changed. Every PC on the LAN must use the same port.
- The diagnostic report contains the startup stage, the exit code and the Winsock code of the discovery port.

## rc4.07 (2026-11-23)

**Deutsch**

- **Erweiterter Diagnosebericht:** `S7-Diagnose.json` enthält bis zu 32 Launcher-Vorgänge mit Zeit, Phase, Warnungen und Fehlercodes, auch über Neustarts hinweg.
- Export unter **Hilfe** oder **Einrichtung**, auch wenn der Hintergrundprozess nicht startet.
- Protokolle, lokale Pfade, Spielernamen, IP-Adressen, Einladungen und Spielstände sind ausgeschlossen.

**English**

- **Expanded diagnostic report:** `S7-Diagnose.json` holds up to 32 launcher operations with time, phase, warnings and error codes, also across restarts.
- Export from **Help** or **Setup**, even if the backend does not start.
- Logs, local paths, player names, IP addresses, invitations and saves are excluded.

## rc4.06 (2026-11-23)

**Deutsch**

- **Grafikmenü:** Es zeigt nur Optionen, die zur gewählten Pipeline passen. Kantenglättung ist eine einzelne Auswahl.
- **SMAA auch mit DXVK-Async und DXVK-GPLAsync**, mit Prüfung beim Spielstart und Rückfall auf die Kantenglättung des Spiels.
- **Modelldetails** von +50 % bis +200 %; die Schattenreichweite kann folgen, die Schattenauflösung ist getrennt.
- Vorhandene D3D9-Wrapper und DXVK-Dateien der Originalinstallation bleiben unberührt.

**English**

- **Graphics menu:** it shows only options that fit the selected pipeline. Antialiasing is a single selector.
- **SMAA with DXVK-Async and DXVK-GPLAsync too**, checked at game start with a fallback to the game's antialiasing.
- **Model detail** from +50% to +200%; shadow distance can follow, shadow resolution is separate.
- Existing D3D9 wrappers and DXVK files of the original installation stay untouched.

## rc4.05 (2026-11-23)

**Deutsch**

- **LAN-Start:** WePlay versucht es erneut, wenn der Suchport noch belegt ist, und unterscheidet in Meldungen Suchport, Netzwerkadapter und LAN-Dienst.
- **Windows-Netzwerkfreigaben:** Die Einrichtung bietet Netzisolation und privaten LAN-Zugriff (History) an und merkt sich die Wahl.
- **ReShade Maximum:** weniger Doppelkonturen und Säume an Menütext.

**English**

- **LAN startup:** WePlay retries while the discovery port is still in use; messages distinguish discovery port, network adapter and LAN service.
- **Windows network permissions:** Setup offers network isolation and private LAN access (History) and remembers the choice.
- **ReShade Maximum:** fewer trails and halos around menu text.

## rc4.04 (2026-11-23)

**Deutsch**

- **Vier Renderer zur Wahl** unter **Grafik → Grafikpipeline**: DXVK 3.1.1 (Standard), DXVK-Async 1.10.3 für ältere Vulkan-1.1-Treiber, DXVK-GPLAsync 2.6.2-1 (Vulkan 1.3) und natives D3D9 ohne Vulkan.
- Die Auswahl gilt ab dem nächsten Spielstart.

**English**

- **Four renderers** under **Graphics → Graphics pipeline**: DXVK 3.1.1 (default), DXVK-Async 1.10.3 for older Vulkan 1.1 drivers, DXVK-GPLAsync 2.6.2-1 (Vulkan 1.3) and native D3D9 without Vulkan.
- The selection takes effect at the next game start.

## rc4.03 (2026-11-22)

**Deutsch**

- Die Grafikprüfung ist optional: WePlay installiert und repariert auch, wenn keine Grafikkarte bestätigt wurde.
- Mit **Automatisch** wählt DXVK beim Spielstart selbst eine geeignete Grafikkarte.

**English**

- The graphics check is optional: WePlay installs and repairs even if no graphics card was confirmed.
- With **Automatic**, DXVK selects a suitable graphics card at game start.

## rc4.02 (2026-11-19)

**Deutsch**

- Das Discord-Logo erscheint nur noch bei Links und Knöpfen, die Discord öffnen.
- Hilfetexte, Spielmoduskarten und der EasyTier-Dialog haben wieder ihr normales Layout.

**English**

- The Discord logo appears only on links and buttons that open Discord.
- Help text, play mode cards and the EasyTier dialog use their regular layout again.

## rc4.01 (2026-11-19)

**Deutsch**

- **Behoben:** Aktualisieren und Reparieren tief verschachtelter Kopien. Ist ein Pfad zu lang, wähle über **Ändern…** einen Ort näher am Laufwerksanfang.
- **Hilfe / Diagnose** ist direkt in der Einrichtung erreichbar.
- **Linux-Paket** für die History-Editionen mit NEO6, Korrekturen beim Fortsetzen von Mehrspieler-Spielständen und DXVK. Linux-Mehrspieler braucht übereinstimmende Linux-Kopien; gemischte Gold-/History-Räume gibt es nur unter Windows.

**English**

- **Fixed:** updating and repairing deeply nested copies. If a path is too long, choose a location closer to the drive root with **Change…**.
- **Help / diagnostics** is available directly from setup.
- **Linux package** for the History Editions with NEO6, multiplayer resume fixes and DXVK. Linux multiplayer needs matching Linux copies; mixed Gold/History rooms are a Windows feature.

## rc4.00 (2026-11-19)

**Deutsch**

- **Ein Windows-Installer für Gold 1.12.1396, Ubisoft History und Steam History.** Jede Ausgabe bekommt eine getrennte Spielkopie mit eigenem Profil. Du brauchst die Originaldateien; Steam und Ubisoft Connect müssen nicht laufen.
- **Gemischter Mehrspieler als Vorschau:** auf Monhaim Valley je ein Spieler pro Edition und ein KI-Gegner.
- **DXVK (Vulkan) ist der Grafikpfad** aller drei Editionen. Der Start nutzt bis zu vier physische Kerne.
- **NEO-Logistik:** FIFO und Einzelprioritäten in gemischten Partien, NEO6 in reinen History-Partien.
- Voraussetzung: Windows 10 ab Build 19045 oder Windows 11 (x64) und ein Vulkan-Grafiktreiber.

**English**

- **One Windows installer for Gold 1.12.1396, Ubisoft History and Steam History.** Each edition gets a separate game copy with its own profile. You need the original files; Steam and Ubisoft Connect do not have to run.
- **Mixed multiplayer as a preview:** on Monhaim Valley with one player per edition and one AI opponent.
- **DXVK (Vulkan) is the graphics path** of all three editions. The launcher uses up to four physical cores.
- **NEO Logistics:** FIFO and individual priorities in mixed games, NEO6 in History-only games.
- Requires Windows 10 build 19045 or later or Windows 11 (x64), and a Vulkan graphics driver.

## rc3.28 (no tag, first published within rc4.00)

**English**

- Gold uses the launcher's graphics page with the same presets, display choice, filtering, detail and shadow options as the History Editions.
- Gold gets the Midsummer weather choice and keeps your depth-of-field setting.
- ReShade Maximum is not offered for Gold because it drew duplicate menu contours.
- Menu entries that no longer work (global chat, contacts, inbox) are removed from Gold.

## rc3.27 (no tag, first published within rc4.00)

**English**

- Gold: water is no longer black, and the camera no longer turns by itself.
- The memory monitor scans much faster and no longer fails under load.
- The local History service may take up to 60 seconds to start before the launcher gives up.

## rc3.26 (kein Tag, zuerst in rc4.00 veröffentlicht)

**Deutsch**

- **Ein gemeinsames Hauptpaket** für Gold 1.12.1396, Ubisoft History und Steam History, für alle drei ohne Steam und Ubisoft Connect.
- **Jede Kopie ist isoliert:** eigenes Profil, eigene Windows-Netzsperre. Ein neuer Ordner braucht eine eigene Administratorbestätigung.
- **Eine Reparatur erstellt eine neue Kopie** und wechselt erst nach erfolgreicher Prüfung. Spielstände und Profile werden übernommen, auch wenn die Originalinstallation fehlt.
- Nach aktivierter Isolation nimmt der Starter kein Update mehr an, das sie nicht enthält.

## rc3.25 (2026-11-09)

**English**

- Fixes the rc3.24 update of existing standalone installations: it downloaded, closed the launcher and then stopped before replacing anything.
- You can update directly to rc3.25 without installing rc3.24 first.

## rc3.24 (2026-11-09)

**English**

- **Recovery screen** after interrupted settings saves: show a diagnosis, restore the previous settings or set up again while keeping copies and saves.
- **More responsive launcher:** lobby refresh no longer blocks the controls, and End/Cancel works while waiting in a public room.
- Downloads show progress and can be cancelled; interrupted ReShade preparation and update cleanup can resume.
- Unsaved graphics edits survive a hardware refresh; unsupported Modern presets are disabled with an explanation.

## rc3.23 (2026-11-08)

**English**

- **SMAA without other ReShade effects.** The recommended preset now uses SMAA only, plus native detail and 4096 shadows.
- **Every player keeps their own renderer.** Joining a host no longer forces the host's graphics onto the guest.
- Depth of field stays off when you turned it off. Distant shadow edges and vegetation sampling are corrected; some shadow flicker remains.
- Everyone needs rc3.23; rc3.22 and older cannot join.

## rc3.22 (2026-11-08)

**English**

- Fixes "The WePlay graphics profile was changed; save your graphics selection again" after a normal game exit.
- Saving and starting now rebuild the ReShade preset from your WePlay options and keep one backup of a changed preset.

## rc3.21 (2026-11-07)

**English**

- Fixes Windows guests that could not join Internet rooms ("room creator not ready or reachable") although the host was reachable.
- The joining PC needs the update; restart WePlay afterwards.

## rc3.20 (2026-11-07)

**English**

- Fixes public games that did not appear in the public list. The hosting PC needs the update.
- Listings no longer expire after five minutes while the host is still open.

## rc3.19 (2026-11-07)

**English**

- **Longer view distance** for models, trees and settlers, sharper textures, separate shadow range and optional Ultra shadows up to 8192.
- **Midsummer weather:** a 20-minute bright day cycle without a dark night, in the game's Environment menu.
- **New presets:** WePlay recommended, and ReShade Maximum with indirect light, bloom, haze and heat shimmer.
- ReShade is downloaded from its official site only when an effect needs it. Nothing is installed globally.
- Everyone needs rc3.19, because lighting resources changed.

## rc3.18 (2026-11-06)

**English**

- **NEO Logistics:** fixes a weaving mill that stopped collecting wool, and prefers the shorter total road distance when a delivery passes another warehouse.
- **Internet rooms:** a new community relay. An invitation and **room ready** appear only when the room can be reached. Old invitations no longer work.
- Everyone needs rc3.18, also with NEO off.

## rc3.17 (2026-11-06)

**English**

- **First native Linux preview:** installer, launcher and services run natively, the History Edition runs through Wine/Proton with your own game files.
- Windows and Linux players can play together in both host roles.
- Leaving the match as its creator no longer ends the service for the remaining players on WSL.

## rc3.16 (2026-11-06)

**English**

- **Map Forge variants work in multiplayer.** Host and guest could load different rules (for example 25 against 6 victory points) because the variant name was lost.
- Saves of such matches keep the variant; a missing variant is reported before the lobby opens.
- All players need identical variants on their PCs; they are not transferred.

## rc3.15b (2026-11-05)

**English**

- Fixes a desync after loading a multiplayer save with AI players (reproduced and verified in three runs).
- Everyone needs rc3.15b; do not mix it with rc3.15.

## rc3.15 (2026-11-05)

**English**

- **NEO Logistics**, off by default, chosen in the map setup by the host and fixed for the match: warehouses serve the oldest order first; individual priorities stay, group priorities are disabled.
- Fixes a hang after loading a save with extreme AI building angles.
- **Invite** now opens WePlay's own invitation help instead of the crashing Ubisoft overlay.

## rc3.14 (2026-11-04)

**English**

- **Global public lobby:** browse, host and join without a Discord account. Publishing on Discord is optional.
- The launcher shows four ways to play: Solo, LAN, Private Internet, Public Internet.
- Setup updates complete standalone copies without the original installation, and interrupted updates can be resumed.

## rc3.13 (2026-11-03)

**English**

- **Public lobby and private rooms by invitation** are separate.
- WePlay explains the virtual network before a connection and asks for consent. Only the game's own ports are allowed through the tunnel.
- The repeated question about resetting startup options is answered automatically.
- Standalone copies can be moved and started directly from `App/S7Launcher.exe`.

## rc3.12 (2026-11-03)

**English**

- WePlay can update and repair its own game copy after the original installation is gone. Keep the folder `RepairSource` in the copy.
- The launcher window is taller, so its pages fit without scrolling.

## rc3.11 (2026-11-03)

**English**

- **Save and continue multiplayer matches**, with players, teams, start positions and AI settings.
- **The host saves automatically every five minutes** of game time, in a slot of its own.
- To continue, the same host loads the save under **Multiplayer → Load game**; the others join in their original slots and press **Ready**.
- A single `.s7s` file cannot be copied into another profile; keep the host's profile and saves together. Older multiplayer saves cannot be loaded.

## rc3.10 (2026-11-02)

**English**

- Fixes a crash in the game's logistics during long matches, in Ubisoft and Steam History.

## rc3.9 (2026-11-02)

**English**

- Fixes a desync on LAN: a guest who had been in another lobby before could carry old AI alliances into the next match.

## rc3.8 (2026-10-31)

**English**

- The Ubisoft and Steam copies start without the old Ubisoft launcher registration.
- A complete standalone copy can be moved, and a newer ZIP can be unpacked over it.
- Castles without a name or over the size limit no longer give the two players different data.

## rc3.7.1 (2026-10-31)

**Deutsch**

- Der Launcher zeigt die richtige Versionsnummer.
- Unveränderte Dateien alter WePlay-Kopien werden nach einem erfolgreichen Wechsel automatisch gelöscht. Spielstände sowie eigene und geänderte Dateien bleiben.

**English**

- The launcher shows the correct version number.
- Unchanged files of old WePlay copies are removed after a successful switch. Saves, personal files and modified files stay.

## rc3.7 (2026-10-31)

**Deutsch**

- **Eure Burgen sind zurück:** Die in der Burgenschmiede gebaute Burg ist in Mehrspielerpartien wieder für alle sichtbar, mit Ubisoft und Steam History.
- Grenze: 512 Bauteile und 2.048 Byte; größere Burgen können bei Mitspielern leer erscheinen.
- Alle Mitspieler brauchen rc3.7.

**English**

- **Your castles are back:** a Castle Forge design is visible to all players in multiplayer again, with Ubisoft and Steam History.
- Limit: 512 parts and 2,048 bytes; larger castles can appear empty to other players.
- A failed join releases its seat, so a retry works. Everyone needs rc3.7.

## rc3.6 (2026-10-30)

**Deutsch**

- **Steam History Edition** wird unterstützt. Steam muss dafür laufen (seit rc4.00 nicht mehr nötig).
- Verständlichere Auswahl von Solo, LAN und Internet, optionale DXVK-Qualitätsprofile und ein Kartograph, der auch mit dem einfachen Hauptmenü startet.
- Vor einem Wechsel der Hostrolle beide Spiele neu starten.

**English**

- **Steam History Edition** is supported. Steam must be running for it (no longer needed since rc4.00).
- Clearer choice of Solo, LAN and Internet, optional DXVK quality presets, and a map editor that also starts with the simple main menu.
- Restart both games before changing host roles.

## rc3.5 (2026-10-29)

**English**

- Normal launcher functions no longer use PowerShell but WePlay's own Windows helpers, so they also work where PowerShell scripts are blocked.
- If the update from rc3.4 is blocked, run the rc3.5 Setup once.

## rc3.4 (2026-10-29)

**English**

- **Internet rooms** through EasyTier, by private invitation, in addition to solo and LAN.
- **Update check at startup** with signed updates that keep saves and settings.
- Repeated achievement popups are suppressed.
- Optional listing of public games on the WePlay Discord.

## rc2.1 (2026-10-29)

**Deutsch**

- **Private Sitzung** ist beim Erstellen einer LAN-Partie immer aus und gesperrt, damit andere die Partie sehen und beitreten können.
- Alle PCs brauchen rc2.1 und eine einmalige Aktualisierung der Spielkopie. rc2 und rc2.1 spielen nicht zusammen.
- Der bekannte LAN-Desync war noch nicht behoben.

**English**

- **Private session** is always off and locked when creating a LAN match, so others can see and join it.
- Every PC needs rc2.1 and one update of the game copy. rc2 and rc2.1 do not play together.
- The known LAN desync was still open.

## rc2 (2026-10-29)

**English**

- First installer with launcher: it finds your History Edition, builds a separate game copy (about 7 GB) and leaves the original unchanged.
- **Automatic LAN:** start LAN play on every PC; no IP addresses are needed.
- Graphics setup with automatic test, in German and English. Repair and uninstall keep saves and personal files.
- Requires Windows 10 build 19045 or later. The known LAN desync was still open.
