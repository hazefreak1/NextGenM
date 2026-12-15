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

The extracted file and Ghidra exports stayed outside the repository.

## Part 2: console checks

Probe help was run first. The process and app checks used the probe's `cmd` form. An initial invocation without `cmd` only printed helper usage; the corrected checks showed no game running at first.

The process list initially had no GTA VI `eboot.bin`, and `app` returned `OK ffffffff`. The user then explicitly authorized starting the game. Launch returned `OK launched PPSA38500 (2018)`. After waiting 60 seconds, `app` returned `OK 2018` and `ps` showed PID `111`, title `38500`, process `eboot.bin`. Memory reads and dumps used read-only probe commands.

### Position comparison

The player walked forward using the virtual controller between reads. The virtual controller was released and closed after the movement check.

| Read | Address | Result |
|---|---:|---|
| Three walking samples | `0xb19b540` | Values changed while walking. |
| Comparison | `0xe0d9050` | Known player-position address; values did not match the walking samples. |

**Same values: no.** The samples at `0xb19b540` are not treated as the local player's position; no bridge position source is inferred from this comparison.

### Zero-region and HUD checksums

The read-only `0x440`-byte check from `0x9369bc0` through `0x9369fff` found all bytes zero. **All zero: yes.**

| Region(s), in hash order | Expected FNV-1a 32-bit | Measured | Match |
|---|---:|---:|---|
| A: `0x7238db0/0x400`, `0x72391b0/0x400`, `0x72395b0/0x3e5` (one concatenated hash) | `0x2a0e91d0` | `0x2a0e91d0` | yes |
| B: `0x723999a/0x400`, `0x7239d9a/0x18c` (one concatenated hash) | `0x70651811` | `0x70651811` | yes |
| C: `0x4fc310/0x15c` | `0x297e77bc` | `0x297e77bc` | yes |
| D: `0x474a50/0x1db` | `0x83975975` | `0x83975975` | yes |

Separate per-region fallback hashes for A and B were not needed because both combined checksums matched.

## Bridge control block and game reads

The outer installer at static address `0x28850` places the control block at bridge image offset `0x2c000`; the magic is `0x5053584e45544765`. Static bridge globals at `0x12c020`, `0x12c024`, and `0x12c028` correspond to control fields `+0x20`, `+0x24`, and `+0x28`; `local_tick` writes three floats there (static bridge `0x1d2e`, lines 1491–1492). The source of those local-position values was not established. The function named `entity_coords_no_offset` calls `0x6f69ae0`, which is `SET_ENTITY_COORDS_NO_OFFSET`; it supplies coordinates to a game handler and is a setter, not the local-position reader (static bridge `0x9042`, line 34). The same name/address mapping appears in `client/platforms/ps5/gta6_offsets.h`, which also records handler ID `0x53E25C7ADC65CCAE`.

`local_tick` reads health through `0x6f5d3f0` (`GET_ENTITY_HEALTH`), clamps it, and stores it at control `+0xb8` (static bridge `0x1d2e`, lines 774–783). It queries `0x6f5b5b0` (`IS_ENTITY_DEAD`) and `0x703df50` (`IS_PED_DEAD_OR_DYING`) in its dead-state logic, then stores the result at `+0xbb` (lines 784–801; names from the user's PS5 handler-ID/NativeDB check). The outer pose reader copies these fields as `local_6280` and `local_627d`; see `docs/research/PSXNET-GAME-INTERFACE.md` §4.1. The output-format HP at `+0xb4` is distinct from the control block source at `+0xb8`.

The pose reader also copies control `+0x4bc0..+0x4c3f`. The bridge writes known 0x20-byte blocks at `+0x4be0` (`anim_owner_capture`), `+0x4c00` (`combat_local_publish`), and `+0x4c20` (`local_tick`). No writer to the first 0x20 bytes at `+0x4bc0` was established in the reviewed paths. The meanings of all subfields in these three blocks are not fully established.

For context, read-only console hexdumps of the fixed code targets confirmed executable-looking bytes at the sampled addresses. They verify bytes at those locations, not the semantic name of a game routine or a changing game value:

| Address | First 10 bytes |
|---:|---|
| `0x6f69ae0` | `55 48 89 e5 41 56 53 83 7f 10` |
| `0x6f5d3f0` | `55 48 89 e5 41 56 53 83 7f 10` |
| `0x703df50` | `55 48 89 e5 41 57 41 56 53 48` |
| `0x717d7e0` | `55 48 89 e5 41 57 41 56 41 55` |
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

The listed targets were read with read-only hexdumps. These bytes verify the sampled code prefixes, not returned game values or handler identities; the native names below come from the user's separate PS5 handler-ID and NativeDB lookup.

No health, armour, weapon, or vehicle state was deliberately changed for a before/after console value test. The table therefore uses bridge evidence or a qualified hypothesis, not `[proven: console]`, for those semantics.

## Part 4: value findings

Proof notation follows the requested forms. A `bridge` address is a static bridge ELF address; line numbers refer to the Ghidra C decompilation exported for that function. `not found` means the value's game-facing read/set semantics were not established in the reviewed bridge.

| Value | Game address or pointer chain | How it is read | How it is set | Proof |
|---|---|---|---|---|
| Weapon in hand | Getter `0x717d7e0` (handler ID not identified); setter `0x717ebc0` (`SET_CURRENT_PED_WEAPON`, user-reported) | `local_tick` and `combat_get_weapon` query an identifier and publish it. | For replicated peds, `combat_equip` passes the selected weapon to `SET_CURRENT_PED_WEAPON`; no local-player setter was found. | [proven: bridge `0x1d2e` lines 1513–1516; `0x17c7f` lines 15–21; `0x17c37` lines 15–23] |
| Health | `0x6f5d3f0` (`GET_ENTITY_HEALTH`); control `+0xb8`; setter `0x6f5e690` (unidentified) | Local health is read, clamped to `0..0xffff`, and stored as a 16-bit field. | For replicated peds, `combat_clone_topup` calls `0x6f5e690` with `10000` when the getter result is below `9000`; handler name/ID was not identified. | [proven: bridge `0x1d2e` lines 774–783; hypothesis for clone setter: `0x176e6` lines 19–27] |
| Armour | not found | not found | not found | not found |
| Aiming | No local-player aim flag/address established. | `combat_aim_assist` calculates a geometric endpoint for replica shots from bridge player/clone positions; it does not prove a local aiming-state read. | No local-player aim setter established; replica-shot endpoint may be adjusted by aim assist. | [hypothesis: bridge `0x17cd5` lines 28–65 and `0x17a66` lines 65–72 show geometric aim assistance in the shot path, with no identified local aiming flag] |
| Shooting | Combat-event block at control `+0x4c00`; `0x6fc89d0` (`SHOOT_SINGLE_BULLET_BETWEEN_COORDS`, user-reported) | `combat_local_publish` writes a 0x20-byte combat record; `combat_slot_shots` consumes changed event counters and invokes `combat_replica_shot`. No separate local `is shooting` boolean was identified. | For replicated peds, `combat_replica_shot` submits a shot payload through the named handler. | [proven: bridge `0x98aa` lines 181–183; `0x17a66` lines 27–45, 65–97; `0xc232` lines 154–175] |
| Reloading | Replicated-ped combat state; bit 6 at state `+0x2e`; `0x7126620` (`TASK_RELOAD_WEAPON`, user-reported) | The bridge checks the packed state and tracks whether reload was already applied. No local-player reload read was established. | For replicated peds, `slot_apply_state` calls the task handler when reload becomes active. | [proven: bridge `0x17a1e` lines 12–19; `0x106f9` lines 8–12; `0x101f9` lines 64–85] |
| Dead | `0x6f5b5b0` (`IS_ENTITY_DEAD`) and `0x703df50` (`IS_PED_DEAD_OR_DYING`); control `+0xbb` | The two native results are combined with `health < 1` and stored as a byte. | Not found. | [proven: bridge `0x1d2e` lines 784–801; names from the user's PS5 handler-ID/NativeDB lookup] |
| Crouching | not found | not found | not found | not found |
| Time of day — read | not found | Bridge `net_clock_update` interpolates its own network clock globals; no game clock read was identified. | — | not found |
| Time of day — set | not found | — | No game clock setter identified in the bridge. | not found |
| Weather — read | not found | No game weather read identified in the bridge. | — | not found |
| Weather — set | not found | — | No game weather setter identified in the bridge. | not found |
| Vehicle engine state | not found | not found | not found | not found |
| Vehicle lights | not found | not found | not found | not found |
| Vehicle siren | not found | not found | not found | not found |
| Vehicle horn | not found | not found | not found | not found |
| Vehicle doors | `0x71a58d0` (`IS_VEHICLE_DOOR_FULLY_OPEN`, user-reported) is sampled into an internal door-mask accumulator. | A rotating bitmask is updated from the target result. | No game setter established. | [hypothesis: bridge `0x1d2e` lines 1423–1429; native name from the user's PS5 handler-ID/NativeDB lookup] |
| Vehicle body damage/condition | `0x719f5f0` (`GET_VEHICLE_BODY_HEALTH`, user-reported) | Sampled and quantized into a byte. | No game setter established. | [hypothesis: bridge `0x1d2e` lines 1432–1453; native name from the user's PS5 handler-ID/NativeDB lookup] |
| Vehicle engine damage | not found | not found | not found | not found |
| HUD text drawing | No fixed game data address identified; bridge render helpers are internal. | `pause_hud_tick` invokes `psx_online_hud_push`; `text_draw` is the bridge text renderer and `psx_playerlist_hud_build` builds pause-page rows. | Draws bridge HUD/player-list text through the hook; no game text-buffer setter identified. | [proven: bridge `0x15fa` lines 56, 105–117; `0x1f1e8` line 4 (`text_draw`); `0x1f3b0` line 4 (`psx_online_hud_push`); `0x1e15c` line 4 (`psx_playerlist_hud_build`)] |
| Pause hook at `0x6ea4f90` | Outer bridge installer patches `0x6ea4f90`; bridge pause handler is `pause_hud_tick` at `0x15fa`. | On the hook path, checks pause-page state and builds player-list rows when active. | Installer redirects the game entry to the bridge pause handler; the hook is an installation patch, not a game-value setter. | [proven: bridge `0x15fa` lines 105–117; outer install `0x2a690`, lines 3–85, documented in `docs/research/PSXNET-GAME-INTERFACE.md` §2] |

The bridge calls fixed native-handler addresses through `native_result` at static bridge `0x8cd4`, which invokes the supplied handler pointer directly (`native_result`, line 96). This wrapper is not a hash dispatcher, and the checked calls do not go through outer game call site `0x707c56a`. The user matched the handler names above by reading their IDs on the PS5 and checking NativeDB. The only numeric ID reproduced here is the existing `SET_ENTITY_COORDS_NO_OFFSET` ID `0x53E25C7ADC65CCAE` from `gta6_offsets.h`; IDs for the other user-reported names were not included in the supplied notes. Runtime handler-ID validation remains the final check before using a new handler in the payload.

The bridge `net_clock_update` at `0x1968` updates bridge-owned clock interpolation state from control/network timing values. This is not evidence of a game time-of-day or weather setter. The previous interface note's network codec findings remain as recorded in `docs/research/PSXNET-GAME-INTERFACE.md` §5.

Ghidra auto-analysis completed successfully. The virtual controller produced movement, was released, and was closed after the check.
