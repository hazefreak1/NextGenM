# Architecture

NextGenM separates server logic, portable client logic, platform adapters and deployment. Only a platform adapter knows console SDKs or game natives.

## Components

```text
Platform (PS5, Xbox or PC)
  └─ Platform adapter
       └─ client/core
            ├─ Protocol
            ├─ Reliable channel
            ├─ Encryption
            ├─ Server list
            ├─ Menus
            ├─ Locomotion
            └─ Lua sandbox
                ↓ UDP
          ngm-server
            ├─ Lobby
            ├─ State relay
            ├─ Accounts
            ├─ Lua resources
            └─ File delivery
```

## Server

The Rust server:

- validates packet structure and session state,
- manages accounts and players,
- relays and filters state,
- streams snapshots by distance,
- handles chat and script events,
- manages resource manifests and downloads,
- executes Lua resources.

Encryption is below the lobby: the lobby receives plaintext inside accepted SEALED sessions.

## Client core

`client/core` is portable C99. It provides:

- protocol encoding and decoding,
- UDP and reliable message handling,
- server list and menu state,
- locomotion decisions,
- encryption and key storage,
- file caching,
- Lua script execution,
- the `ngm_game_api` abstraction.

## Platform adapters

Every platform implements `ngm_game_api`. It must support:

- reading the local player,
- creating, moving and deleting remote characters,
- reading and creating vehicles,
- showing notifications,
- handling server events,
- setting the platform ID.

`client/platforms/desktop-sim` is the reference implementation. `client/platforms/ps5/game_ps5.c` is the PS5 implementation.

## Locomotion

The core decides whether a remote character:

- receives a direct placement,
- receives a walk target 0.25 seconds ahead,
- changes walking pace,
- snaps after excessive divergence,
- crouches or jumps with an available native state.

Platform code applies the decision.

## State streaming

The server sends snapshots at `tick_rate`, usually 30 per second. Nearby players receive more updates; farther players receive fewer or none.

SNAPSHOT entries are changed between full rounds and clients ignore older ticks. ROSTER data is additive and player leaves are delivered reliably.

## File delivery

The server announces file IDs, sizes and digests. The client requests chunks and reports readiness only after every script/data file is complete and verified.

## Central service

`ngm-central` manages:

- central accounts,
- Argon2id password hashes,
- web sessions,
- server list entries,
- Ed25519 tickets.

Game servers may instead use local accounts.

## Adding a platform

1. Add `client/platforms/<platform>/`.
2. Implement `ngm_game_api`.
3. Draw the `ngm_menu_view` with platform UI.
4. Forward UI actions to `ngm_menu_input`.
5. Set `cfg.platform` correctly.
6. Verify the platform against the interop test and real game.

Crossplay also requires compatible game coordinates and world content.
