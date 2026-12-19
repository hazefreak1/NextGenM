# NextGenM – PS5 client (payload)

Loads NextGenM as a payload on a jailbroken PS5 while GTA VI runs.

> **Unofficial – not affiliated with Rockstar Games or Take-Two Interactive.** You need your own, legally purchased copy of GTA VI. We do not encourage obtaining the game illegally and distribute no game files.

Supported game build: **PPSA38500 01.002.001**. Any other build is detected (version signature) and left alone.

## Status

| Part | Status |
|---|---|
| Network, server list, menu logic, movement logic (`client/core`) | done, tested (desktop + CI) |
| Payload start, optional direct-payload autoconnect, log file, pid file | tested on the console |
| Local player: position, facing, velocity | tested on the console |
| Other players: Jason character, walks/runs with game animation, deleted on leave | tested on the console |
| Game restart while running: found again, characters made again | tested on the console |
| Vehicles: see others drive, ride along | tested on the console |
| Server features (v2.0): teleport, vehicle for the player, character model from scripts, chat in the log, resource files in the cache, **client Lua scripts** (output in `client.log`) | written against the proven functions, **not yet tested on the console** |
| In-game overlay menu (L3 + Square), controller navigation and virtual keyboard | implemented in the payload and CI-built; not yet tested on the console |
| Native **Online Mode** entry in GTA VI's main/pause menu, on-screen notifications | still planned; the separate NextGenM launcher remains the main entry point |

## How it works

- `game_ps5.c` implements the game interface (`client/core/include/ngm_game.h`).
- `gta6_ped.c` writes into the game: a small hook in the `PLAYER_PED_ID` native handler runs our calls on the game's script thread through a mailbox. Through it the payload
  - creates characters with the game's creation queue (method from the GTA VI Web Menu, see the main README's credits),
  - calls script natives directly (`TASK_GO_STRAIGHT_TO_COORD`, `TASK_ACHIEVE_HEADING`, `SET_ENTITY_COORDS_NO_OFFSET`, ...). Every native handler is checked at run time against its native id before it is used,
  - deletes characters with the game's own entity removal.
- `client/core/src/ngm_loco.c` decides each update whether a character gets a new walk order (aimed 0.25 s ahead, pace blended from the player's speed), a turn, or a direct placement (more than 6 m off, or stuck for 2 s).
- `ngm_menu_loader.c` embeds a small position-independent UI module, allocates its image and bridge in the game heap, validates the controller callback and script-thread call site, then publishes menu snapshots to the game. The existing `ngm_menu` core handles navigation and text submission; the in-game keyboard is controller-operated.
- The overlay opens/closes with **L3 + Square**. It is not a native pause-menu item.
- Every game address is for one supported game build. Evidence for the offsets: [docs/research/PPSA38500.md](../../../docs/research/PPSA38500.md).

## Build

CI builds the payload (artifact `ps5-payloads`). Locally you need the [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk), plus host `clang-18`, `lld-18` and `readelf` to build and validate the embedded menu module (Linux):

```sh
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make
make test PS5_HOST=<ps5-ip>     # send to the payload loader (port 9021)
```

Replace a running payload: `python tools/ps5_redeploy.py <ps5-ip> nextgenm.elf` (needs ngm-probe on port 9050 and FTP on 2121).

## Files on the console

In `/data/nextgenm/`:

| File | Content |
|---|---|
| `name.txt` | player name (1–32 characters), else `PS5-Player` |
| `servers.txt` | saved servers, one address per line (managed by the menu) |
| `autoconnect.txt` | optional direct-payload mode: connect to this address at payload start; not needed when using the NextGenM launcher |
| `client.log` | the payload's log, new at each start |
| `client.pid` | the payload's process id (used by `tools/ps5_redeploy.py`) |
| `chat.txt` | put lines here (e.g. over FTP): each is sent as chat or `/command`, then the file is removed |
| `account.txt` | optional direct-payload mode: account name (line 1) and password (line 2), used when a server requires an account; the launcher handles account prompts itself |
| `accounts.txt` | remembered logins, one per server: a key derived from the password, never the password |
| `known_servers.txt` | keys of servers joined before (one per server). If a server's key changes you get a warning instead of a connection; delete its line (or press the server again in the menu) only if the server owner confirms the new key |
| `cache/` | files of modded servers and server logos, named by their SHA-256 (safe to delete) |

## Still missing

The launcher remains the primary PS5 entry point: add/select a server there, and it starts GTA VI after joining and preparing files. The L3 + Square in-game overlay and controller keyboard are now implemented in source and included in the CI-built payload, but still need testing on a real console. The overlay's Chat page can send messages; incoming chat and system notifications still go to `client.log`, not an on-screen feed. A separate native **Online Mode** item inside the game's main/pause menus and on-screen notifications are not implemented; they are not required for joining through the launcher.

Other work:

1. **Console tests** of the v2.0 features: `/tp`, `/car <key>`, `SetPlayerModel`.
2. **New game assets** (own models/textures): see [docs/SCRIPTING.md](../../../docs/SCRIPTING.md).

The desktop simulator (`client/platforms/desktop-sim`) is a complete reference implementation of the game interface.
