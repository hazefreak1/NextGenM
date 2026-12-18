# Troubleshooting

## Server does not start

```bash
journalctl -u nextgenm -n 100 --no-pager
sudo systemctl status nextgenm
```

Common causes:

- invalid TOML syntax,
- unknown config field,
- invalid platform/resource/account value,
- UDP port already in use,
- resource directory missing,
- data directory unwritable.

## Port unreachable

- forward UDP `27450` in your router,
- allow UDP `27450` in cloud firewalls,
- enable ufw with `sudo ufw allow 27450/udp`,
- bind to `0.0.0.0` or `::`,
- use UDP for tests, not only TCP.

## Protocol mismatch

Update server and clients/payload together. Reject reason `2` means the protocol versions do not match.

## Game-version mismatch

Reject reason `3` means `game_version` differs. Set `game_version = 0` only if the server accepts every build.

## Platform not allowed

Check:

```toml
allowed_platforms = ["ps5", "xbox", "pc"]
```

## Server-key warning

The server key changed. Check `data_dir/server_key` and the fingerprint in the server log. Only accept the new key if the server operator confirms it.

## Account login fails

For central accounts:

- verify central service reachability,
- verify `central_key`,
- verify ticket key/address configuration.

For local accounts:

- verify `accounts.json`,
- use a 3–24 character account name,
- wait out lockout.

## Downloads hang

Check:

- `max_download_mb`,
- `download_rate_kb`,
- resource paths,
- resource file sizes,
- client cache,
- interop test through a lossy proxy.

## Resource does not start

- verify `fxmanifest.lua`,
- verify resource name characters,
- check Lua syntax,
- inspect journal output,
- ensure no file path escapes the resource.

## Client script does not run

- ensure it is `client_script` or `shared_script`,
- verify all files downloaded,
- verify the script is not precompiled,
- check `/data/nextgenm/client.log`,
- confirm the payload implements the function.

## PS5 payload does not start

- verify game build,
- verify ELF loader,
- verify ngm-probe,
- verify FTP access,
- remove or redeploy stale payload state,
- ensure no second NextGenM payload starts.

## Chat or commands fail

- remove control characters,
- stay within `chat_per_10s`,
- use `/command`,
- confirm admin status,
- ensure the player is authenticated and in the world.
