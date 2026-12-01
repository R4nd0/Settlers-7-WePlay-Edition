# Kingfredo – Wirtschaftsstrategie für Siedler 7

Kingfredos nächster Vergleich sollte die **Versorgung der ersten fünf
Novizen** prüfen. Die aktuelle Fassung gewann das Gold-Viererspiel auf
Grassland Mesa und hatte nach der Eröffnung in jeder Bevölkerungsstichprobe
mindestens zwölf Plätze frei. Der Spielbericht des vorherigen Laufs zeigte
bereits eine hohe Klerikerproduktion. Für beide Läufe fehlt die Reihenfolge
der tatsächlich abgeschlossenen Forschungen.

## Produktionsketten

| Ziel | Kette und gemeinsamer Engpass |
| --- | --- |
| Bau und Wohnraum | Holz → Bretter. Stein kommt aus dem Steinbruch oder dem Handel. Lager, Transport und Baumeister bestimmen, wann vorhandenes Material auf der Baustelle ankommt. |
| Frühe Forschung | Getreide und Wasser → Bier. Getreide → Mehl → Brot. Fisch kann Brot als einfache Nahrung ersetzen. Fünf Novizen kosten zusammen fünf Bier und zehn einfache Nahrung. Ornamentation hat im Basisprofil einen Preis von drei Novizen. |
| Fortgeschrittene Forschung | Holz und Wasser → Papier → Bücher. Brüder brauchen zusätzlich Bier und einfache Nahrung. Väter konkurrieren über Bücher, Bier, Wurst und Schmuck mit anderen Zweigen. |
| Handel | Wasser → Wolle → Tuch → Kleidung. Kleidung unterstützt die Händlerproduktion. Der Weg zum Markt oder Hafen entscheidet, ob die Wirtschaft die Handelsangebote auch nutzen kann. |
| Werkzeuge und Waffen | Eisenerz und Kohle → Eisen. Werkzeugmacher und Schmied verbrauchen jeweils Holz und Eisen. Neue Werkhöfe brauchen in der Regel ein Werkzeug, daher kann ein leerer Werkzeugbestand auch eine gut geplante Expansion anhalten. |
| Münzen und Schmuck | Gold und Kohle → Münzen. Gold und Eisen → Schmuck. Mehr Münzproduktion hilft, solange sie Kohle für Eisen und Gold für benötigten Schmuck übrig lässt. |
| Wurst | Jäger liefern Wild. Schweinezucht liefert Tiere aus Getreide und Wasser. Metzger machen daraus Wurst. Die Schweinezucht ist eine Alternative, wenn die Jagd nachlässt, beansprucht aber Rohstoffe der Bierkette. |

Rezepturen und Novizenkosten wurden gegen die lokalen Profile
`Script/profiles/buildings.lua`, `settlers.lua` und `technologies.lua`
geprüft. Die Übersicht zu Ketten und Betriebsarten stützt sich außerdem
auf das [Ubisoft-Handbuch, S. 20–23][manual] und den
[Rohstoffführer von Prima][resources].

## Was die Tipps für Kingfredo bedeuten

- **Wurstkette zuerst versorgen.** Ein Jäger mit besserer Verpflegung liefert
  drei Einheiten Wild pro Zyklus. Drei entsprechend verpflegte Metzgerzyklen
  ergeben sechs Würste bei insgesamt vier verbrauchten Würsten. Die
  rechnerischen zwei Würste Überschuss hängen von Jagdertrag, Durchsatz und
  Transport ab. Bei fest eingestellter Verpflegung kann ein Betrieb auf
  die fehlende Nahrung warten. Die vorhandenen zwölf Würste sind ein
  Bestandsziel. Für weitere Verbraucher erst den verfügbaren Überschuss
  messen. Bei vollen Lagern, leeren Jagdgründen oder Wurstknappheit helfen
  eine kürzere Lieferkette, einfache Verpflegung als Übergang oder eine
  separate Schweinekette. Ubisoft änderte die Wurstzuteilung an Metzger
  bereits in Patch 1.03. Die japanische Community schlägt für knappe
  Jagdgründe einen Jäger mit zwei Metzgern vor. Je ein Zyklus dieser
  drei Betriebe lässt rechnerisch eine Wurst und eine Einheit Wild
  übrig. Das ist eine Aufstellung zum Vergleichen. Settlers Centrum
  beschreibt Grassland Mesa als wild- und holzarm. Dort lohnt es sich,
  die Schweinezucht früh vorzubereiten und den Getreidebedarf der
  Brauerei mitzuerfassen. [Entwicklertipps zu Verpflegung][studio] ·
  [Ubisoft-Patchnotizen 1.03][patch103] ·
  [Japanischer Community-Guide][community] · [Settlers Centrum][mesa]
- **Lager nach Lieferproblemen ausbauen.** Arbeiter liefern an ihr
  nächstes Lager, Träger bewegen Waren von Lager zu Lager. Beginne mit
  kurzen Wegen zwischen Brauerei, Bäckerei und Kirche. Baue einen
  Lagerausbau oder eine gepflasterte Strecke dort, wo volle Bestände oder
  Wartezeit den Durchsatz begrenzen. Zusätzliche Träger brauchen
  Wohnraum. Das Projektprofil hat dafür bereits `CAnalyzeStorehouseEfficiency`,
  `StorehouseUpgradeNeed` und den Straßenplan. Erst die Auslastung
  beobachten, bevor ihre Gewichte geändert werden.
  [Ubisoft-Handbuch, S. 18–19][manual] · [PC Games, Grundlagentipps][pcgames]
- **Geologen nach Vorkommen steuern.** Die Entwickler nennen eine
  3:3-Aufteilung fürs gleiche Vorkommen und je nach Lage 2:4 oder 4:2.
  Das stützt 50 Prozent als Startwert. Der aktuelle Offline-Prototyp
  zählt nach Rohstofftyp. Bei mehreren Kohleminen sollte er nach
  Vorkommen gruppieren, damit die Geologen die Vorkommen der fördernden
  Bergleute tatsächlich auffüllen. Erzbestand und Lieferung messen,
  bevor die Quote geändert wird.
  [Handbuch, Geologen][manual] · [Entwicklertipps zu Minen][studio]
- **Siegpunkte von der Karte ableiten.** Grassland Mesa verlangt sechs
  Punkte. Die lokalen Profile bestätigen mindestens drei Technologien
  für die Chance auf `MostTechnologies` und fünf Handelsposten für
  `TradePosts`. Beide Punkte bleiben umkämpft. Je nach Besitz und
  Erreichbarkeit können Forschung, Handel und ein Siegpunktsektor den
  schnellsten Weg bilden. Für den Countdown einen siebten erreichbaren
  Punkt einplanen. Der Entwickler empfiehlt diesen Puffer, wenn Gegner
  dynamische Punkte zurückholen können. Der Wurstverbrauch kann mit dem
  dynamischen Punkt `Ascetic` konkurrieren. Die Karte und ihre verfügbaren
  Punkte vor dem Test prüfen. Bei verfügbaren Quest-Siegpunkten lohnt
  sich ein Blick auf die Kosten vor dem Ausbau. Die Entwickler weisen
  darauf hin, dass Questkosten mit dem eigenen Punktestand steigen.
  [Handbuch, S. 40][manual] ·
  [Entwicklertipps zu Siegpunkten][studio] ·
  [Patch 1.10 zu Ascetic und Pacifist][patch110]

## Reihenfolge der Vergleichstests

| Versuch | Änderung gegenüber dem siegreichen Build | Entscheidung |
| --- | --- | --- |
| 1. Novizenversorgung | Nur `BeerPrefStock` von 0 auf 5 und `PlainFoodPrefStock` von 0 auf 10 setzen. Das sind Bestandssollwerte für die Einkaufsliste der ersten fünf Novizen. | Bei gleicher Karte und gleichem Gegnerfeld den Zug der ersten, dritten und fünften Novizenausbildung sowie Beginn und Abschluss von Ornamentation vergleichen. Ausbleibendes Bier und fehlende einfache Nahrung getrennt zählen. |
| 2. Werkzeug | Separat `ToolPrefStock` von 5 auf 8 prüfen. Anschließend testen, ob bedarfsabhängige Produktion knappe Lieferungen schneller deckt. Der gemeinsame Werkzeugplan schaltet den Werkzeugmacher derzeit auf Dauerproduktion. | Dauer bei null Werkzeug und Wartezeit fertiger Werkhöfe messen. Eisenbestand und belastete Wurstkette als Gegenprobe erfassen. |
| 3. Logistik | Pro Versuch entweder Lager am Engpass oder schnellere Hauptstraße. Sägewerk, Steinbruch und Klerikerversorgung haben Vorrang, wenn sie den Ausbau bremsen. | Zeit zwischen Bauauftrag und Fertigstellung, Leerlauf der Brauerei, Lagerwartezustände und Zahl aktiver Baumeister messen. |
| 4. Siegpunkt-Entscheidungen | Ornamentation zuerst, solange erreichbar. Danach die günstigsten erreichbaren Technologien für `MostTechnologies` priorisieren. Erst bei klarer Versorgung in den Handel umschalten. Kampf vor allem für erreichbare Siegpunktsektoren und zum Sichern des Handelswegs einsetzen. | Zeitpunkt des dritten Forschungsabschlusses, des fünften Handelspostens, des ersten Zielstands und des gehaltenen Countdowns erfassen. |

Die Zahlen 5/10, 8 und der siebte Punkt sind die jeweiligen Testziele.
Die Standarderöffnung gibt den Forschern Vorrang, erlaubt Handel aber
sobald die Novizenproduktion verfügbar ist. Für eine strikte Sperre bis
zum Abschluss von Ornamentation braucht die KI einen belegten Zugriff auf
den Technologiezustand. Zuerst diesen Zustand messen. Die native
Forschung kann bei konkurrierenden Geboten teurer werden.
[Handbuch, S. 37–40][manual] · [Entwicklertipps zur Eröffnung][studio]

Welche Folgetechnologie sich lohnt, hängt vom nächsten Engpass ab. Die
lokalen Technologiedaten geben Hygiene zusätzlichen Wohnraum pro Haus,
Architektur kürzere Bauzyklen und günstigere ausgewählte Ausbauten sowie
Ingenieurwesen freie Werkzeugversorgung für Arbeiter. Der erste Test
sollte ihren teureren Klerikerbedarf getrennt vom günstigen
Prestige-Einstieg messen. Danach lässt sich eine Wirtschaftsforschung
gegen einen schnelleren dritten Abschluss vergleichen.
[Entwicklertipps zur Forschung][studio]

Für eine erste Viererserie den siegreichen Build und jede Variante mit
identischer Besetzung auf Schwer bei 10× vergleichen. Startpositionen
rotieren und Gold und History separat betrachten. Ergebnisse in
Simulationszügen erfassen. Der dokumentierte Gold-Einzelsieg ist die
Referenz für die nächste Messung. Für eine belastbare Verbesserung
zählen wiederholte Siege und ein früherer gehaltener Zielstand.

Alte Guides liefern Vergleichswerte. Patch 1.08 änderte unter anderem
Startwaren, Wechselkurse und Einheitenkosten. Patch 1.10 korrigierte
Fehler bei der Vergabe von Asket und Pazifist. Die History Edition
enthält laut Ubisoft sämtliche DLC. Preise und Schwellen für einen
konkreten Versuch aus dem aktiven Profil und der Testkarte lesen.
[Patch 1.08][patch108] · [Patch 1.10][patch110] ·
[Ubisoft zur History Edition][history]

[manual]: https://files.replacementdocs.com/The_Settlers_7_-_UK_Manual_-_PC.pdf
[studio]: https://primagames.com/eguides/settlers-7-paths-to-a-kingdom/essentials/developer-tips/from-inside-the-studio
[resources]: https://primagames.com/eguides/settlers-7-paths-to-a-kingdom/walkthrough/game-basics/resources
[pcgames]: https://www.pcgames.de/Die-Siedler-7-Spiel-21505/Tipps/Die-Siedler-7-Loesung-der-Kampagne-und-allgemeine-Tipps-zu-Handel-Krieg-und-Wirtschaft-743441/3/
[patch103]: https://static2.cdn.ubi.com/gamesites/thesettlers7/us/patchnotes/Settlers7_PatchNotes_v1_03.pdf
[patch108]: https://www.worthplaying.com/article/2010/7/31/news/75915-the-settlers-7-paths-to-a-kingdom-v108-patch-available-now/
[patch110]: https://store.steampowered.com/oldnews/4392
[history]: https://news.ubisoft.com/en-us/article/4URbd4lF5dYqgPiBzeaocE/the-settlers-history-collection-out-now
[community]: https://wikiwiki.jp/settlers7/%E6%88%A6%E8%A1%93%E6%8C%87%E5%8D%97
[mesa]: https://www.settlers.cz/s7/dlc2
