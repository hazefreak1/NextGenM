# PS5

The PS5 implementation consists of a native launcher app and an ELF payload. The primary supported build is GTA VI PPSA38500 01.002.001.

## Launcher

Title: `PPSA99450`.

The launcher:

- loads the bundled payload through ELF loader port `9021`,
- authenticates to a central or server account,
- lists or adds servers,
- prepares resource downloads,
- closes itself and starts GTA VI after a successful join.

Starting GTA VI normally through the home screen remains single player.

## Payload

The payload implements network, resource caching, game hooks and the platform adapter. It leaves unsupported game builds untouched.

Files under `/data/nextgenm/`:

| File | Purpose |
|---|---|
| `name.txt` | Direct-payload name |
| `servers.txt` | Saved servers |
| `autoconnect.txt` | Manual direct-payload connection |
| `client.log` | Payload log |
| `client.pid` | Payload process ID |
| `chat.txt` | Chat/command input |
| `account.txt` | Direct-payload account test |
| `accounts.txt` | Derived remembered logins |
| `known_servers.txt` | Pinned server keys |
| `cache/` | Downloaded files keyed by SHA-256 |

`autoconnect.txt` and `account.txt` are optional manual modes, not required by the launcher.

## Implemented behavior

Tested on the console:

- read local position and heading,
- render other players as characters,
- walk/run animation,
- delete remote characters,
- recover after game restart,
- vehicle synchronization and riding with others.

Written and in interop testing, but not fully console-validated for every feature:

- teleport,
- spawn vehicle,
- choose character model,
- resource file cache,
- client Lua,
- chat logging,
- additional sync fields.

## Threading

The payload loop runs network and menu work every 10 ms. Calls into GTA VI are handed to the game's script thread through a mailbox rather than executed directly on the payload thread.

Native handlers are checked at runtime against native IDs or signatures. Unsupported calls are not executed.

## Characters and vehicles

Remote characters are created through the game's creation queue. The locomotion core:

- aims ahead of the remote player,
- blends pace from speed,
- turns independently,
- snaps only after excessive divergence,
- uses available native jump/crouch states.

Remote vehicles are copies driven or steered from vehicle state. Vehicle creation can still fail occasionally.

## Build

With the PS5 payload SDK:

```bash
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make -C client/platforms/ps5
make -C client/platforms/ps5/probe
```

CI produces `ps5-payloads` and `ps5-launcher-PPSA99450`.

Redeploy an existing payload:

```bash
python tools/ps5_redeploy.py <ps5-ip> nextgenm.elf
```

This requires ngm-probe on port `9050` and FTP on port `2121`.

## Known limitations

- No native Online Mode entry inside GTA VI yet.
- No native in-game chat box or notification UI.
- Health, weapon, aiming and vehicle-light addresses remain partially unknown.
- New 3D models, textures and sounds require further asset-streaming research.
- Server logos are cached but not currently drawn by the launcher.
- Character/model support varies with game build.
