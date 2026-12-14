# Changelog

All notable changes to NextGenM. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), versions: [Semantic Versioning](https://semver.org/).
Changes to the network format also raise the protocol version (see `docs/PROTOCOL.md`).

## [Unreleased]

### Added
- **Vehicles (protocol v2).** `PlayerState` carries the vehicle: model key, owner (0 = own vehicle), seat, pitch and roll; a SNAPSHOT holds at most 22 entries now. **Protocol version 2: v1 clients and servers cannot join each other.**
- Client core: `ngm_drive` (unit tested) moves another player's vehicle copy: the sender's velocity plus a pull toward the reported position, direct placement when more than 6 m off.
- **PS5: vehicles.** The local player's vehicle is sent (own vehicle: its position and rotation; someone's copy: their id). Other players' vehicles appear as copies of the right model, driven by `ngm_drive`; their peds are seated (driver or passenger), also in our own car; a copy whose driver seat we take becomes ours. Vehicle functions are checked at run time like the natives (ids, call chain, byte signature). Creation request, vehicle pool and delete as used by OpenLeonidaLoader's menu.
- **PS5: steering between snapshots.** The newest state of every other player is kept and its ped or vehicle is steered every 100 ms from it, dead-reckoned by its real age (before, every step used age 0 and ran only when a snapshot arrived).
- Client core: `ngm_client_keepalive()` sends a due ping without receiving; the PS5 payload calls it while a ped or vehicle creation waits for the game, so the server no longer times the console out during a slow creation.
- PS5: a vehicle copy the local player sits in is kept when its owner leaves (before, the player was thrown out). After a failed vehicle request the payload first takes a matching vehicle within 15 m that a late answer left behind, instead of asking again.
- PS5: a passenger that sends no vehicle model (model 0, owner set) is seated too; it was taken as on foot.
- PS5: the payload records the peds and vehicles it made in `/data/nextgenm/entities.txt`; a replaced payload removes the earlier one's leftovers in the same game process (a vehicle only if its slot still holds that model, never the one the player sits in).
- Server: a HELLO from the same IP with the same name and platform but a new port replaces the old session at once, so a restarted client no longer sees itself as a ghost for the timeout.
- Simulator: `--car MODEL_HEX` (drive a vehicle), `--ride OWNER_ID SEAT` (ride in someone's), `--speed`.
- **PS5: other players walk and run with the game's own animation.** Each update the client core (`ngm_loco`, unit tested) decides whether the character gets a new "go straight to" order (aimed 0.25 s ahead of the player, renewed only when that point moved, at a pace blended between the measured walk 1.5 m/s, run 4.9 m/s and sprint 6.3 m/s), a turn when standing, or a direct placement (more than 6 m off, or stuck for 2 s). Tested on the console: the character follows a second player walking a 3 m circle (measured radius 2.75–3.07 m, same angular speed), and the game keeps its feet on the ground.
- **PS5: characters are deleted** when their player leaves (the game's own entity removal; checked in the game's ped pool).
- **PS5: script natives called directly** on the game's script thread (`TASK_GO_STRAIGHT_TO_COORD`, `TASK_ACHIEVE_HEADING`, `SET_ENTITY_COORDS_NO_OFFSET`, `SET_ENTITY_HEADING`). Every handler is checked at run time against its native id, so a wrong address is refused instead of called.
- **PS5: game restart while running.** The payload notices that the game is gone (version signature checked every 2 s), finds the new process and makes the characters again; it waits for the player to be in the world before creating any.
- **PS5: other players visible in game** as a Jason character, made through GTA VI's creation queue (`gta6_ped.c`; route and adapter code from the GTA VI Web Menu by 0x6162 and XeMo, see README credits). Tested on the console with a server and a second player.
- PS5: the local player's facing is read from its matrix instead of being derived from movement.
- PS5: the payload logs to `/data/nextgenm/client.log` and writes its pid to `/data/nextgenm/client.pid`; `tools/ps5_redeploy.py` replaces a running payload.
- Simulator: `--at X Y Z` and `--radius R` make a test player walk around a chosen world point.
- **PS5: player position from GTA VI** (PPSA38500, only 01.002.001): the payload reads the local player's position and sends it to the server. All addresses are in `client/platforms/ps5/gta6_offsets.h`; a known value is checked first, so nothing is touched on any other game build.
- The game version reported to the server comes from the detected game (`ps5_game_version()`, 0 while the game is not running).
- **Research payload `ngm-probe`** (`client/platforms/ps5/probe/`, port 9050): read, search (values, position vectors, pointers), write, change page rights, call functions and system calls inside the game, allocate memory, resolve symbols, pattern search, threads/registers, breakpoints, notifications, start/close titles.
- **PC tools**: `tools/ngm_probe.py`, `tools/ngm_ptrchain.py`, `tools/ngm_watch.py` (restarts GTA VI after a crash).
- **Research notes** `docs/research/PPSA38500.md`: every claim marked proven (with evidence) or hypothesis.
- **CI** builds the PS5 payloads with the ps5-payload-sdk, and the third-party automation tool [PS5 DevLoop](https://github.com/griches/PS5_DevLoop) (GPL-3.0, unchanged, pinned commit) as artifact `ps5-devloop`.

### Changed
- **The whole repository is now in English** (README, docs, changelog, payload messages).
- README: prominent notice that NextGenM is not affiliated with Rockstar Games or Take-Two Interactive and that we do not encourage obtaining the game illegally; credits for all third-party work.
- PS5 payload messages in English; the default player name is `PS5-Player`.
- CI: the runner's Microsoft package source is removed before `apt-get update` (it sometimes answered 403 and broke the build).
- PS5 build with `-std=gnu99` and `-DNGM_PS5=1`; math comes from the SDK's libc (no `-lm`).
- Shell scripts with LF line endings and the executable bit (`.gitattributes`); URLs point to `skbenni/NextGenM`.

### Fixed
- PS5: a finished game's pid could still be read (foreign data), so a game restart was never noticed.
- PS5: a failing order is logged once instead of every update.

### Known limitations
- Only GTA VI 01.002.001 on PS5.
- Every other player appears as Jason; vehicles are not synced yet.
- No **Online Mode** entry in the game menu yet; connect with `autoconnect.txt`.
- `ngm-probe`'s `pwatch` (data watchpoint) never hit on the PS5 and is not reliable.

## [0.1.0] – 2026-12-13

First foundation: server, protocol and client core.

### Added
- **Protocol v1** (UDP, little-endian, at most 1200 bytes per packet) with a platform field (PS5, Xbox Series, PC) for later crossplay; spec in `docs/PROTOCOL.md`.
- **Rust crate `ngm-protocol`**: encode/decode of all packets, limits, name and value checks.
- **Server `ngm-server`**:
  - join with a session token, repeat of lost WELCOME packets, rejection with a reason (full, version, platform, name);
  - position relay at a configurable tick rate (default 20/s), split over several packets for many players;
  - player list (ROSTER) on join and every 2 s, leave/timeout notices;
  - server list query (QUERY/INFO): name, description, players, ping, platforms;
  - protection: token + address binding, sequence numbers, value ranges, rate limit for unauthenticated packets;
  - TOML config with validation, clean shutdown (players are told), logs without colour codes under systemd.
- **Ubuntu install** `deploy/install.sh` (release download with SHA-256 check, or build from source), hardened systemd service, ufw rule; `Dockerfile`.
- **C client core** (`client/core`, C99): protocol, non-blocking UDP (POSIX/Winsock, IPv4/IPv6, DNS), session client with remote players, server list (IP or domain, save/load, status query), Online Mode menu logic.
- **Game interface** `ngm_game.h`: the only part each platform has to implement.
- **PS5 payload skeleton** (`client/platforms/ps5`): network loop, `/data/nextgenm/` config, autoconnect for tests.
- **Desktop simulator** `ngm-sim` (query/join/menu) as a test client and reference implementation.
- **Tests**: Rust unit and UDP integration tests, C unit tests, interop test (Rust server + C clients with PS5 and PC ids).
- **CI** (GitHub Actions, Ubuntu): format, clippy, tests, interop, PS5 syntax check, shellcheck. **Release workflow** for Linux x86_64 and ARM64.

### Known limitations
- No encryption (planned for protocol v2).

[Unreleased]: https://github.com/skbenni/NextGenM/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/skbenni/NextGenM/releases/tag/v0.1.0
