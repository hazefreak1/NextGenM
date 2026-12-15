# psxnet 0.5.0 beta: GTA VI game interface

Scope: only game-facing facts from the delivered `psxnet.elf` and `psxnet.prx` for GTA VI `PPSA38500` v01.002.001. This note excludes service, account, and network implementation details. [proven: decompiled ELF/PRX scan; target strings `PPSA38500`]

Method: static Ghidra 12.2 decompilation with `DumpDecomp.java`. Addresses below are static PIE virtual addresses from `psxnet.elf`. In decompiled listings, Ghidra image addresses are `static + 0x100000`; convert by subtracting `0x100000`. Every claim carries `[proven: ...]` or `[hypothesis]`. Missing values are stated as “not found” instead of guessed.

## 1. Native calls, hashes, and IDs

| Item | Evidence |
|---|---|
| Game title/version used by the payload: `PPSA38500`, v01.002.001. | [proven: target strings and `docs/research/PPSA38500.md`] |
| No native hash dispatch table with call hashes/IDs was found in the decompiled ELF/PRX. | [proven: decompiled scan of `decomp_elf/00360_psx_gta6_bridge_step_name.c`, `00361_psx_gta6_bridge_format_crash_context.c`, PRX index] |
| Step name `engine_call` is index `74` in the bridge step table at `0x63EC0`; helper `psx_gta6_bridge_step_name` is at `0x27EE0`. | [proven: `decomp_elf/00360_psx_gta6_bridge_step_name.c` @ `0x27EE0`] |
| Crash-context logging formats a native state text containing `native  active=0x%x last_complete=...`; formatter `psx_gta6_bridge_format_crash_context` is at `0x27F00`. | [proven: `decomp_elf/00361_psx_gta6_bridge_format_crash_context.c:49-55` @ `0x27F00`] |
| Native patch/call site fingerprint: read `0x1f` bytes from `0x707c550`, compare against `_DAT_00161b00` and `_DAT_00161a90`, require discriminator `local_1d == 0xF938AE11` (`-0x6c7b51f`), return call site `0x707c56a`. | [proven: `decomp_elf/00367_find_native_lock_call.c:4-38` @ `0x29260`] |
| Bridge install fails with `fail call site` when `find_native_lock_call()` returns `0`, and dumps 8 bytes from `0x707c550`. | [proven: `decomp_elf/00365_psx_gta6_bridge_install.c:123-151` @ `0x28850`] |
| Bridge call patch writes a relative displacement at `local_78 + 1` computed as `(int)local_48 - (int)local_78 - 5`. | [proven: `decomp_elf/00365_psx_gta6_bridge_install.c:314-320` @ `0x28850`] |

## 2. Fingerprints, hook sites, and trampoline facts

| Function | Static address | Checks and actions |
|---|---:|---|
| `psx_gta6_bridge_install` | `0x28850` | Requires control magic `0x5053584e45544765`; validates embedded bridge ELF header `0x7f, 'E', 'L', 'F'`, class `2`; scans PT_LOAD segments (`type == 1`, stride `0x38`) for image end; rejects `end < 0x32000` and oversized images; maps image RWX (`7`); applies relocations where `r_type == 8` and advances entry by `0x18`. [proven: `decomp_elf/00365_psx_gta6_bridge_install.c` @ `0x28850`] |
| `find_native_lock_call` | `0x29260` | Fixed read address `0x707c550`, length `0x1f`; masked XOR/VPOR compare; discriminator `0xF938AE11`; returns `0x707c56a` or `0`. [proven: `decomp_elf/00367_find_native_lock_call.c:4-38` @ `0x29260`] |
| `find_tramp_cave` | `0x29A90` | Requires protection flag `4` at page `0x9369000`; first zero candidate is `0x200` bytes at `0x9369e00`; another zero candidate is checked at `0x9369c00`. [proven: `decomp_elf/00371_find_tramp_cave.c` @ `0x29A90`] |
| `install_hud_batches` | `0x2A0C0` | FNV-1a validation with initial value `0x811c9dc5` and multiplier `0x1000193` over `0x7238db0` len `0x400`, `0x72391b0` len `0x400`, `0x72395b0` len `0x3e5` (expected `0x2a0e91d0`); `0x723999a` len `0x400`, `0x7239d9a` len `0x18c` (expected `0x70651811`); `0x4fc310` len `0x15c` (expected `0x297e77bc`); `0x474a50` len `0x1db` (expected `0x83975975`). Requires byte `0xE8` at `0x7239995`; reads rel32 at `0x7239996`; writes a `0x15`-byte stub and pointer at `param_2 + 0x48`; finally writes `1` at `param_3 + 0x2c0c8`. [proven: `decomp_elf/00372_install_hud_batches.c:98,136,157,178,200-268` @ `0x2A0C0`] |
| `install_pause_hook` | `0x2A690` | Patch site `0x6ea4f90`. Reads `0xb` bytes there. Accepts an existing `E9` rel32 equal to `param_2 - 0x6ea4f15`, or existing prologue words `0x10ec8348535641e5` and `0x48535641e5894855`. Writes a `0x40`-byte stub at `param_2 + 0x80`, `0xb` bytes at `param_2 + 0xc0`, then writes `E9 rel32` at `0x6ea4f90` with `rel32 = (int)param_2 - 0x6ea4f15`. [proven: `decomp_elf/00373_install_pause_hook.c:3-85` @ `0x2A690`] |
| `install_commerce_hook` | `0x11E50` | Reads `0x13` bytes at the target and compares against a `0x13`-byte template built from locals `0xb848`, `0x100c7`, `0xc031`, and `0xc3` plus caller-derived bytes. On mismatch it writes 4 bytes at `param_3` and the full `0x13`-byte template at `param_2`. [proven: `decomp_elf/00203_install_commerce_hook.c:4-67` @ `0x11E50`] |
| `active_control` | `0x2AA60` | Control root is valid only if the first 8 bytes equal magic `0x5053584e45544765`; validity is cached for `< 0xfa` ms. [proven: `decomp_elf/00376_active_control.c:4-48` @ `0x2AA60`] |
| `world_write` | `0x2AD80` | Writes through `kernel_proc_copyin(*param_1, param_3, param_2 + *(long *)(param_1 + 2))`. [proven: `decomp_elf/00379_world_write.c` @ `0x2AD80`] |
| Safety switches | — | Bridge install skips the HUD hook if `/data/nexHEN/psxnet-safe-nohud` exists and skips the pause hook if `/data/nexHEN/psxnet-safe-nopause` exists. [proven: `decomp_elf/00365_psx_gta6_bridge_install.c:322-336` @ `0x28850`] |

## 3. Game values

| Value | How to read | How to set | Evidence |
|---|---|---|---|
| Weapon (Waffe) | Not found: no explicit held/current-weapon field or name in the decompiled pose/CNPC/game paths. | Not established. | [proven: decompiled scan of `00381_psx_gta6_bridge_read_pose.c`, `00362_psx_gta6_format_pose_sample.c`, `00219_psx_cnpc_encode.c`] |
| Health / Armour (Leben/Rüstung) | Health is found: bridge HP copies from control block short `local_6280`, falls back to `100`, and is printed at bridge struct offset `+0xb4` (`i16`). Armour is not found. | No direct write path found; `world_write` is only a generic copy-in helper. | [proven: `00381_psx_gta6_bridge_read_pose.c:49,110-163`, `00362_psx_gta6_format_pose_sample.c:18`, `00206_read_local_pose.c:42`] |
| Aiming / Shooting (Zielen/Schießen) | Not found: no explicit aim or shoot flag with semantics in the decompiled pose/CNPC paths. | Not established. | [proven: decompiled scan of `00381_psx_gta6_bridge_read_pose.c`, `00362_psx_gta6_format_pose_sample.c`, `00219_psx_cnpc_encode.c`, `00227_psx_cnpc_collect.c`] |
| Death (Tod) | Found as unnamed bridge byte `local_627d`; trace code tracks HP/dead changes with `trace_pose_last_hp` and `trace_pose_last_dead`. | Not established. | [proven: `00381_psx_gta6_bridge_read_pose.c:51,130-163`] |
| Time / Weather (Uhrzeit/Wetter) | Read from the environment state codec; TLV type `1`/`2` carry six-byte state headers, time interpolation reduces seconds-of-day modulo `0x15180` and splits with `0xe10` and `0x3c`. | Apply via `psx_gta6_env_apply`: packet magic `E6 01 06`, version byte `0`/`1`, size at `+0xa` must equal packet length, sequence at `+4` must be nonzero; TLV types `1`, `2`, `3`, `4`, and full-state `5`/`6` update the `0x1590`-byte state. | [proven: `00348_psx_gta6_env_encode.c`, `00351_psx_gta6_env_apply.c`, `00353_psx_gta6_env_interpolate_time.c`, `00354_psx_gta6_env_interpolate_weather.c`] |
| Vehicle state (Fahrzeugzustand) | Not found: no explicit engine, lights, high beam, siren, horn, door, destroyed, body-condition, or engine-condition offsets in the decompiled game paths. Step names such as `ws_brake_lights` and `ws_steer_bias` are behaviour labels, not game-memory offsets. | Not established. | [proven: decompiled scan of pose/CNPC/bridge paths; step names in `PSXNET-0.5.0-BETA-RE.md` §16.2] |
| HUD text (HUD-Text) | No explicit HUD text-buffer writes were found in the decompiled hook functions. `install_hud_batches` validates HUD-related regions by FNV-1a and repairs a call/pointer/stub, then sets a flag at `param_3 + 0x2c0c8`. Visible HUD strings include `Online: %lu/%d Players%s%s` and `PLAYERS`. | Not established as a direct text write; the hook path is fingerprint/patch based. | [proven: `00372_install_hud_batches.c`, strings in `PSXNET-0.5.0-BETA-RE.md` §8] |

## 4. Ped, pose, and compact CNPC layout

### 4.1 Bridge pose block

- `psx_gta6_bridge_read_pose` is at `0x2B0A0`. It copies `0xe4` bytes from the active control block and rejects bad magic, zero time at `+0x10`, zero validity at `+0x34`, and NaN position at `+0x20/+0x24/+0x28`. [proven: `decomp_elf/00381_psx_gta6_bridge_read_pose.c:75-113` @ `0x2B0A0`]
- Output mapping includes position `+0x20/+0x24/+0x28`, model at `+0x38`, owner at `+0x58`, frame at `+0x7c`, milliseconds at `+0x8c`, velocity-like fields at `+0x68/+0x6c/+0x70`, flags at `+0x74/+0x78/+0xa4/+0xa5/+0xa6`, HP at `+0xb4` (`i16`, printed), gating byte at `+0xba`, and dead byte at `+0xbb`. [proven: `decomp_elf/00362_psx_gta6_format_pose_sample.c` @ `0x28500`; `00381_psx_gta6_bridge_read_pose.c` @ `0x2B0A0`]
- The bridge also copies an extra `0x80` bytes from control `+0x4bc0` into output `+0x60..+0xdf` on success. [proven: `decomp_elf/00381_psx_gta6_bridge_read_pose.c:247-276` @ `0x2B0A0`]
- Fallback `read_local_pose` at `0x135E0` reads only `0x20` bytes from game address `0xb19b540`, fills position/yaw, and sets HP to `100`; it exposes no weapon, armour, aim, shoot, reload, crouch, or vehicle fields. [proven: `decomp_elf/00206_read_local_pose.c:24-44` @ `0x135E0`]

### 4.2 CNPC compact entries

- `psx_cnpc_encode` is at `0x14520` in the ELF and `0xA3E0` in the PRX. Header magic is `0x014e` (`4e 01`), packet size is `count * 0x38 + 0x10`, source stride is `0x40`, and packet entry stride is `0x38`. [proven: `decomp_elf/00219_psx_cnpc_encode.c:26-113` @ `0x14520`; `decomp_prx/00134_psx_cnpc_encode.c` @ `0xA3E0`]
- Packet header offsets: `+0x00` u16 magic `0x014e`; `+0x02` u8 count; `+0x03` u8 dirty flag; `+0x04` i32 sequence; `+0x08` i32 caller value; `+0x0c` u16 epoch. [proven: `decomp_elf/00219_psx_cnpc_encode.c:26-41`]
- Context source fields: entries base `param_1 + 0x2108`; count byte `+0x2408` (maximum `0xc`); clear flag `+0x2409`; dirty byte `+0x240a`; sequence at `+0x240c`; throttle timestamp at `+0x2410` with minimum interval `100`; epoch at `+0x2414`. [proven: `decomp_elf/00219_psx_cnpc_encode.c:26-41`; `decomp_elf/00218_psx_cnpc_set_local.c:10-27`]
- Entry-relative packet offsets: `+0x00` u32 id; `+0x04` u8 kind; `+0x05` u8 active; `+0x06/+0x07` u8 bytes; `+0x08/+0x0c/+0x10` f32 position x/y/z; `+0x14` f32; `+0x18` f32 yaw source; `+0x1c` i16 yaw; `+0x1e/+0x20` packed velocity i16 pair; `+0x22` packed i16; `+0x24/+0x28` f32 fields; `+0x2c..+0x2f` u8 fields; `+0x30/+0x32/+0x34` u16 fields. [proven: `decomp_elf/00219_psx_cnpc_encode.c:44-113`; decode in `decomp_elf/00220_psx_cnpc_receive.c`]
- Receiver validation: magic bytes `4e 01`, count `<= 0xc`, exact size `count * 0x38 + 0x10`; heading is wrapped and scaled by `10000.0`, velocity components are scaled by `100.0`. [proven: `decomp_elf/00220_psx_cnpc_receive.c`; constants in `00219_psx_cnpc_encode.c`]

## 5. Time and weather codec

- `psx_gta6_env_encode` at `0x25D50` writes header word `0x0601` at packet `+3`, rejects invalid state, and requires `param_1[0x564] != -1`. Block type `1` length `6` carries state bytes `+0..+5`; block type `2` length `6` carries `+6..+10`; changed type `3` records have length `8`; type `4` records are variable length with stride `0x67` in state arrays. Counts are read from `param_2 + 0x560` and `param_2 + 0x562`. [proven: `decomp_elf/00348_psx_gta6_env_encode.c` @ `0x25D50`]
- `psx_gta6_env_apply` at `0x266F0` validates packet header `E6 01 06`, version byte `param_2[8]` in `{0,1}`, packet length equal to `*(u16 *)(param_2 + 10)`, record count `param_2[9] != 0`, and nonzero sequence at `param_2 + 4`. TLV records start at packet `+0xc`: type `1` len `6` copies to state `+0..+5`; type `2` len `6` copies to state `+6..+0xb`; type `3` len `8` stores entries with stride `0xc`; type `4` variable records use stride `0x67`; types `5`/`6` update/remove name entries only in full-state mode. Final state is `0x1590` bytes plus sequence at `+0x1590` and initialized flag `1` at `+0x1594`. [proven: `decomp_elf/00351_psx_gta6_env_apply.c` @ `0x266F0`]
- `psx_gta6_env_interpolate_time` at `0x26EB0` takes two packed state words and a factor; it reduces time-of-day seconds modulo `0x15180`, splits hours with `0xe10` and minutes/seconds with `0x3c`, and interpolates a 16-bit field at bits `0x20..0x2f`. [proven: `decomp_elf/00353_psx_gta6_env_interpolate_time.c` @ `0x26EB0`]
- `psx_gta6_env_interpolate_weather` at `0x27010` interpolates packed weather/state fields with the same clamped factor and returns a packed weather value. [proven: `decomp_elf/00354_psx_gta6_env_interpolate_weather.c` @ `0x27010`]
- No direct write path to the game's clock or weather was found in these functions; the proven path is network codec plus local state application. [proven: decompiled scan of `00348`, `00351`, `00353`, `00354`]

## 6. Limits and open points

- No PS5 runtime validation was performed. Treat every offset and fingerprint as a candidate until it is read back on the console for GTA VI v01.002.001. [hypothesis]
- Weapon, armour, aim, shoot, reload, crouch, and explicit vehicle-state offsets were not found in the decompiled ELF/PRX game paths. [proven: decompiled scan]
- Exact raw bytes behind symbolic constants such as `_DAT_00161b00`, `_DAT_00161a90`, `_DAT_001633e0`, and `install_pause_hook_stub_code` are not expanded in the decompiled C listings. [proven: decompiled scan]
- No native hash table was found; only the `engine_call` step name and native-active crash-context text are proven. [proven: decompiled scan]
