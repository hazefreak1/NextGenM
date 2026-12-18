# Network Protocol

NextGenM uses protocol version 6 over UDP on port `27450` by default. A protocol packet stays at or below 1200 bytes. A `SEALED` datagram stays at or below 1232 bytes.

Rust and C implementations must share every packet layout and state change. Protocol changes require a version bump when older implementations can no longer join safely.

## Packet classes

| Class | Examples | Behavior |
|---|---|---|
| Unreliable | STATE, SNAPSHOT, ROSTER, PING/PONG | Replaced by newer state |
| Reliable | Chat, events, manifest, leave/notice | REL/ACK, sequence and retransmission |
| Files | FETCH/CHUNK | 1 KiB chunks and missing-chunk retry |
| Encrypted | Session packets | SEALED with ChaCha20-Poly1305 |
| Cleartext | HELLO, WELCOME, REJECT, QUERY, INFO | Discovery and handshake |

## Header

Every packet begins with:

```text
N G <protocol-version> <packet-type>
```

Incorrect magic or protocol values are dropped.

## Basic types

- `u8/u16/u32/u64`: unsigned little-endian integers
- `f32`: little-endian IEEE-754 float
- `str`: 1-byte length followed by UTF-8
- `blob`: 2-byte length followed by bytes
- `sha256`: 32-byte digest

Strings must not contain control characters. Floats must be finite. Values outside protocol ranges are rejected.

## Player state

`PlayerState` contains:

- x/y/z and vx/vy/vz
- heading, pitch and roll
- sprint, jump, aim, shoot, crouch, reload and dead flags
- vehicle model, owner and seat
- weapon, health and armour
- aim pitch
- vehicle engine, lights, siren, doors and condition

`255` means health, armour or vehicle condition is unknown. Coordinates and vehicle values are checked before use.

## Packet types

| Type | Direction | Purpose |
|---|---|---|
| HELLO | C→S | Join handshake |
| WELCOME | S→C | Session token and keys |
| REJECT | S→C | Rejection reason |
| STATE | C→S | Local player state |
| SNAPSHOT | S→C | Other player states |
| ROSTER | S→C | Names, platforms and selected models |
| PING/PONG | Both | RTT and keepalive |
| BYE | C→S | Leave |
| KICK | S→C | Server removal |
| QUERY/INFO | Both | Discovery |
| FETCH/CHUNK | Both | Logo and resource files |
| REL/ACK | Both | Reliable messages |
| SEALED | Both | Encrypted session packet |

## Join flow

1. The client sends HELLO every 500 ms up to ten times.
2. HELLO is padded to 1100 bytes.
3. The server returns WELCOME or REJECT.
4. Both sides derive session keys.
5. All subsequent session packets are SEALED.
6. The server sends account challenge and file manifest.
7. The client downloads files and sends FILES_READY.
8. STATE packets begin and players enter the world.

Repeated HELLO requests receive the same WELCOME when nonce and address match. This avoids replay/UDP loss turning the client into a ghost session.

## Encryption

The session handshake uses X25519 plus HMAC-SHA256 key derivation. Session packets use ChaCha20-Poly1305 with separate client-to-server and server-to-client keys.

The server has a long-term X25519 key stored at `data_dir/server_key`. Clients remember a server's key in `known_servers.txt`.

A changed key produces a warning that may indicate:

- server migration,
- server reinstall,
- key loss,
- or a possible interception.

SEALED packets carry a session token, counter, ciphertext and 16-byte tag. Replay protection accepts counters within the recent 64-value window and rejects repeated counters.

## Server pinning

The displayed fingerprint is the first 16 bytes of SHA-256(server_public_key), shown in hexadecimal groups.

Compare the key shown by the client with the key printed in the server log before accepting a changed key.

## Reliable channel

REL uses a 16-bit sequence and wraps after 65536. ACK includes the next missing sequence and a 32-bit mask for subsequent arrivals.

- delivery is strict and in order,
- early out-of-order messages are held,
- retransmission timeout derives from RTT,
- a retry is capped at 2 seconds,
- an undelivered flow expires after 20 seconds,
- the server drops clients accumulating more than 2048 messages.

Reliable message kinds:

| Kind | Name |
|---|---|
| 0x01 | PLAYER_LEFT |
| 0x02 | CHAT |
| 0x03 | EVENT |
| 0x04 | SERVER_INFO |
| 0x05 | FILE_ENTRY |
| 0x06 | FILES_END |
| 0x07 | FILES_READY |
| 0x08 | NOTICE |
| 0x09 | AUTH_CHALLENGE |
| 0x0A | AUTH |
| 0x0B | AUTH_RESULT |

## File transfer

- file ID `0` is the server logo,
- file IDs above `0` are resource files,
- CHUNK carries at most 1024 bytes,
- the client keeps up to 256 chunks in flight,
- missing chunks are requested again,
- complete files are checked with SHA-256,
- the client cache is keyed by digest.

Session downloads are limited by `download_rate_kb`. Logo fetches without a session are limited and padded to prevent UDP amplification.

## Script values

EVENT arguments use tagged values:

| Tag | Value |
|---|---|
| 0 | nil |
| 1 | false |
| 2 | true |
| 3 | i32 |
| 4 | f64 |
| 5 | string |
| 6 | array |
| 7 | map |

Maximum nesting depth is 16.

## Reject reasons

| Value | Meaning |
|---|---|
| 1 | Server full |
| 2 | Protocol mismatch |
| 3 | Game-version mismatch |
| 4 | Platform not allowed |
| 5 | Invalid name |
| 6 | Banned |
| 7 | Not on whitelist |
