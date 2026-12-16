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
            │  │  client scripts (Lua 5.4)          │            │
            │  └──────────────┬────────────────────┘            │
            └─────────────────┼─────────────────────────────────┘
                              │ UDP, protocol v6
                              │ (unreliable state + reliable messages + file chunks)
                    ┌─────────┴──────────────────┐
                    │ ngm-server (Rust)          │  ← runs on any Linux server
                    │  lobby · sync · chat       │
                    │  files (logo, resources)   │
                    │  Lua resources (modded)    │
                    └────────────────────────────┘
```

## Principles

1. **The server knows no platform details.** It manages players and relays their state. Whether a player is on PS5, Xbox or PC is just a field (`platform`), for display and the server setting `allowed_platforms`.
2. **One client core for all platforms.** `client/core` is portable C99 with no dependencies besides BSD sockets (or Winsock). It builds with the PS5 payload SDK, MSVC/MinGW (PC, Xbox GDK) and gcc/clang (Linux, CI).
3. **Everything game-specific sits behind a narrow interface** (`client/core/include/ngm_game.h`): read the local player, create/move/delete other players' characters, show a notice. The menu only provides a view model (`ngm_menu_view`); the platform draws it. Game-independent decisions (when to give a walk order, at what pace, when to snap) live in the core (`ngm_loco`) and are unit tested.
4. **One versioned protocol.** Every packet carries the protocol version. Mismatched clients get a clear error instead of a broken game.
5. **Same world = same game build.** `game_version` in HELLO and in the server config keeps players with different patches apart.
6. **Two server kinds, one program.** `mode = "standard"` (one world, nothing else) or `mode = "modded"` (Lua resources, downloads). The server list shows which one a server is; each kind has its own install script.
7. **Scripts never touch the network directly.** Each resource has its own Lua state. Natives read a copy of the world and queue actions; the lobby carries them out after the script returns (`server/src/script/`). A call longer than 2 s is stopped.

## Connection

- **State is unreliable on purpose**: STATE/SNAPSHOT are sent 30 times a second; a lost one is replaced by the next. Between full rounds (every second) the server sends only players whose state changed. Clients never go back to an older snapshot.
- **Everything that must arrive is reliable**: chat, script events, players leaving, the file list. Numbered messages, acknowledgements with a 32-bit selective mask, repeats with a timeout from the measured round trip, in-order delivery (`protocol/src/reliable.rs`, the same logic in `ngm_client.c`).
- **Files** are pulled in 1 KiB chunks, up to 256 in flight; each missing chunk is asked for again on its own once overdue. The server paces each player (`download_rate_kb`) with a queue instead of dropping. CI downloads through a proxy that loses 20 % of all packets.
- **View distance**: players close to each other get every update, those farther away every 4th, very far ones none (`stream_distance`, `near_distance`, `far_every`), so a full server does not send everyone to everyone 30 times a second.
- **Encryption layer** (`server/src/secure.rs`): between the socket and the lobby. It finishes the key exchange when the lobby answers a HELLO, decrypts and checks every incoming packet of a session (and drops plain ones), and seals everything going out. The lobby itself only sees plain packets – its tests did not change.
- **Bigger socket buffers** (server 4 MiB, client 1 MiB) and the server takes every waiting datagram before it answers, so bursts are queued, not dropped.

## PS5 entry point

The current PS5 flow starts in the separate **NextGenM** launcher app, not in
GTA VI's main menu. The launcher and the payload communicate over local IPC
(`client/core/include/ngm_ipc.h`); the shared client menu handles server
selection and login. The payload connects and prepares downloads first, then
starts GTA VI into that server. A native Online Mode menu inside the game is
still unimplemented and is not required for this flow.

## PC launcher

The PC launcher is a native Tauri desktop shell in
`client/platforms/desktop/src-tauri/`, embedding the interactive website UI
from `site/launcher.html`. It uses the central account HTTP API and server
registry; direct server entries and favorites remain local to the webview.
Tagged releases build a Windows per-user installer and signed update bundle.
Automatic updates are verified against the public key in the Tauri config and
published to the GitHub Release `latest.json`. This frontend milestone does
not probe the UDP server protocol, start GTA VI, or integrate with Vodka.
Build, release, and signing setup are documented in
[`docs/PC-LAUNCHER.md`](PC-LAUNCHER.md).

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
- Logo downloads without a session must be padded to 1100 bytes: the answer is never bigger than the request (no amplification).
- Files are checked with SHA-256 on the client; resource paths cannot leave the resource folder.
- Chat is rate limited (`chat_per_10s`); clients can only trigger script events registered with `RegisterNetEvent`.
- **Encrypted sessions** (protocol 5): X25519 key exchange in HELLO/WELCOME, then ChaCha20-Poly1305 for every packet, with per-direction keys, counters and a replay window. The server proves its identity with a long-term key that clients pin on first join (like SSH) and warn about if it changes. HELLO must be padded to 1100 bytes, so the handshake cannot be used for amplification. The same crypto is in Rust (`protocol/src/secure.rs`, RustCrypto) and C (`client/core/src/ngm_crypto.c`, small portable code for the console); both are tested against the RFC 7748/8439 vectors and against each other with fixed bytes.
- Not hidden: who plays on which server, the server's name, packet sizes and timing.

## Roadmap

1. ✅ Join, see each other (v0.1).
2. ✅ PS5 hooks for one game build; other players walk with the game's animation; delete; game restart.
3. ✅ Vehicles (see others drive, ride along).
4. ✅ Server scripts (Lua resources as in FiveM), chat, console commands, downloads, logo, standard/modded servers (v2.0).
5. ✅ PS5 launcher entry point with server list/add, login and join-before-launch. A native **Online Mode** menu inside GTA VI, in-game chat and on-screen notices remain unimplemented; more states are ✅ in the protocol, server and scripts, but on PS5 still need the game's addresses (health, weapon, aiming, vehicle lights).
6. ✅ Client Lua on every client (v2.0). Next: research into GTA VI's asset streaming for new models/textures.
7. Xbox and PC ports → crossplay.
8. ✅ Encrypted sessions, accounts, bans and the central official server list.
