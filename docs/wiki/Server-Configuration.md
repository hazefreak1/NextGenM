# Server Configuration

The server configuration is TOML. Complete examples are in `deploy/server.toml` and `deploy/server-modded.toml`.

Unknown fields are rejected. Relative paths are resolved from the configuration file's directory.

## Minimal configuration

```toml
mode = "standard"
bind = "0.0.0.0"
port = 27450
name = "My NextGenM Server"
description = "A short public description"
max_players = 32
accounts = "central"
```

## Options

| Option | Type | Default | Meaning |
|---|---|---|---|
| `mode` | string | `"standard"` | `"standard"` or `"modded"` |
| `bind` | string | `"0.0.0.0"` | UDP bind address |
| `port` | u16 | `27450` | UDP port |
| `name` | string | `"NextGenM Server"` | 1–64 bytes, no control characters |
| `description` | string | `"A NextGenM server"` | Up to 255 bytes |
| `logo` | path | `""` | PNG/JPEG, maximum 256 KiB |
| `max_players` | u16 | `32` | 1–1024 |
| `tick_rate` | u16 | `30` | 1–60 snapshots per second |
| `timeout_secs` | u64 | `10` | 2–300 seconds |
| `game_version` | u32 | `0` | Required build; `0` allows all |
| `allowed_platforms` | array | all | `"ps5"`, `"xbox"`, `"pc"` |
| `resources_dir` | path | `"resources"` | Modded resources |
| `resources` | array | `[]` | Start order; empty starts all in alphabetic order |
| `max_download_mb` | u32 | `512` | 1–4096 MiB total |
| `download_rate_kb` | u32 | `4096` | 64–1,000,000 KiB/s per player |
| `chat_per_10s` | u32 | `10` | 1–1000 chat messages per 10 seconds |
| `convars` | table | `{}` | Values exposed to Lua |
| `data_dir` | path | `""` | Accounts, bans, whitelist, KVP and key storage |
| `admins` | array | `[]` | Admin identifiers |
| `admin_password` | string | `""` | Password for `/login`; minimum 8 characters |
| `whitelist` | bool | `false` | Require whitelist membership |
| `hot_reload` | bool | `false` | Restart resources when files change |
| `accounts` | string/bool | `"central"` | `"central"`, `"local"`, `"off"` |
| `central_key` | string | official key | 64 hexadecimal Ed25519 public-key digits |
| `character_names` | bool | `true` | Require first/last names for central accounts |
| `stream_distance` | float | `1500` | `0` disables distance streaming |
| `near_distance` | float | `300` | Players within this range every tick |
| `far_every` | u32 | `4` | Snapshot interval outside near distance |

## Accounts

```toml
accounts = "central"
character_names = true
```

`accounts = "local"` or `accounts = true` stores server accounts in `accounts.json`.

`accounts = "off"` or `accounts = false` disables login. `ip:` and `name:` identifiers remain available.

## Platforms

```toml
allowed_platforms = ["ps5", "xbox", "pc"]
```

The server only accepts the declared platform values. Real crossplay also requires compatible game content and platform implementations.

## Logo

```toml
logo = "logo.png"
```

The file must be PNG or JPEG and no more than 256 KiB. A 256×256 image below 64 KiB is recommended.

## Modded resources

```toml
mode = "modded"
resources_dir = "/var/lib/nextgenm/resources"
resources = ["basic", "cars"]
hot_reload = true

[convars]
motd = "Welcome!"
start_money = 500
```

## View distance

With `near_distance = 300`, `stream_distance = 1500`, and `far_every = 4`:

- nearby players receive every snapshot,
- medium-distance players receive every fourth tick,
- distant players receive no snapshot until they become close.

Set `stream_distance = 0` to send each known player normally.

## Data storage

```toml
data_dir = "/var/lib/nextgenm"
```

If `data_dir` is empty, data is written relative to the server working directory. The systemd unit and Docker use `/var/lib/nextgenm`.
