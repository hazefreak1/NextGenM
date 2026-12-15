# PSXNET 0.5.0 beta: embedded GTA VI bridge

## Scope and method

This note records the static analysis of the second ELF embedded in `psxnet.elf` and the read-only console checks performed on GTA VI `PPSA38500` v01.002.001. Ghidra 12.2 auto-analysis and decompilation were used. The bridge Ghidra image base is `0x100000`; subtract that from a Ghidra image address to get its static ELF address. For example, image address `0x101d2e` is static address `0x1d2e`.

No PSXNET server address, TLS pin, token, or website is recorded here. Memory dumps and ELF binaries remained outside the repository.

## Embedded ELF

The outer `psxnet.elf` contains ELF64 headers at file offsets `0x0` and `0x6845c`. The second header is the bridge candidate. The outer ELF refers to it at static virtual address `0x6445c` (`0x16445c` in Ghidra's image view). The outer ELF's relevant `PT_LOAD` maps file offset `0x4000` to virtual address `0`; applying the ELF mapping formula `p_offset + (vaddr - p_vaddr)` gives file offset `0x6845c`.

The requested shortcut `vaddr - 0x4000` would give `0x6045c`, which does not contain the ELF magic. The segment mapping above matches the actual `\x7fELF` at `0x6845c`.

| Property | Result |
|---|---|
| File offset in outer ELF | `0x6845c` |
| Extracted size | `0x366c0` bytes (`222912`) |
| SHA-256 | `75982910e32c46d86bcf38b3e240309935dc160f4944de99d2de1f9c3f9fdc0c` |
| `readelf -h` | Succeeded: ELF64, little-endian, `ET_DYN`, x86-64, entry `0x1598`, section-header offset `0x36340`, 14 section headers. No error. |

The extracted file and Ghidra exports were kept in a temporary directory outside the repository.

## Part 2: console checks

Probe help was run first with `python tools/ngm_probe.py 192.168.178.32 help`. It listed the probe command set. The process and app checks use the probe's `cmd` form; an initial direct `ps`/`app` invocation without `cmd` only printed the helper usage and did not issue those remote commands. Corrected commands were `python tools/ngm_probe.py 192.168.178.32 cmd "ps"` and `... cmd "app"`.

The process list initially had no GTA VI `eboot.bin`, and `app` returned `OK ffffffff`. The user then explicitly authorized starting the game. `python tools/ngm_probe.py 192.168.178.32 cmd "launch PPSA38500"` returned `OK launched PPSA38500 (2018)`. After waiting 60 seconds, `app` returned `OK 2018` and the process list showed PID `111`, title `38500`, process `eboot.bin`. No `kill`, memory write, upload, protection change, or call command was used.

The successful console command sequence was:

```text
python tools/ngm_probe.py 192.168.178.32 help
python tools/ngm_probe.py 192.168.178.32 cmd "ps"
python tools/ngm_probe.py 192.168.178.32 cmd "app"
python tools/ngm_probe.py 192.168.178.32 cmd "launch PPSA38500"
python tools/ngm_probe.py 192.168.178.32 cmd "app"
python tools/ngm_probe.py 192.168.178.32 cmd "ps"
```

### Position comparison

The player walked forward using the virtual controller between reads. The virtual controller was released and closed after the movement check.

| Read | Address | First three little-endian floats (x, y, z) |
|---|---:|---|
| 1 | `0xb19b540` | `(-2267.3334961, -5710.4985352, 8.6392841)` |
| 2 | `0xb19b540` | `(-2272.0637207, -5708.8671875, 8.6401052)` |
| 3 | `0xb19b540` | `(-2268.0578613, -5698.3784180, 5.1828370)` |
| Comparison | `0xe0d9050` | `(-2268.5366211, -5699.6142578, 4.5428467)` |

The values at `0xb19b540` changed across walking samples. They did not equal the comparison read at `0xe0d9050` at the sampled times. **Same values: no.** The independent movement response supports that the first region contains changing position-like values; it does not establish that the two addresses are aliases.

Commands: `python tools/ngm_probe.py 192.168.178.32 hexdump 111 b19b540 32` (three samples) and `python tools/ngm_probe.py 192.168.178.32 hexdump 111 e0d9050 12` (comparison).

### Zero-region and HUD checksums

`hexdump 111 9369bc0 0x440` was saved outside the repository and checked bytewise through `0x9369fff`: all `0x440` bytes were zero. **All zero: yes.**

Command: `python tools/ngm_probe.py 192.168.178.32 hexdump 111 9369bc0 0x440`.

| Region(s), in hash order | Expected FNV-1a 32-bit | Measured | Match |
|---|---:|---:|---|
| A: `0x7238db0/0x400`, `0x72391b0/0x400`, `0x72395b0/0x3e5` (one concatenated hash) | `0x2a0e91d0` | `0x2a0e91d0` | yes |
| B: `0x723999a/0x400`, `0x7239d9a/0x18c` (one concatenated hash) | `0x70651811` | `0x70651811` | yes |
| C: `0x4fc310/0x15c` | `0x297e77bc` | `0x297e77bc` | yes |
| D: `0x474a50/0x1db` | `0x83975975` | `0x83975975` | yes |

Separate per-region fallback hashes for A and B were not needed because both combined checksums matched.

The seven successful dump commands wrote only to `C:\Users\benja\AppData\Local\Temp\codex-psxnet-research\`:

```text
python tools/ngm_probe.py 192.168.178.32 dump 111 7238db0 0x400 C:\Users\benja\AppData\Local\Temp\codex-psxnet-research\A1.bin
python tools/ngm_probe.py 192.168.178.32 dump 111 72391b0 0x400 C:\Users\benja\AppData\Local\Temp\codex-psxnet-research\A2.bin
python tools/ngm_probe.py 192.168.178.32 dump 111 72395b0 0x3e5 C:\Users\benja\AppData\Local\Temp\codex-psxnet-research\A3.bin
python tools/ngm_probe.py 192.168.178.32 dump 111 723999a 0x400 C:\Users\benja\AppData\Local\Temp\codex-psxnet-research\B1.bin
python tools/ngm_probe.py 192.168.178.32 dump 111 7239d9a 0x18c C:\Users\benja\AppData\Local\Temp\codex-psxnet-research\B2.bin
python tools/ngm_probe.py 192.168.178.32 dump 111 4fc310 0x15c C:\Users\benja\AppData\Local\Temp\codex-psxnet-research\C.bin
python tools/ngm_probe.py 192.168.178.32 dump 111 474a50 0x1db C:\Users\benja\AppData\Local\Temp\codex-psxnet-research\D.bin
```

### Console command issues

These invocation errors were corrected and did not modify console memory:

| Command or attempt | Output / result |
|---|---|
| `python tools/ngm_probe.py 192.168.178.32 ps` and `... app` | The helper printed its usage because the remote command form requires `cmd`; rerun as `cmd "ps"` and `cmd "app"`. The exact usage text was not retained. |
| `python tools/ngm_probe.py 192.168.178.32 hexdump 111 72395b0 3e5` (and corresponding lengths `18c`, `15c`, `1db`) | `ValueError: invalid literal for int() with base 0: '3e5'` (respectively the other unprefixed hex length). Rerun with `0x` prefixes. |
| `python tools/ngm_probe.py 192.168.178.32 hexdump 111 b19b540 400` (initial A-region attempts) | The length was parsed as decimal, so the first attempt used the wrong size. All HUD regions were redumped with explicit `0x` lengths before hashing; the values above are from the corrected dumps. |
| `python tools.ngm_probe.py 192.168.178.32 hexdump 111 ...` while outside the repository | `python.exe: can't open file 'C:\Users\benja\tools\ngm_probe.py': [Errno 2] No such file or directory`. Rerun from the NextGenM repository directory. |

## Bridge control block and game reads

The outer installer at static address `0x28850` places the control block at bridge image offset `0x2c000`; the magic is `0x5053584e45544765`. Since bridge Ghidra image addresses are based at `0x100000`, static bridge globals at `0x12c020`, `0x12c024`, and `0x12c028` are control-block position fields `+0x20`, `+0x24`, and `+0x28`. `local_tick` obtains the local coordinates through `entity_coords_no_offset`, whose fixed game-function target is `0x6f69ae0`, then stores the three floats in those fields (`local_tick`, static `0x1d2e`, lines 1491–1492; `entity_coords_no_offset`, static `0x9042`, line 34).

`local_tick` reads health through game-function target `0x6f5d3f0`, clamps it to a 16-bit range, and stores it at control `+0xb8` (static bridge `0x1d2e`, lines 774–783). The dead flag is read through target `0x703df50` and combined with health `< 1`, then stored at `+0xbb` (lines 787–801). The outer pose reader copies those fields into its pose output as `local_6280` and `local_627d`; see `docs/research/PSXNET-GAME-INTERFACE.md` §4.1. This resolves the older note's output-format `+0xb4` as distinct from the control block's source HP field at `+0xb8`.

The pose reader also copies control `+0x4bc0..+0x4c3f`. The bridge writes known 0x20-byte blocks at `+0x4be0` (`anim_owner_capture`), `+0x4c00` (`combat_local_publish`), and `+0x4c20` (`local_tick`). No writer to the first 0x20 bytes at `+0x4bc0` was established in the reviewed paths. The meanings of all subfields in these three blocks are not fully established.

For context, read-only console hexdumps of the fixed code targets confirmed executable-looking bytes at the sampled addresses. They verify bytes at those locations, not the semantic name of a game routine or a changing game value:

| Address | First 10 bytes |
|---:|---|
| `0x6f69ae0` | `55 48 89 e5 41 56 53 83 7f 10` |
| `0x6f5d3f0` | `55 48 89 e5 41 56 53 83 7f 10` |
| `0x703df50` | `55 48 89 e5 41 57 41 56 53 48` |
| `0x717d7e0` | `55 48 89 e5 41 57 41 56 41 55` |
| `0x6eecea0` | `55 48 89 e5 41 57 41 56 41 55` |
| `0x71a58d0` | `55 48 89 e5 41 57 41 56 41 54` |
| `0x6f5b5b0` | `55 48 89 e5 41 57 41 56 53 48` |
| `0x719f5f0` | `55 48 89 e5 41 57 41 56 41 55` |
| `0x717ebc0` | `55 48 89 e5 41 57 41 56 41 55` |
| `0x717c560` | `55 48 89 e5 53 50 83 7f 10 00` |
| `0x7183ea0` | `55 48 89 e5 41 57 41 56 41 55` |
| `0x7177e70` | `55 48 89 e5 41 57 41 56 53 48` |
| `0x7126620` | `55 48 89 e5 41 57 41 56 41 54` |
| `0x6fc89d0` | `55 48 89 e5 41 57 41 56 53 48` |
| `0x6f5e690` | `55 48 89 e5 41 57 41 56 41 55` |

Each target row above was read with `python tools/ngm_probe.py 192.168.178.32 hexdump 111 <address> 0x10`; the read-only outputs are byte prefixes, not tests of returned game values.

No health, armour, weapon, or vehicle state was deliberately changed for a before/after console value test. The table therefore uses bridge evidence or a qualified hypothesis, not `[proven: console]`, for those semantics.

## Part 4: value findings

Proof notation follows the requested forms. A `bridge` address is a static bridge ELF address; line numbers refer to the Ghidra C decompilation exported for that function. `not found` means the value's game-facing read/set semantics were not established in the reviewed bridge.

| Value | Game address or pointer chain | How it is read | How it is set | Proof |
|---|---|---|---|---|
| Weapon in hand | Fixed getter target `0x717d7e0`; clone equip target `0x717ebc0` | `local_tick` and `combat_get_weapon` query an identifier and publish it. The native's public/hash name was not recovered. | For replicated peds, `combat_equip` passes the selected weapon to target `0x717ebc0`; this is not evidence of equipping the local player. | [proven: bridge `0x1d2e` lines 1513–1516; `0x17c7f` lines 15–21; `0x17c37` lines 15–23] |
| Health | Fixed getter target `0x6f5d3f0`; control `+0xb8`; clone top-up target `0x6f5e690` | Local health is read, clamped to `0..0xffff`, and stored as a 16-bit field. | For replicated peds, `combat_clone_topup` calls `0x6f5e690` with `10000` when the getter result is below `9000`; the target's exact native name/health semantics are not proven. | [proven: bridge `0x1d2e` lines 774–783; hypothesis for clone setter: `0x176e6` lines 19–27] |
| Armour | Target `0x6f5b5b0` is called after the health read; exact meaning is unlabelled. | Its result is passed into `combat_local_update`; armour semantics are not confirmed. | Not found. | [hypothesis: bridge `0x1d2e` lines 784–785 and 1536–1537 show an additional result passed to combat state, with no verified armour label] |
| Aiming | No local-player aim flag/address established. | `combat_aim_assist` calculates a geometric endpoint for replica shots from bridge player/clone positions; it does not prove a local aiming-state read. | No local-player aim setter established; replica-shot endpoint may be adjusted by aim assist. | [hypothesis: bridge `0x17cd5` lines 28–65 and `0x17a66` lines 65–72 show geometric aim assistance in the shot path, with no identified local aiming flag] |
| Shooting | Combat-event block at control `+0x4c00`; replica-shot target `0x6fc89d0` | `combat_local_publish` writes a 0x20-byte combat record; `combat_slot_shots` consumes changed event counters and invokes `combat_replica_shot`. No separate local `is shooting` boolean was identified. | For replicated peds, `combat_replica_shot` submits a shot payload through target `0x6fc89d0`. | [proven: bridge `0x98aa` lines 181–183; `0x17a66` lines 27–45, 65–97; `0xc232` lines 154–175] |
| Reloading | Replicated-ped combat state; bit 6 at state `+0x2e` is tested by `combat_want_reload`. | The bridge checks the packed state and tracks whether reload was already applied. No local-player reload read was established. | For replicated peds, `slot_apply_state` calls game target `0x7126620` when reload becomes active. | [proven: bridge `0x17a1e` lines 12–19; `0x106f9` lines 8–12; `0x101f9` lines 64–85] |
| Dead | Target `0x703df50`; control `+0xbb` | Query result is ORed with `health < 1` and written as a byte. | Not found. | [proven: bridge `0x1d2e` lines 787–801] |
| Crouching | not found | not found | not found | not found |
| Time of day — read | not found | Bridge `net_clock_update` interpolates its own network clock globals; no game clock read was identified. | — | not found |
| Time of day — set | not found | — | No game clock setter identified in the bridge. | not found |
| Weather — read | not found | No game weather read identified in the bridge. | — | not found |
| Weather — set | not found | — | No game weather setter identified in the bridge. | not found |
| Vehicle engine state | not found | not found | not found | not found |
| Vehicle lights | not found | not found | not found | not found |
| Vehicle siren | not found | not found | not found | not found |
| Vehicle horn | not found | not found | not found | not found |
| Vehicle doors | Target `0x71a58d0` is sampled into an internal door-mask accumulator. | A rotating bitmask is updated from the target result; the game-side meaning of its return value is not console-tested. | No game setter established. | [hypothesis: bridge `0x1d2e` lines 1423–1429 accumulates the target result into `veh_door_mask_cap`] |
| Vehicle body damage/condition | Target `0x719f5f0` is sampled and a value is quantized into a byte. | The body-condition semantics are inferred from the internal `veh_body_q_cap` name and quantization; not console-tested. | No game setter established. | [hypothesis: bridge `0x1d2e` lines 1432–1453 sample and quantize a value stored as `veh_body_q_cap`] |
| Vehicle engine damage | not found | not found | not found | not found |
| HUD text drawing | No fixed game data address identified; bridge render helpers are internal. | `pause_hud_tick` invokes `psx_online_hud_push`; `text_draw` is the bridge text renderer and `psx_playerlist_hud_build` builds pause-page rows. | Draws bridge HUD/player-list text through the hook; no game text-buffer setter identified. | [proven: bridge `0x15fa` lines 56, 105–117; `0x1f1e8` line 4 (`text_draw`); `0x1f3b0` line 4 (`psx_online_hud_push`); `0x1e15c` line 4 (`psx_playerlist_hud_build`)] |
| Pause hook at `0x6ea4f90` | Outer bridge installer patches `0x6ea4f90`; bridge pause handler is `pause_hud_tick` at `0x15fa`. | On the hook path, checks pause-page state and builds player-list rows when active. | Installer redirects the game entry to the bridge pause handler; the hook is an installation patch, not a game-value setter. | [proven: bridge `0x15fa` lines 105–117; outer install `0x2a690`, lines 3–85, documented in `docs/research/PSXNET-GAME-INTERFACE.md` §2] |

The bridge does not expose a native hash/ID table in the analysed ELF. `native_result` at static bridge `0x8cd4` receives a fixed game code pointer and calls it directly (`native_result`, line 96); it is a result/argument wrapper, not a hash dispatcher. The checked bridge call sites do not dispatch through outer game call site `0x707c56a`. Thus the dispatch wrapper address is `0x8cd4`, but no native hash/ID table exists to enumerate. The fixed target pointers for the table's reads/actions are shown above, including the auxiliary weapon-management targets; other target names remain unestablished.

The bridge `net_clock_update` at `0x1968` updates bridge-owned clock interpolation state from control/network timing values. This is not evidence of a game time-of-day or weather setter. The previous interface note's network codec findings remain as recorded in `docs/research/PSXNET-GAME-INTERFACE.md` §5.

## Execution issues

| Command/attempt | Output / resolution |
|---|---|
| DevLoop `python tools/ps5loop.py ping` run from the repository directory | `python.exe: can't open file 'C:\Users\benja\nextgenm\tools\ps5loop.py': [Errno 2] No such file or directory`. Reran from `C:\Users\benja\PS5_DevLoop`. |
| First Ghidra headless launcher attempt | Exact launcher command was not retained. The incomplete local Ghidra install printed repeated `Syntaxfehler` and `Die eingegebene Zeile ist zu lang.` The missing local distribution files were restored from its installed archive; direct JDK 25 headless analysis then completed with `REPORT: Analysis succeeded.` |
| Initial direct Java attempt with JDK 21 | `UnsupportedClassVersionError` (class-file version 69; runtime supported up to 65). Reran with the bundled JDK 25. |
| Direct Java attempt with app argument `Ghidra-Headless` | `IllegalArgumentException: "Ghidra-Headless" class was not found`. Reran using the installed `ghidra.Ghidra` entry point; analysis succeeded. |

DevLoop commands run from `C:\Users\benja\PS5_DevLoop`: `python tools/ps5loop.py ping` initially reported no payload; `gh run list -R skbenni/NextGenM --branch main --workflow CI` identified run `49555478076`; `gh run download 49555478076 -R skbenni/NextGenM -n ps5-devloop -D devloop`; `python tools/ps5loop.py load devloop/ps5loop.elf`; a second `ping` returned `ok ps5loop 1 pid=120 fw=0x13600007 pad=closed`. Then `open`, `grab`, `hold --lx 128 --ly 0`, `release`, a second short `hold`/`release` movement, `close`, and `status` were used. The final controller output was `ok pad closed handle=0xffffffff`; no virtual input remained active.

The DevLoop screenshot was saved, but its optional ImageMagick conversion failed because `magick` was unavailable (`FileNotFoundError: [WinError 2] The system cannot find the file specified`). The JPEG itself was present and viewable. The virtual pad was released and closed after the movement test.
