# NextGenM

**Eine offene Multiplayer-Plattform für GTA VI – im Stil von FiveM.**
Jeder kann einen eigenen Server (z. B. auf einem Ubuntu-VPS) betreiben; Spieler treten über „Online Modus“ im Hauptmenü bei und sind gemeinsam in derselben Welt.

> [!CAUTION]
> ## ⚠️ Inoffizielles Fan-Projekt – nicht von Rockstar Games
> - **NextGenM ist in keiner Weise mit Rockstar Games, Take-Two Interactive oder deren Partnern verbunden, wird nicht von ihnen unterstützt und ist nicht von ihnen genehmigt.** „Grand Theft Auto“, „GTA“ und „GTA VI“ sind Marken von Take-Two Interactive.
> - **Wir rufen nicht dazu auf, sich das Spiel illegal zu besorgen.** Du brauchst eine **eigene, legal gekaufte** Kopie von GTA VI. Frag hier nicht nach Spielkopien, Dumps, Keys oder Download-Links – solche Anfragen werden gelöscht.
> - **Dieses Repository enthält keine Spieldateien, keine Spiel-Assets und keinen Spielcode.** Es wird nichts davon verbreitet.
> - Nur für Einzelspieler-Spielstände und eigene Server gedacht. Nicht mit Rockstar-Onlinediensten benutzen, nicht zum Schummeln oder um anderen zu schaden.
> - Benutzung auf eigenes Risiko: Mods können Spielstände beschädigen oder das Spiel abstürzen lassen.

## Stand (v0.1.0 – Fundament)

| Baustein | Status |
|---|---|
| Netzwerkprotokoll v1 (UDP, plattformneutral) | ✅ fertig, dokumentiert ([docs/PROTOCOL.md](docs/PROTOCOL.md)) |
| Server `ngm-server` (Rust) – Lobby, Positionsabgleich, Serverliste, Timeouts | ✅ fertig, getestet |
| Installation auf Ubuntu (systemd), Docker | ✅ |
| Client-Kern (C) – Verbinden, Mitspieler-Sync, Serverliste per IP/Domain, Menü „Online Modus“ | ✅ fertig, getestet |
| Desktop-Simulator (Testclient ohne Spiel) | ✅ |
| PS5-Payload – Netzwerk, Konfiguration, Auto-Connect | ✅ auf der Konsole getestet (GTA VI 01.002.001) |
| PS5: eigenen Spieler lesen | ✅ |
| PS5: Mitspieler anzeigen (Jason-Figur, Position und Blickrichtung vom Server) | ✅ auf der Konsole gesehen; noch ohne Laufanimation, Löschen fehlt (Figur wird geparkt) |
| PS5: Menüeintrag „Online Modus“ | ❌ offen |
| Xbox / PC | 🔜 vorbereitet (gleiches Protokoll, gleicher Client-Kern) |

Was im Spiel aktuell möglich sein soll: Server beitreten und die anderen Spieler sehen – noch keine weiteren Aktionen (bewusst, siehe Roadmap).

## Server installieren (Ubuntu / Debian)

```sh
curl -fsSL https://raw.githubusercontent.com/skbenni/NextGenM/main/deploy/install.sh | sudo bash
```

Das Skript installiert `ngm-server` nach `/opt/nextgenm`, legt `/etc/nextgenm/server.toml` an, richtet den systemd-Dienst `nextgenm` ein und öffnet UDP-Port **27450** in `ufw` (falls aktiv). Gibt es noch kein Release, baut es aus dem Quellcode.

```sh
sudo nano /etc/nextgenm/server.toml     # Name, Beschreibung, max. Spieler …
sudo systemctl restart nextgenm
journalctl -u nextgenm -f               # Logs
```

Läuft der Server zu Hause hinter einem Router: **UDP 27450** weiterleiten.

**Docker:**

```sh
docker build -t nextgenm .
docker run -d --name nextgenm -p 27450:27450/udp nextgenm
```

**Von Hand:**

```sh
cargo build --release -p ngm-server
./target/release/ngm-server --print-config > server.toml
./target/release/ngm-server --config server.toml
```

## Im Spiel (Ziel-Ablauf)

1. Hauptmenü → **Online Modus**
2. **+ Server hinzufügen** → IP oder Domain eingeben (`203.0.113.5`, `play.example.com:27450`, `[2001:db8::1]:27450`)
3. Die Liste zeigt Name, Spieler und Ping jedes Servers → Server wählen → beitreten
4. Im Pausemenü unter **Online Modus**: Mitspielerzahl, Ping, **Server verlassen**

Die Menülogik dafür ist fertig (`client/core/src/ngm_menu.c`) und lässt sich ohne Konsole ausprobieren:

```sh
cmake -S client -B client/build && cmake --build client/build
./client/build/ngm-sim menu 127.0.0.1 Tester            # Menü-Durchlauf
./client/build/ngm-sim join 127.0.0.1 Lucia --platform ps5
./client/build/ngm-sim query play.example.com
```

## Aufbau

```
protocol/            Rust: Protokoll (encode/decode)       ─┐ identisches Format,
client/core/         C: Protokoll, Client, Serverliste, Menü ─┘ in CI gegeneinander getestet
server/              Rust: ngm-server
client/platforms/
  ps5/               PS5-Payload (ps5-payload-sdk)
  desktop-sim/       Testclient / Referenz-Implementierung der Spiel-Schnittstelle
deploy/              install.sh, systemd-Dienst, Beispielkonfiguration
docs/                Protokoll, Architektur & Crossplay
```

Details und der Weg zu Xbox/PC-Crossplay: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Entwicklung

```sh
cargo test --all                                   # Protokoll + Server
cmake -S client -B client/build && cmake --build client/build && ctest --test-dir client/build
scripts/interop-test.sh target/release/ngm-server client/build/ngm-sim   # Server + C-Clients
```

Alle Änderungen stehen in [CHANGELOG.md](CHANGELOG.md).

## Lizenz

MIT – siehe [LICENSE](LICENSE).

### Danksagung und übernommener Code

Das Erzeugen von Figuren auf der PS5 (`client/platforms/ps5/gta6_ped.c`: Weg über die Erzeugungs-Warteschlange, Aufruf-Höhle, Aufruf-Stub und Erzeugungs-Adapter) stammt aus dem
[GTA VI Web Menu](https://github.com/firmanjml/gta6-web-menu). Es baut auf
[GTA VI Live Mods](https://github.com/0xOthmanGTA/GTA6-Live-Mods) von **0x6162** und
[Basic Menu](https://github.com/OnlyMoisties/basic-menu-src) von **XeMo** auf. Danke!
Für diese Teile gelten zusätzlich deren Bedingungen: Namensnennung, das Projekt bleibt öffentlich und quelloffen, kein Verkauf.
