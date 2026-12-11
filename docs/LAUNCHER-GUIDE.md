# WePlay: Welcher Startweg ist richtig?

Diese Anleitung beschreibt die überarbeitete Oberfläche im Entwicklungsstand.
Der veröffentlichte RC3.5-Download verwendet teilweise noch die bisherigen
Beschriftungen; Verbindungsablauf und Spielauswahl sind gleich.

| Du möchtest … | Startweg | Was passiert? |
| --- | --- | --- |
| S7 starten und im Spiel wählen | **S7 starten** | S7 startet mit LAN-Erkennung. Kampagne, KI, Kartograph, LAN und WePlay-Online wählst du im Spiel. |
| Mit Freunden im selben Heimnetz spielen | **Im selben Netzwerk** → **LAN-Spiel öffnen** | WePlay findet die LAN-Gruppe automatisch. Alle starten diesen Modus; IP-Eingaben sind nicht nötig. |
| Mit Freunden an anderen Orten spielen | **Internet (Crossplay)** → **Öffentliche Lobby öffnen** | Einer bietet eine öffentliche Crossplay-Lobby an, die anderen treten aus der Spieleliste bei. Gold, Ubisoft History und Steam History spielen zusammen. |

Alle Mitspieler brauchen dieselbe WePlay-Version und ihre eigene unterstützte
S7-Installation. Der Spielername lässt sich vor dem Start auf der LAN- oder
Internetseite ändern.

## Offene Plätze und Beitritt aus dem Spiel

Beim Anbieten einer Lobby wählst du die Zahl der **Spieler (Menschen)**, 2 bis 4.
Die Lobby gibt es sofort, dein S7 startet mit ihr. Wer beitritt, bekommt einen
freien Platz und sein S7 startet gleich in die Lobby. Die Partie startest du im
Spiel, sobald alle Plätze besetzt sind; wer vorher geht, macht den Platz wieder
frei. Eine Lobby gilt für eine Partie; für ein Neuladen erstellst du eine neue.

Im Spiel gibt es unter **Mehrspieler → WePlay Online** die Liste der Lobbys mit
**Beitreten** und, wenn dein S7 es unterstützt, **Lobby erstellen**. Der Starter
fragt dann einmal nach deiner Zustimmung zur Netzwerkverbindung; S7 bleibt offen.
Ältere Pakete schließen S7 und der Starter tritt für dich bei.

## Internet: die öffentliche Crossplay-Lobby

Internetspiele laufen ausschließlich über die öffentliche Crossplay-Lobby
(seit dem Stand nach rc4.18). Jede Ausgabe – Gold, Ubisoft History und Steam
History – kann eine Lobby anbieten oder beitreten, in jeder Mischung. Den
früheren Weg **Privat im Internet** mit Raumeinladung gibt es nicht mehr.

**Du bietest eine Lobby an:**

1. **Internet (Crossplay)** → **Öffentliche Lobby öffnen** wählen.
2. Spielernamen und Karte wählen, dann **Öffentliches Spiel anbieten**. Bei
   Bedarf die Windows-Netzwerkfreigabe bestätigen.
3. Die Lobby erscheint in der Spieleliste. Im Warteraum siehst du, wer beigetreten ist.
4. Sobald mindestens zwei Spieler da sind, **Starten** wählen. KI, Burgen,
   NEO-Logistik oder einen Spielstand wählst du anschließend in der Spiel-Lobby.

**Du trittst bei:**

1. **Internet (Crossplay)** → **Öffentliche Lobby öffnen** wählen.
2. Eine offene Lobby in der Liste auswählen und **Beitreten** wählen.
3. Im Warteraum warten, bis der Host startet.

Einträge als **Andere WePlay-Version** stammen von einer anderen Version (zum
Beispiel ein älteres Spiel nur einer Ausgabe) und lassen sich nicht betreten.
Alle Mitspieler brauchen dieselbe WePlay-Version.

## Was macht Discord?

Discord hilft beim **Finden von Mitspielern**. Es ist kein zusätzlicher
Spielmodus, und zum Spielen oder Beitreten ist keine Discord-Verknüpfung nötig.
Crossplay-Lobbys stehen in der Spieleliste des Starters; Discord kündigt sie
nicht zusätzlich an.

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
