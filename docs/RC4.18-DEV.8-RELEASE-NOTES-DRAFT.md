# Draft: shared lobby part of rc4.18-dev.8 (not final, not released)

Entwurf nur für den Abschnitt „gemeinsame Lobby“; die Hauptsession fasst die Release-Notes zusammen.

- **Eine gemeinsame Lobby-Liste für LAN und Öffentlich.** Im Spiel (Gold: Play → WePlay Online; History: WePlay Online im Mehrspielermenü) erscheinen LAN-Spiele im selben Netz und öffentliche Spiele zusammen, jede Zeile mit der Art `[LAN]` oder `[Oeffentlich]`. LAN-Spiele sind auch ohne Internet sichtbar.
- **Erstellen: LAN oder Öffentlich.** Beim Erstellen eines Spiels fragt der Launcher, ob es im LAN oder öffentlich angeboten wird. LAN braucht kein EasyTier und keine Internet-Zustimmung.
- **Die Karte gibt die Plätze vor.** Beim Erstellen wählt der Host zuerst die Karte; die Spielerzahl der Karte (2, 3 oder 4) sind die Plätze der Lobby. **In dieser Version schließt der Host Plätze über die Kartenwahl, nicht im Lobby-Bildschirm des Spiels.** Eine Karte mit 4 Spielern wartet, bis alle vier Plätze belegt sind.
- Bekannte Grenzen: Die Listenzeile zeigt die Plätze der Karte, nicht, was der Host später im Spiel schließt. Zwei Lobbys desselben Launchers gleichzeitig gibt es nicht.

## English

- **One shared lobby list for LAN and public games.** In the game (Gold: Play → WePlay Online; History: WePlay Online in the multiplayer menu) LAN games on the same network and public games appear together, each row marked `[LAN]` or `[Public]`. LAN games are visible without Internet.
- **Create: LAN or Public.** When you create a game the launcher asks whether to offer it on the LAN or publicly. LAN needs no EasyTier and no Internet consent.
- **The map decides the seats.** When creating, the host picks the map first; the map's player count (2, 3 or 4) is the number of seats. **In this version the host closes seats by choosing the map, not on the game's lobby screen.** A four-player map waits until all four seats are taken.
- Known limits: the list row shows the map's seats, not seats the host closes later in the game. One launcher cannot host two lobbies at once.

## Verifikationsstand / Verification status (honest)

- LAN-Lobbys wurden im Lab nur über Loopback-Adressen (127.0.0.N) verifiziert, nicht mit echtem Adapter, UDP-Broadcast und Windows-Firewall. / LAN lobbies were verified in the lab over loopback addresses only, not with a real adapter, UDP broadcast and the Windows firewall.
- Die Loopback-Ausnahme gibt es nur im Lab-Prozess; Launcher, Backend und Adapter akzeptieren weiter nur private LAN-Adressen (Test). / The loopback exception exists only in the lab process; launcher, backend and adapter still accept private LAN addresses only (tested).
