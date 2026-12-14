# NextGenM network protocol – version 4

Transport: **UDP**, default port **27450**. One datagram = one packet.
All integers are **little-endian**; floats are IEEE-754 `f32` little-endian.
Packets stay at or below 1200 bytes (safe under any common MTU).

Reference implementations:

- Rust: `protocol/src/lib.rs`, `value.rs`, `reliable.rs` (used by the server)
- C: `client/core/src/ngm_protocol.c`, `ngm_value.c`, the reliable channel in `ngm_client.c` (used by the clients, PS5/Xbox/PC)

CI tests both against each other (fixed byte layouts in both test suites, and an end-to-end test through a proxy that loses 20 % of all packets). Any change to the format **must** raise `PROTOCOL_VERSION`.

## Two kinds of traffic

| | used for | how |
|---|---|---|
| **unreliable** | STATE, SNAPSHOT, ROSTER, PING | sent again and again anyway; only the newest one matters |
| **reliable** | chat, script events, a player leaving, the file manifest | numbered `REL` messages, acknowledged with `ACK`, repeated until acknowledged, delivered **in order** |

Files (the server logo, files of resources) are pulled by the client in 1 KiB chunks with `FETCH`/`CHUNK`.

## Basic types

| Type | Size | Description |
|---|---|---|
| `u8/u16/u32/u64` | 1/2/4/8 | unsigned, LE |
| `f32` | 4 | IEEE-754, LE; must be finite |
| `str` | 1 + n | `u8` length, then `n` bytes UTF-8 (no NUL) |
| `blob` | 2 + n | `u16` length, then `n` bytes |
| `sha256` | 32 | SHA-256 digest |
| `PlayerState` | 48 | `f32 x, y, z, heading, vx, vy, vz`, `u8 flags`, `u64 vehicle_model`, `u16 vehicle_owner`, `i8 seat`, `f32 pitch, roll` |

`PlayerState.heading`: radians, `atan2(y, x)` of the facing direction (0 = +x, counter-clockwise).
`PlayerState.flags`: bit 0 = in a vehicle, bit 1 = sprinting, bit 2 = jumping, the rest reserved (0).

Vehicle fields (meaningful only with bit 0):

- `vehicle_model`: the game's 64-bit model key of the vehicle. A passenger (`vehicle_owner` ≠ 0) is matched by the owner; it sends the owner's model when it knows it, else 0, and receivers must not rely on it.
- `vehicle_owner`: whose vehicle it is. **0 = the sender's own vehicle**: then `x, y, z, heading, v*, pitch, roll` describe the vehicle, and receivers show a copy of it with the sender in `seat`. Any other value is the player id of the vehicle's owner: the sender rides in (its copy of) that player's vehicle, and receivers seat the sender there.
- `seat`: −1 = driver, 0 and up = passenger seats.
- `pitch`, `roll`: the vehicle's rotation in radians.

Coordinates are the game's world coordinates. Every platform has the same world, so they are the same across platforms: the basis for crossplay.

## Header (4 bytes, every packet)

```
u8 'N'  u8 'G'  u8 version (=3)  u8 type
```

Packets with the wrong magic are dropped silently.

## Platforms

| Value | Platform |
|---|---|
| 0 | unknown |
| 1 | PS5 |
| 2 | Xbox Series |
| 3 | PC |

`platform_mask` is a bit field `1 << platform`.

## Packet types

| Type | Direction | Name | Content |
|---|---|---|---|
| 0x01 | C→S | HELLO | `u8 platform, u32 game_version, u32 client_nonce, str name` |
| 0x02 | S→C | WELCOME | `u32 client_nonce, u16 player_id, u32 session_token, u16 tick_rate, u16 max_players, str server_name` |
| 0x03 | S→C | REJECT | `u32 client_nonce, u8 reason, str message` |
| 0x10 | C→S | STATE | `u32 session_token, u32 seq, PlayerState` |
| 0x11 | S→C | SNAPSHOT | `u32 server_tick, u8 count, count × (u16 player_id, PlayerState)` |
| 0x12 | S→C | ROSTER | `u8 count, count × (u16 player_id, u8 platform, u64 model, str name)` |
| 0x20 | C→S | PING | `u32 session_token, u32 ping_id` |
| 0x21 | S→C | PONG | `u32 ping_id` |
| 0x30 | C→S | BYE | `u32 session_token` |
| 0x31 | S→C | KICK | `u8 reason, str message` |
| 0x40 | C→S | QUERY | `u32 nonce` |
| 0x41 | S→C | INFO | `u32 nonce, u16 players, u16 max_players, u32 game_version, u8 platform_mask, str name, str description, u32 logo_size, sha256 logo, u16 resource_files, u32 download_size, u8 flags` |
| 0x42 | C→S | FETCH | `u32 session_token, u32 file_id, u32 offset, u8 count, padding…` |
| 0x43 | S→C | CHUNK | `u32 file_id, u32 offset, u32 total, blob data (≤ 1024)` |
| 0x50 | both | REL | `u32 session_token, u16 seq, Message` |
| 0x51 | both | ACK | `u32 session_token, u16 next, u32 mask` |

`ROSTER.model`: the character model a server script chose for the player (`SetPlayerModel`), 0 = the client's default.

`INFO.flags`: bit 0 = **modded server** (scripts, downloads). Without it the server is a **standard server**: everyone in one world, nothing to download. `logo_size` 0 = no logo.

## Reliable messages

`REL.seq` counts up by one per message (wrapping at 65536), separately in each direction and per session. The receiver

- delivers messages strictly in order and each only once,
- keeps up to 64 messages that arrive early,
- answers every `REL` with an `ACK`: `next` = the first number still missing, bit *i* of `mask` = `next + 1 + i` has arrived too.

The sender keeps at most 64 messages in flight, repeats a message after a timeout derived from the measured round trip (doubled on every repeat, at most 2 s) and gives up after 20 s (the connection is broken). A server drops a client that cannot keep up (more than 2048 queued messages).

`REL.session_token`: the session token in both directions; the client ignores messages with another token.

### Message kinds (first byte of the message)

| Kind | Direction | Name | Content |
|---|---|---|---|
| 0x01 | S→C | PLAYER_LEFT | `u16 player_id, u8 reason` |
| 0x02 | both | CHAT | `u16 from, str author, str text` (C→S: `from` = 0, `author` = "") |
| 0x03 | both | EVENT | `str name, blob args` (args: see *Script values*, ≤ 900 bytes) |
| 0x04 | S→C | SERVER_INFO | `str description, u32 logo_size, sha256 logo` |
| 0x05 | S→C | FILE_ENTRY | `u32 file_id, u32 size, sha256, u8 kind, str resource, str path` |
| 0x06 | S→C | FILES_END | `u16 count, u32 total_size` |
| 0x07 | C→S | FILES_READY | `u16 ok, u16 failed` |
| 0x08 | S→C | NOTICE | `str text` |
| 0x09 | S→C | AUTH_CHALLENGE | `u8 flags, u8[16] salt, u8[32] nonce` |
| 0x0A | C→S | AUTH | `u8 mode (0 login, 1 create), str account, u8[32] proof` |
| 0x0B | S→C | AUTH_RESULT | `u8 status, u32 account_id, str account, str message` |

`CHAT.from` (S→C): the sender's player id, 0 = the server or a script. A client's chat text that starts with `/` is a command for the server's scripts.

`FILE_ENTRY.kind`: 0 = data file, 1 = a script the client runs (shared and client scripts, in manifest order).

`EVENT` C→S reaches only script handlers of events registered with `RegisterNetEvent`. S→C events starting with `ngm:` are built into every client:

| Event | Arguments | Effect |
|---|---|---|
| `ngm:teleport` | x, y, z [, heading] | moves the local player (or the vehicle it drives) |
| `ngm:spawnVehicle` | model key as hex text | a vehicle next to the player, player at the wheel |
| `ngm:notify` | text | on-screen notice |

## Accounts

A server with accounts (`accounts = true`, the default) sends `AUTH_CHALLENGE` right after `WELCOME`. Until the player is logged in, they are not in the world: nobody sees them, they see nobody, the server ignores their `STATE`, chat, events and file requests, and drops them after 180 s.

- **Key:** `key = PBKDF2-HMAC-SHA256(password, salt ‖ lower-case account name, 20 000 rounds, 32 bytes)`; `salt` is the server's (fixed, from `accounts.json`).
- **Create** (`mode` 1): `proof = key`. The server stores the key – never a password.
- **Log in** (`mode` 0): `proof = HMAC-SHA256(key, nonce ‖ session_token as u32 LE)`. The nonce is new per session, so a recorded login is useless.
- **AUTH_RESULT status:** 0 OK (the player is in, named after the account), 1 wrong password, 2 unknown account, 3 name taken, 4 invalid name (3–24 letters, digits, `_`, `-`), 5 too many tries (5, then kicked), 6 banned, 7 not on the whitelist.
- An account logged in a second time ends the first session.
- Without encryption the one message that *creates* an account carries the key in the clear: a listener could log in as that account on this server (not learn the password). Use a password used nowhere else.

## Script values

The arguments of an `EVENT` are one array of tagged values (same in `protocol/src/value.rs` and `client/core/src/ngm_value.c`):

| Tag | Value | Body |
|---|---|---|
| 0 | nil | – |
| 1 | false | – |
| 2 | true | – |
| 3 | integer | `i32` |
| 4 | number | `f64` |
| 5 | string | `u16` length + UTF-8 |
| 6 | array | `u16` count + values |
| 7 | map | `u16` count + (key, value) pairs |

Nesting is limited to 16 levels. An empty `args` blob means no arguments.

## Files

File id 0 is the server logo (PNG or JPEG, at most 256 KiB); ids 1 and up are files of resources, announced in the manifest. `FETCH` asks for `count` (1–16) chunks of 1024 bytes from `offset`; the server answers each with a `CHUNK` (the last one shorter). The client checks the SHA-256 of every complete file and keeps it in its cache under the digest, so an unchanged file is never downloaded twice.

- **With a session** (`session_token` ≠ 0): any announced file. The server sends at most `download_rate_kb` per player and second; requests over the limit wait in a queue (up to 1024 chunks) instead of being dropped. The client keeps up to 256 chunks in flight and asks again for each missing chunk once its answer is overdue (1.5 × the measured round trip).
- **Without a session** (`session_token` = 0): only the logo, one chunk per request, and the `FETCH` must be padded to at least **1100 bytes** – the answer is never bigger than the question, so the server cannot be used as an amplifier. Rate limit: 200 per IP and second.

## Flow

1. **Server list:** the client sends `QUERY` to every saved server and shows `INFO` (name, kind, description, players, ping, downloads); if `logo_size` > 0 and the logo is not in its cache, it loads it with padded `FETCH`es.
2. **Join:** the client sends `HELLO` (every 500 ms, at most 10 times) until a `WELCOME` or `REJECT` with the same `client_nonce` arrives. A repeated `HELLO` from the same address with the same nonce gets the same `WELCOME` (in case the first one was lost).
3. **After WELCOME** the server sends, reliably: `SERVER_INFO`, then – with accounts – `AUTH_CHALLENGE` and waits for the login; then one `FILE_ENTRY` per file (none on a standard server), `FILES_END`. The client downloads what is not in its cache and answers `FILES_READY` – then scripts see the player as joined (`playerJoining`). When a resource is restarted, a new manifest (new file ids) follows.
4. **In game:** the client sends `STATE` with a rising `seq` (30/s). The server drops `STATE` with a wrong token, a `seq` ≤ the last one, or invalid values.
   At `tick_rate` (default 30) the server sends each client a `SNAPSHOT` with the **other** players whose state changed since the last one sent to that client, and every second all of them (at most 22 entries per packet, several packets possible). A client never goes back to an older `server_tick` for a player (UDP may reorder).
5. **Player list:** `ROSTER` goes to everyone on each join, on a model change and every 2 s (at most 16 entries per packet). The list is **additive**; players disappear with `PLAYER_LEFT` (reliable) or when they were in no `SNAPSHOT` for 5 s.
6. **Keep alive:** a client without a valid packet for 10 s is removed (`PLAYER_LEFT`, reason 1). `PING`/`PONG` measure latency and serve as a sign of life.
7. **Leave:** `BYE`. The server removes the player and sends `PLAYER_LEFT` (reason 0). `KICK` (sent twice) ends a session from the server side.

### REJECT reasons

| Value | Meaning |
|---|---|
| 1 | server full |
| 2 | protocol version mismatch (the header `version` holds the server's version) |
| 3 | game version mismatch |
| 4 | platform not allowed on this server |
| 5 | invalid name |
| 6 | banned (the message says why and for how long) |
| 7 | not on the whitelist |

### PLAYER_LEFT / KICK reasons

| Value | Meaning |
|---|---|
| 0 | left |
| 1 | timeout |
| 2 | removed by the server |
| 3 | server shutting down |

### Limits

- Name: 1–32 bytes UTF-8, no control characters. Chat: 1–255 bytes, no control characters, at most `chat_per_10s` (default 10) per player.
- Coordinates: |x|, |y|, |z| < 100 000; speed |v| < 1 000.
- `game_version = 0` on the server means "any game version allowed".
- Files: at most 64 MiB each, `max_download_mb` (default 512) in all.

## Changes from version 3

- Accounts: `AUTH_CHALLENGE`, `AUTH`, `AUTH_RESULT`; players are in the world only after logging in.
- REJECT reasons 6 (banned) and 7 (not on the whitelist).

## Changes from version 2

- `PLAYER_LEFT` is a reliable message instead of a packet (type 0x13 is gone).
- New: `REL`/`ACK` (chat, script events, notices, the manifest), `FETCH`/`CHUNK` (logo and resource files).
- `INFO` carries the logo, the downloads and the server kind; `ROSTER` the character model.
- Default `tick_rate` 30 (was 20), snapshots only with changed players between full rounds.
