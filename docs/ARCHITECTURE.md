# Architecture

```
            ┌──────────────── Console / PC ─────────────────────┐
            │  Game (GTA VI)                                    │
            │     ▲  game hooks (per platform and game build)   │
            │     │  ngm_game_api / ngm_menu_view               │
            │  ┌──┴────────────────────────────────┐            │
            │  │ client/core (C, platform neutral)  │            │
            │  │  menu · server list · client       │            │
            │  │  movement (ngm_loco)               │            │
            │  │  protocol · UDP (ngm_net)          │            │
            │  └──────────────┬────────────────────┘            │
            └─────────────────┼─────────────────────────────────┘
                              │ UDP, protocol v1
                    ┌─────────┴─────────┐
                    │ ngm-server (Rust) │  ← runs on any Linux server
                    │  lobby · sync     │
                    └───────────────────┘
```

## Principles

1. **The server knows no platform details.** It manages players and relays their state. Whether a player is on PS5, Xbox or PC is just a field (`platform`), for display and the server setting `allowed_platforms`.
2. **One client core for all platforms.** `client/core` is portable C99 with no dependencies besides BSD sockets (or Winsock). It builds with the PS5 payload SDK, MSVC/MinGW (PC, Xbox GDK) and gcc/clang (Linux, CI).
3. **Everything game-specific sits behind a narrow interface** (`client/core/include/ngm_game.h`): read the local player, create/move/delete other players' characters, show a notice. The menu only provides a view model (`ngm_menu_view`); the platform draws it. Game-independent decisions (when to give a walk order, at what pace, when to snap) live in the core (`ngm_loco`) and are unit tested.
4. **One versioned protocol.** Every packet carries the protocol version. Mismatched clients get a clear error instead of a broken game.
5. **Same world = same game build.** `game_version` in HELLO and in the server config keeps players with different patches apart.

## Crossplay – what is left to do

For a new platform (e.g. Xbox Series or PC):

1. Create `client/platforms/<platform>/`.
2. Implement `ngm_game_api` for it (template: `desktop-sim/main.c`, working example: `ps5/game_ps5.c`).
3. Menu hooks: an **Online Mode** entry, draw `ngm_menu_view`, forward buttons to `ngm_menu_input`.
4. Set `cfg.platform` to `NGM_PLATFORM_XBOX_SERIES` or `NGM_PLATFORM_PC`.
5. Done: server and protocol stay the same. Server owners decide with `allowed_platforms` whether platforms mix.

For real crossplay all platforms must run **the same game content** (same coordinates, same models). Positions are world coordinates and therefore platform independent.

## Threads on the console

- The PS5 payload runs one loop (`main.c`): network, menu state and game calls every 10 ms.
- Game functions never run on the payload's thread: they are handed to the game's script thread through a mailbox (`gta6_ped.c`), and the payload waits for the result.

## Security

- The server checks every packet: length, magic, version, token (session bound to IP:port), sequence number, finite values in the allowed range, names.
- Unauthenticated packets (QUERY/HELLO) are rate limited per IP (10/s), so the server cannot be abused as a UDP amplifier.
- The client drops packets that do not come from the connected server, and all invalid packets.
- Session tokens protect against forged senders but are no encryption. Later features (chat, accounts, economy) are planned with an encrypted session (protocol v2).

## Roadmap

1. ✅ Join, see each other (v0.1).
2. ✅ PS5 hooks for one game build; other players walk with the game's animation; delete; game restart.
3. Vehicles (see others drive, ride along), more states (jump, aim, enter/leave cars).
4. **Online Mode** menu entry in game.
5. Server scripts (Lua resources as in FiveM), chat, admin commands (kick/ban).
6. Xbox and PC ports → crossplay.
7. Encrypted sessions, accounts, server browser (master server).
