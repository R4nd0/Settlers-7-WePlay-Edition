# WePlay: So startest du

Der Starter hat drei Reiter: **Start**, **Einstellungen** und **Hilfe**. Oben stehen
die Startknöpfe: **S7 starten** für Einzelspieler und WePlay Online, **Im LAN
spielen** für Partien im eigenen Heimnetz (nur History Editions). Im Hauptmenü des
Spiels ist jeweils nur der passende Mehrspieler-Eintrag aktiv.

| Du möchtest … | Was du tust |
| --- | --- |
| Allein spielen (Kampagne, KI, Kartograph) | **S7 starten**, im Spiel den Einzelspieler-Modus wählen. |
| Mit Freunden online spielen | **S7 starten**, im Hauptmenü **WePlay Online** wählen und eine Lobby erstellen oder beitreten. Gold, Ubisoft History und Steam History spielen zusammen. Eine Internetverbindung ist nötig. |
| Im selben Heimnetz ohne Internet spielen | Auf jedem PC **Im LAN spielen**, im Hauptmenü **Mehrspieler** wählen. Alle brauchen dieselbe History Edition. [LAN-Anleitung](LAN-SPIELER.md) |

Alle Mitspieler brauchen dieselbe WePlay-Version und ihre eigene unterstützte
S7-Installation. Den Spielernamen änderst du auf der Startseite (nur History;
Gold nimmt den Namen aus dem Spielprofil).

## Die Startseite

- **Spielername**.
- **Offene Spiele**: eine reine Anzeige der Spieleliste. Beitreten kannst du nur
  im Spiel.
- Eine **Grafikzeile** mit **Ändern** (führt zu Einstellungen → Grafik).
- Ein Hinweis, wenn ein Update bereitsteht, mit **Installieren** und **Details**.

## Einstellungen

- **Grafik**: wie bisher. Beim Start fragt WePlay nach, wenn noch ungespeicherte
  Grafikänderungen offen sind.
- **Spielsprache**: die Sprache von Siedler 7, unabhängig von der Sprache des
  Launchers. Angeboten wird, was deine Spielkopie enthält. „Wie bisher“ ändert
  nichts. [Mehr dazu (Englisch)](GAME-LANGUAGE.md)
- **Netzwerk**: die Erlaubnis für die Internetverbindung von WePlay Online, ein
  eigener Lobby-Titel und die Windows-Netzwerkfreigabe des Spiels.
- **Updates**: Release-Kanal Stable oder Development, Prüfen, Installieren,
  Versionshinweise und die Auswahl einer früheren Version.
- **Community**: die Spieleliste verbinden (nur für einen Beitrittscode oder ein
  anderes Verzeichnis) und der Discord-Link.

## Hilfe

Anleitung, **Prüfen**, **Reparieren**, **Grafikprüfung**, **Aufräumen**,
**Supportpaket** und **Details**. Die Einrichtung (Quelle, Ziel, Installieren)
erscheint wie bisher, wenn S7 noch nicht eingerichtet ist.

## WePlay Online: die öffentliche Crossplay-Lobby

Internetspiele laufen ausschließlich über die öffentliche Crossplay-Lobby. Jede
Ausgabe – Gold, Ubisoft History und Steam History – kann eine Lobby erstellen
oder beitreten, in jeder Mischung. Den früheren Weg **Privat im Internet** mit
Raumeinladung gibt es nicht mehr.

Im Hauptmenü des Spiels öffnet **WePlay Online** die Liste der Lobbys mit
**Beitreten** und **Lobby erstellen**. Der Starter fragt vor dem ersten Start
einmal, ob er die Internetverbindung aufbauen darf, und merkt sich die Antwort.
Beim Erstellen wählst du die Karte im Spiel; sie gibt die Plätze vor. Freie
Plätze kannst du mit Computerspielern besetzen. S7 bleibt offen. Wer beitritt,
bekommt einen freien Platz, bis du im Spiel START drückst.

Ältere Pakete schließen S7 und der Starter tritt für dich bei. Das läuft ohne
eigene Seite: die Statuszeile zeigt den Fortschritt, **Beitritt abbrechen**
bricht ihn ab.

Einträge als **Andere WePlay-Version** stammen von einer anderen Version und
lassen sich nicht betreten. Alle Mitspieler brauchen dieselbe WePlay-Version.

## Was macht Discord?

Discord hilft beim **Finden von Mitspielern**. Es ist kein zusätzlicher
Spielmodus, und zum Spielen oder Beitreten ist keine Discord-Verknüpfung nötig.
Der Starter kündigt Lobbys nicht auf Discord an; der Discord-Link steht unter
Einstellungen → Community und in der Hilfe.

Öffentliche EasyTier-Knoten helfen beim Verbindungsaufbau und können
nötigenfalls Daten weiterleiten. Du brauchst keinen eigenen Server.

## Grafikmodus

Unter **Einstellungen → Grafik → Grafikmodus** stehen für alle Windows-Ausgaben zur Wahl:

- **D3D12 Remaster (empfohlen)**: das neue Aussehen
- **DXVK (kompatible Grafik)**: das Originalbild. Damit startet eine neue Installation, bis du etwas anderes wählst.
- **DXVK-GPLAsync** (Vulkan 1.3) für ältere Grafiktreiber und **DXVK-Async** (Vulkan 1.1) für ältere Grafikkarten
- **D3D9 (legacy)**: Direct3D 9 von Windows, ohne Vulkan, als letzter Versuch

**Einstellungen speichern** übernimmt die Auswahl für den nächsten Spielstart. Die
optionale Grafikprüfung unter Hilfe prüft „DXVK (kompatible Grafik)“. Die Modi für ältere
PCs wählen die Grafikkarte automatisch.

**D3D12 Remaster** zeigt das Spiel mit Direct3D 12, neuen Oberflächen, neuem Licht und AMD FSR,
auf Wunsch mit Frame Generation. Dieser Modus braucht eine feste Auflösung. Vor jedem Start prüft der Launcher,
ob er auf deinem PC läuft, und nimmt sonst „DXVK (kompatible Grafik)“. Getestet ist er bisher nur
auf einer AMD Radeon RX 9070 XT.

Wählst du diesen Modus zum ersten Mal, steht **Remaster** auf „Voll“; „Dezent“ und „Aus“ sind
möglich. Eine früher gespeicherte Wahl bleibt. Das Remaster gehört zum Kanal Development;
ältere Versionen haben es noch nicht. Alle Einstellungen, Voraussetzungen und Antworten bei Problemen:
[Anleitung zum Remaster](REMASTER-GUIDE.md).

## Bildqualität

**Klare Landschaft** setzt hohe Textur-, Licht-, Schatten-, Wasser- und
Bodendetails, lässt Objektdetails auf Mittel und schaltet Tiefenunschärfe aus.
Die Vorlagen wählen SMAA bei modernem DXVK mit ReShade. In den anderen
Pipelines wählen sie die Standard-Kantenglättung. Unter **Kantenglättung**
kannst du auch **Aus** wählen. **Höchste Objektdetails** erhöht
zusätzlich Objektdetails auf Hoch. Beide Vorlagen wählen die abschaltbare
16× Texturfilterung für Moderne Grafik. Sie ändern weder Bildschirm/Auflösung
noch CPU-Zuweisung, Bildratenlimit oder den einfachen Menümodus. Erst Speichern
übernimmt die Vorlage. Bestehende Einstellungen werden nicht automatisch ersetzt.
Prüfstand, Vergleich und Rückkehr zum bisherigen Bild:
[DXVK-Bildqualität](graphics/DX9-LOOKS.md#dxvk-settings).

## Netzwerk und Support

[Windows-Netzwerkfreigaben](launcher/LAUNCHER.md#windows-network-permissions) beschreibt die
Einrichtung für LAN, die Netzisolation und die Freigaben pro Partie.

Das **Supportpaket** speicherst du unter **Hilfe** oder direkt in der
Einrichtung mit **Supportpaket speichern…** als `S7-Supportpaket.zip`. Schick
diese eine Datei an den Support, dann sind keine Rückfragen nach Logs nötig.
Das Paket enthält:

- den Diagnosebericht `S7-Diagnose.json`: die letzten relevanten
  Launcher-Vorgänge mit Zeitpunkt, Status, letzter Phase, Fehlercode und
  verfügbaren System- und Exitcodes, eine Zusammenfassung der Spielsitzungen
  der letzten 7 Tage (Karte, Spielerzahl, sauberes Ende oder Absturz mit
  Absturzadresse) sowie Windows-Build, Art des Installationsordners
  (Cloud- oder verknüpfter Ordner, Laufwerkstyp), den Zustand des Windows-
  Filterdienstes und der Netzisolation und die im Windows-Sicherheitscenter
  gemeldeten Virenscanner und Firewalls;
- die Spiel-Logs, Absturzberichte (`.dmp`), Replays und einen
  Desync-Spielstand (`DESYNCSAVE.s7s`) der letzten 7 Tage. In den Logs werden
  Windows-Benutzer- und Computername entfernt. Gewöhnliche Spielstände
  gehören nicht dazu. Das Paket bleibt unter 10 MB.

Absturzberichte und Replays können Spielernamen enthalten. Wer nur den
Diagnosebericht teilen möchte, wählt beim Speichern den Dateityp JSON. Bei
einem defekten Spielprofil oder Hintergrundprozess bleiben die bereits
erfassten Launcher-Vorgänge verfügbar.

Weitere Details: [Internetverbindung](network/LAN-AND-INTERNET.md),
[Discord-Anzeige](DISCORD-INTEGRATION.md), [LAN](LAN-SPIELER.md).
