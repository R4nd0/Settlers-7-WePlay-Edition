# WePlay: So startest du

Der Starter hat drei Reiter: **Start**, **Einstellungen** und **Hilfe**. Es gibt
genau einen Startknopf, **S7 starten**. Einzelspieler, LAN und WePlay Online
wählst du danach im Spiel.

| Du möchtest … | Was du tust |
| --- | --- |
| Allein spielen (Kampagne, KI, Kartograph) | **S7 starten**, im Spiel den Einzelspieler-Modus wählen. |
| Mit Freunden im selben Heimnetz spielen | **S7 starten**, im Spiel **LAN** wählen. WePlay findet die LAN-Gruppe automatisch; IP-Eingaben sind nicht nötig. |
| Mit Freunden an anderen Orten spielen | **S7 starten**, im Spiel **Mehrspieler → WePlay Online** wählen und eine Lobby erstellen oder beitreten. Gold, Ubisoft History und Steam History spielen zusammen. |

Alle Mitspieler brauchen dieselbe WePlay-Version und ihre eigene unterstützte
S7-Installation. Den Spielernamen änderst du auf der Startseite (nur History;
Gold nimmt den Namen aus dem Spielprofil).

## Die Startseite

- **Spielername** und **S7 starten**.
- **Offene Spiele**: eine reine Anzeige der Spieleliste. Beitreten kannst du nur
  im Spiel. Sobald das Lobby-System es liefert, zeigt die Spalte **Art**, ob ein
  Spiel im LAN oder öffentlich ist.
- Eine **Grafikzeile** mit **Ändern** (führt zu Einstellungen → Grafik).
- Ein Hinweis, wenn ein Update bereitsteht, mit **Installieren** und **Details**.

## Einstellungen

- **Grafik**: wie bisher. Beim Start fragt WePlay nach, wenn noch ungespeicherte
  Grafikänderungen offen sind.
- **Netzwerk**: **Privaten LAN-Zugriff erlauben** (Windows-Netzwerkfreigabe).
  Unter **Erweitert** steht der LAN-Erkennungsport (Standard 9112; alle
  LAN-PCs müssen denselben Port verwenden). WePlay Online braucht hier nichts.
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

Im Spiel gibt es unter **Mehrspieler → WePlay Online** die Liste der Lobbys mit
**Beitreten** und, wenn dein S7 es unterstützt, **Lobby erstellen**. Der Starter
fragt dann einmal nach deiner Zustimmung zur Netzwerkverbindung; beim Erstellen
fragt er zuerst, ob das Spiel im LAN oder öffentlich angeboten wird. Eine Zahl der
Spieler gibt es nicht: die Karte gibt die Plätze vor, und in der Lobby des Spiels
lässt du Plätze offen oder machst sie zu. S7 bleibt offen. Wer beitritt, bekommt
einen freien Platz; die Partie startest du im Spiel.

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

Unter **Grafik → Grafikpipeline** stehen in rc4.04 für alle Windows-Ausgaben
DXVK 3.1.1 (Standard), DXVK-Async 1.10.3 (Vulkan 1.1), DXVK-GPLAsync 2.6.2-1
(Vulkan 1.3) und natives D3D9 (Windows) zur Wahl. **Speichern** übernimmt die
Auswahl für den nächsten Spielstart. Die optionale Grafikprüfung unter Hilfe
prüft den Standardrenderer. Die alternativen Renderer wählen die GPU automatisch.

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
[DXVK-Bildqualität](DXVK-QUALITY.md).

[Windows-Netzwerkfreigaben](WINDOWS-NETWORK-PERMISSIONS.md) beschreibt die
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

Weitere Details: [Internetverbindung](RC3-INTERNET.md),
[Discord-Anzeige](DISCORD-INTEGRATION.md), [LAN](LAN-SPIELER.md).
