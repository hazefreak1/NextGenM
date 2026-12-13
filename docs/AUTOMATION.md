# Driving the PS5 automatically (tests without a person at the console)

Tested on 2026-12-13/14, firmware 13.60.

| What | Tool | Command |
|---|---|---|
| Start / close the game | `ngm-probe` (port 9050) | `tools/ngm_probe.py <ip> cmd "launch PPSA38500"`, `cmd kill`, `cmd app` |
| Restart after a crash | `tools/ngm_watch.py` | `python tools/ngm_watch.py <ip>` (log: `~/nextgenm-logs/watch.log`) |
| Replace the NextGenM payload | `tools/ps5_redeploy.py` | `python tools/ps5_redeploy.py <ip> nextgenm.elf` |
| Read the payload's log | FTP (port 2121) | `/data/nextgenm/client.log` |
| Use the controller | [PS5 DevLoop](https://github.com/griches/PS5_DevLoop) (port 9112, GPL-3.0, separate tool) | `tools/ps5loop.py open`, `seq right cross wait:1000`, `close` |
| Screenshot | PS5 DevLoop | `tools/ps5loop.py shot` → `captures/shot-*.jpg` |
| A second player | desktop simulator | `ngm-sim join <server> Tester --at X Y Z --radius 3` |

Setup:

1. Get the payloads from CI: `gh run download <run> -D ~/nextgenm-payloads` (artifacts `ps5-payloads`, `ps5-devloop`).
2. Replace the probe: `tools/ngm_probe.py <ip> cmd quit`, then `deploy …/ngm-probe.elf`.
3. Load DevLoop: `tools/ngm_probe.py <ip> deploy …/ps5loop.elf`. Its PC side is a clone at the same commit (`118000a`) with `.env` containing `PS5_HOST=<ip>`.

Notes:

- `ps5loop.py open` disconnects the real controller; the PS button brings it back.
- `shot` holds Create for 1.2 s and deletes the picture from the gallery afterwards. Without HDR it is a JPEG. The resize step needs ImageMagick (`magick`); without it the original is kept.
- `cmd kill` answers `ERR kill 80940017` but the game still closes; wait about 12 s before `launch`, otherwise the console shows "cannot start".
- After a launch the game continues the last save into the world by itself (about 45 s).
- When the game camera turns cinematic (idle), a short push on the right stick brings the play camera back.
