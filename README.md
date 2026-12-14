# NextGenM

**An open multiplayer platform for GTA VI, in the spirit of FiveM.**
Anyone can run their own server (for example on an Ubuntu VPS). Players join through **Online Mode** in the game's main menu and share one world.

> [!CAUTION]
> ## ⚠️ Unofficial fan project – not made by Rockstar Games
> - **NextGenM is not affiliated with, endorsed, sponsored or approved by Rockstar Games, Take-Two Interactive or their partners in any way.** "Grand Theft Auto", "GTA" and "GTA VI" are trademarks of Take-Two Interactive.
> - **We do not encourage anyone to obtain the game illegally.** You need **your own, legally purchased** copy of GTA VI. Do not ask here for game copies, dumps, keys or download links; such requests will be deleted.
> - **This repository contains no game files, no game assets and no game code**, and none are distributed.
> - Meant for single-player saves and your own servers only. Do not use it with Rockstar's online services, to cheat, or to harm other people.
> - Use at your own risk: mods can damage saves or crash the game.

## Status

Game build supported so far: **GTA VI PPSA38500 01.002.001 on PS5** (jailbroken console).

| Part | Status |
|---|---|
| Network protocol v1 (UDP, platform neutral) | ✅ done, documented ([docs/PROTOCOL.md](docs/PROTOCOL.md)) |
| Server `ngm-server` (Rust): lobby, position relay, server list, timeouts | ✅ done, tested |
| Install on Ubuntu (systemd), Docker | ✅ |
| Client core (C): connect, player sync, server list by IP/domain, Online Mode menu logic, movement logic | ✅ done, tested |
| Desktop simulator (test client without the game) | ✅ |
| PS5 payload: network, config, autoconnect, log file | ✅ tested on the console |
| PS5: read the local player (position, facing) | ✅ |
| PS5: show other players as characters (Jason for now) | ✅ seen on the console |
| PS5: characters walk and run with the game's own animation | ✅ tested on the console |
| PS5: characters are deleted when a player leaves | ✅ tested on the console |
| PS5: survives a game restart (finds the new game, makes the characters again) | ✅ tested on the console |
| PS5: vehicles (see others drive, ride along, they ride with you) | ✅ tested on the console (creating a vehicle can still fail now and then, see research notes) |
| PS5: **Online Mode** entry in the main menu | 🔜 planned (until then: `autoconnect.txt`) |
| Xbox / PC | 🔜 prepared (same protocol, same client core) |

What works in game today: join a server, see the other players walk, run and drive, and ride along in each other's cars. Nothing else yet, on purpose (see the roadmap in [CHANGELOG.md](CHANGELOG.md)).

## Try it on a PS5

1. Run a server (below) and note its address.
2. On the console, put the address into `/data/nextgenm/autoconnect.txt` (for example over FTP), e.g. `192.168.1.10:27450`. Optional: your name in `/data/nextgenm/name.txt`.
3. Start GTA VI, load into the world, then send `nextgenm.elf` (from the CI artifacts) to your ELF loader (port 9021).
4. The payload logs to `/data/nextgenm/client.log`.

Details: [client/platforms/ps5/README.md](client/platforms/ps5/README.md).

## Install a server (Ubuntu / Debian)

```sh
curl -fsSL https://raw.githubusercontent.com/skbenni/NextGenM/main/deploy/install.sh | sudo bash
```

The script installs `ngm-server` to `/opt/nextgenm`, creates `/etc/nextgenm/server.toml`, sets up the systemd service `nextgenm` and opens UDP port **27450** in `ufw` (if active). Without a release it builds from source.

```sh
sudo nano /etc/nextgenm/server.toml     # name, description, max players ...
sudo systemctl restart nextgenm
journalctl -u nextgenm -f               # logs
```

Server at home behind a router: forward **UDP 27450**.

**Docker:**

```sh
docker build -t nextgenm .
docker run -d --name nextgenm -p 27450:27450/udp nextgenm
```

**By hand:**

```sh
cargo build --release -p ngm-server
./target/release/ngm-server --print-config > server.toml
./target/release/ngm-server --config server.toml
```

## In game (target flow)

1. Main menu → **Online Mode**
2. **+ Add server** → enter an IP or domain (`203.0.113.5`, `play.example.com:27450`, `[2001:db8::1]:27450`)
3. The list shows each server's name, players and ping → pick one → join
4. Pause menu → **Online Mode**: player count, ping, **Leave server**

The menu logic is done (`client/core/src/ngm_menu.c`) and can be tried without a console:

```sh
cmake -S client -B client/build && cmake --build client/build
./client/build/ngm-sim menu 127.0.0.1 Tester            # walk through the menu
./client/build/ngm-sim join 127.0.0.1 Lucia --platform ps5
./client/build/ngm-sim join 127.0.0.1 Lucia --at -2270 -5709 4.5 --radius 3   # walk in a circle there
./client/build/ngm-sim query play.example.com
```

## Layout

```
protocol/            Rust: protocol (encode/decode)                 ─┐ same format,
client/core/         C: protocol, client, server list, menu, movement ─┘ tested against each other in CI
server/              Rust: ngm-server
client/platforms/
  ps5/               PS5 payload (ps5-payload-sdk)
  desktop-sim/       test client and reference implementation of the game interface
deploy/              install.sh, systemd service, example config
docs/                protocol, architecture, research notes, console automation
tools/               PC helpers for the PS5 (probe, redeploy, watchdog)
```

Details and the way to Xbox/PC crossplay: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
How the game was researched (with evidence for every claim): [docs/research/PPSA38500.md](docs/research/PPSA38500.md).

## Development

```sh
cargo test --all                                   # protocol + server
cmake -S client -B client/build && cmake --build client/build && ctest --test-dir client/build
scripts/interop-test.sh target/release/ngm-server client/build/ngm-sim   # server + C clients
```

PS5 payloads are built in CI (GitHub Actions). Every change is listed in [CHANGELOG.md](CHANGELOG.md).

## License

MIT, see [LICENSE](LICENSE). Some parts carry extra conditions from their sources (below).

### Credits and third-party work

- **Creating characters on PS5** (`client/platforms/ps5/gta6_ped.c`: the route through the game's creation queue, the call cave, the call stub and the creation adapter) comes from the
  [GTA VI Web Menu](https://github.com/firmanjml/gta6-web-menu), which builds on
  [GTA VI Live Mods](https://github.com/0xOthmanGTA/GTA6-Live-Mods) by **0x6162** and
  [Basic Menu](https://github.com/OnlyMoisties/basic-menu-src) by **XeMo**. Thank you!
  Their conditions apply to these parts as well: credit, the project stays public and open source, no selling.
- **Native names and ids**: the GTA VI NativeDB from [ScriptHook VI](https://github.com/modpapi/scripthook-vi) (CC BY 4.0), as shipped with [ViceHook](https://github.com/0x000NULL/vicehook). The handler addresses for our build were found in our own analysis and are checked at run time.
- **How other players' characters are walked** (one "go straight" order aimed ahead, pace from speed, snap only when far): learned from the analysis of LeonidaMenu v0.6 in [GotTwoApples](https://github.com/TideOPL/GotTwoApples) (`docs/research/leonida/NOTES.md`) by TideOPL and contributors. Our code is written from scratch; no GotTwoApples code is used.
- **Native call context, game addresses and the vehicle route** (creation request, vehicle pool, delete) learned from [OpenLeonidaLoader](https://github.com/bizkut/OpenLeonidaLoader) by bizkut; every address re-checked against our own dump and tested on the console. No code is copied.
- Console automation: [PS5 DevLoop](https://github.com/griches/PS5_DevLoop).
