# NextGenM network protocol – version 2

Transport: **UDP**, default port **27450**. One datagram = one packet.
All integers are **little-endian**; floats are IEEE-754 `f32` little-endian.
Packets should stay below 1200 bytes (safe under any common MTU).

Reference implementations:

- Rust: `protocol/src/lib.rs` (used by the server)
- C: `client/core/src/ngm_protocol.c` (used by the clients, PS5/Xbox/PC)

CI tests both against each other. Any change to the format **must** raise `PROTOCOL_VERSION`.

## Basic types

| Type | Size | Description |
|---|---|---|
| `u8/u16/u32` | 1/2/4 | unsigned, LE |
| `f32` | 4 | IEEE-754, LE; must be finite |
| `str` | 1 + n | `u8` length, then `n` bytes UTF-8 |
| `u64` | 8 | unsigned, LE |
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
u8 'N'  u8 'G'  u8 version (=2)  u8 type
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
| 0x12 | S→C | ROSTER | `u8 count, count × (u16 player_id, u8 platform, str name)` |
| 0x13 | S→C | PLAYER_LEFT | `u16 player_id, u8 reason` |
| 0x20 | C→S | PING | `u32 session_token, u32 ping_id` |
| 0x21 | S→C | PONG | `u32 ping_id` |
| 0x30 | C→S | BYE | `u32 session_token` |
| 0x31 | S→C | KICK | `u8 reason, str message` |
| 0x40 | C→S | QUERY | `u32 nonce` |
| 0x41 | S→C | INFO | `u32 nonce, u16 players, u16 max_players, u32 game_version, u8 platform_mask, str name, str description` |

### Flow

1. **Server list:** the client sends `QUERY` to every saved server and shows `INFO` (name, players, ping). No session is needed.
2. **Join:** the client sends `HELLO` (every 500 ms, at most 10 times) until a `WELCOME` or `REJECT` with the same `client_nonce` arrives. A repeated `HELLO` from the same address with the same nonce gets the same `WELCOME` (in case the first one was lost).
3. **In game:** the client sends `STATE` with a rising `seq` (20/s recommended). The server drops `STATE` with a wrong token, a `seq` ≤ the last one, or invalid values.
   At `tick_rate` the server sends each client a `SNAPSHOT` with all **other** players (split over several packets for many players, at most 22 entries per packet).
4. **Player list:** `ROSTER` goes to everyone on each join and every 2 s (at most 16 entries per packet, several packets possible). The list is **additive**; players only disappear with `PLAYER_LEFT` or when they were in no `SNAPSHOT` for 5 s. A lost packet does no lasting harm.
5. **Keep alive:** a client without a valid packet for 10 s is removed (`PLAYER_LEFT`, reason 1). `PING`/`PONG` measure latency and serve as a sign of life.
6. **Leave:** `BYE`. The server removes the player and sends `PLAYER_LEFT` (reason 0).

### REJECT reasons

| Value | Meaning |
|---|---|
| 1 | server full |
| 2 | protocol version mismatch (the header `version` holds the server's version) |
| 3 | game version mismatch |
| 4 | platform not allowed on this server |
| 5 | invalid name |

### PLAYER_LEFT / KICK reasons

| Value | Meaning |
|---|---|
| 0 | left |
| 1 | timeout |
| 2 | removed by the server |
| 3 | server shutting down |

### Limits

- Name: 1–32 bytes UTF-8, no control characters.
- Coordinates: |x|, |y|, |z| < 100 000; speed |v| < 1 000.
- `game_version = 0` on the server means "any game version allowed".
