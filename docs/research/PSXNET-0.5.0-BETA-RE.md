# psxnet 0.5.0 beta (nexHEN client) - Reverse Engineering

Analysis goal: extract the feature set of the delivered beta so that NextGenM can later rebuild similar features (routes/driving, lobby/sync, voice, hooks).

**Method / evidence**
- Static analysis of the delivered binaries (`payloads/psxnet.elf`, `plugins/psxnet.prx`) with `strings`, `readelf`, `nm` (no execution; this note originally had no decompilation). Statements are marked **[proven:string/symbol]** when directly visible from a symbol/string, otherwise **[inferred]**.
- Package documentation: `INSTALL.txt`, `install.bat/.sh`, `psxnet.conf`.
- No server or source-code side was analyzed; server protocol behavior is derived only from client strings.

## 1. Package contents / role of the components

| File | Role |
|---|---|
| `payloads/psxnet.elf` | Main payload (ELF64, FreeBSD/PS5, PIE/DYN). Contains network, identity, update, GTA6 world sync, voice, HUD, NP hooks. [proven:readelf/strings] |
| `plugins/psxnet.prx` | Global plugin (`/data/nexHEN/plugins/psxnet.prx?autoload`). Contains NP/socket hook symbols and GTA6 online/world glue (`gta6_online.c`, `gta6_world.c`, `np_hooks.c`, `np_sockets.c`, `game_plugin.c`, `inline_hook.c`). [proven:strings/symbols] |
| `psxnet.conf` | Managed service configuration (host/port/certificate verification/local port/auto-update), with exact endpoint and identity values omitted here. [proven:file] |
| `install.bat` / `install.sh` | Uploads by FTP to `/data/nexHEN/` (`payloads/`, `plugins/`, optional conf), writes autoload entries in `payloads.ini`/`plugins.ini`, and preserves an existing `psxnet.conf`. [proven:file] |

Installation/boot flow (from installer/INSTALL):
1. `psxnet.elf` to `/data/nexHEN/payloads/`, `psxnet.prx` to `/data/nexHEN/plugins/`.
2. Create `psxnet.conf` only if none exists yet (the console identity stays intact). [proven:install scripts]
3. Autoload: `psxnet.elf?autoload` in `payloads.ini`, `/data/nexHEN/plugins/psxnet.prx?autoload` under `[DEFAULT]` in `plugins.ini`.
4. Restart the PS5; the payload connects over TLS with certificate verification to the hosted service. [proven:INSTALL]

## 2. Configuration / local files

`psxnet.conf` is a managed service configuration with a local port and auto-update setting; exact endpoint and identity values are omitted from this note. A numeric host is required because the PS5 payload does not resolve host names. [proven:file]

Runtime files under `/data/nexHEN/` (from strings):
- `psxnet.conf` - stored console identity/credentials/configuration. [proven:string]
- `psxnet.voice` - voice mode: `off` or `listen` (default: proximity voice on). [proven:INSTALL/string]
- `psxnet.voice.mute` - names muted line by line. [proven:INSTALL/string]
- `psxnet-pose.txt` - pose/debug dump. [proven:string]
- `psxnet-voice-selftest` - voice self-test trigger/file. [proven:string]
- `psxnet-safe-nohud` - disables HUD/overlay (safety switch). [proven:string]
- Backup files during install: `payloads.psxnet-backup.ini`, `plugins.psxnet-backup.ini`. [proven:install scripts]

## 3. Identity, account linking, service connection

- On first boot the client creates a private console identity and stores it in `psxnet.conf` (TLS with certificate verification). [proven:INSTALL/strings]
- Error paths: connection/enrollment unavailable, enrollment limit reached, could not save console identity. [proven:INSTALL]
- Account linking is optional through the account web page; the user enters the console ID there, and the PS5 shows an eight-digit pairing code. [proven:strings]
- Relevant strings/symbols: pairing challenge fields, username fields, device identifier fields, online/account identifiers, `psxnet-private-identity`, `sceNpGetOnlineId`, `sceNpGetAccountId(A)`, `sceNpAuthGetIdToken(A)`. [proven:string/symbol]
- Hello/status messages include a typed hello with protocol version, client type, and capability flags such as `pairing_v1` and `interest_v1`; the client reports client info with protocol/build/title/version/caps (`title":"PPSA38500"`). [proven:string]
- PSN is not provided (`psxnet is a private hosted network. It does not provide access to Sony PSN.`). [proven:INSTALL]

## 4. Network / transport / update

**Transport**
- TLS to the service with certificate verification and a numeric host. [proven:config/strings]
- Local port `19050` (config). [inferred: local listener/bind for hooks/loopback; the exact purpose is not proven by a string]
- Socket APIs imported: `socket/bind/listen/accept/connect/send/recv/sendto/recvfrom`, `sceNetSendto/Recvfrom/Bind/Close`. [proven:nm/strings]
- PRX hook symbols for sockets/NP: `psx_net_sendto/recvfrom/bind`, `psx_sceNetSendto/Recvfrom/Bind/Close`, `psx_np_install_socket_hooks`, `real_sendto/recvfrom/bind`, `send_virtual`, `loopback_socket`. [proven:symbols]

**Daemon/service communication (JSON-like strings, from ELF)**
- `{"type":"update_check","id":"psxnet-update-check","client":"ps5","current_version":"%s"}`
- `{"type":"update_download","id":"psxnet-update-chunk","version":"%s","file":"%s","offset":%llu}`
- `{"type":"matchmake","id":"gta6-online-%ld","game_id":"%s"}`
- Room/lobby: `room_list/room_create/room_join/room_leave`, `room_member`, `room_closed`, `host_changed`, queue updates. [proven:strings]
- Relay: `{"type":"relay",...,"channel":N,...}` (see GTA6 channels below). [proven:strings]

**Auto-update**
- `auto_update=1` (config/strings). Download of verified client updates, chunked (`update_chunk`/`update_available`), restart/push messages: `psxnet update ready. Restart your console.`, `updated service could not restart; reboot to activate it`. [proven:strings]

## 5. NP/matchmaking hooking (Sony NP Matching2/Signaling)

PRX/ELF contain wrapper/hook symbols for `sceNpMatching2*` and `sceNpSignaling*` (install/terminate/create/join/search/leave/send room message/callbacks/signaling connection info). [proven:symbols]

Observed meaning (inferred from names):
- Matchmaking/rooms are intercepted or rebuilt through NP Matching2 APIs (`matchmake_worker`, `hook_installed`, `psx_np_install_hooks`, `run_np_hooks`). [proven:symbol names]
- `online_commerce_open/close`, `sceNpCommerceDialogTerminate` -> the commerce flow is redirected/hooked for "GTA VI Online" (`psxnet: GTA VI Online commerce action hooked`, `GTA6 Store label changed to Online`). [proven:strings]
- Socket hooks route traffic through psxnet (`psxnet: cannot bind game loopback adapter`, `loopback_socket`). According to INSTALL, non-psxnet/Sony-unrelated traffic is supposed to pass unchanged. [proven:INSTALL/string]

## 6. GTA VI (PPSA38500) game integration

Target-game indicators: `PPSA38500`, `gta6-online-%ld`, `Finding a 50-player lobby`, `Joined GTA VI lobby (%lu/50%s)`, version-mismatch message. [proven:strings]

### 6.1 Lobby/session/authority
- Lobby size 50 (user-facing strings). Queue position (`queue_count/queue_up*`). [proven:strings]
- Host/authority indicators: `You are now lobby host`, `host_id/host_changed`, `lobby_was_active`, `lobby_last_hb/_frame`, `zone_owner`, `ws_prev_is_host`, `psx_gta6_world_zone_authority`, `authority_epoch`, `cluster_centers`. [proven:strings]
- "Interest" / world tick: `interest_v1`, `psx_gta6_world_send_interval_ms`, `ws_has_pose`, snapshot-like world paths (symbol names `*_snapshot`). [proven:strings]

### 6.2 Player spawn/movement/animation (remote player replication)

Core symbols (ELF): `player_ped_create/setup/delete`, `player_set_coords`, `player_move_task`, `player_clear_tasks`, `player_aim_task`, `player_apply_state`, `player_vehicle_tick`, `player_ped_vehicle_link`, `player_corpse_delete`. [proven:symbol/string]

Observable behavior hints:
- Spawn/create path exists (`player_ped_create`, `ws_vehicle_create_request`, `world_slot_*`, `spawn_fail`, `pass_local_*`). [proven:strings]
- Position/movement application: `player_set_coords`, `entity_set_velocity`, `entity_coords_no_offset`, `pass_freeze_entity`, `world_ped_motion(.scn)`, `ws_steer_bias(_skipped_no_component)`. [proven:strings]
- Animation/tasks: `player_move_task/clear_tasks/aim_task`, `anim` fields in the compact status dump. [proven:strings]
- Native/script-hook context: `in_script_hook`, `native: active=0x%x last_completed=0x%x frame=%u`, `native_result`, `hook_calls`, `skip_pause_hook/skip_hud_hook`. [proven:strings]

### 6.3 Vehicle sync / driving cars (important for NextGenM)

This is the most visible "driving cars" area in the binary.

**State/slots**
- Per-player/slot fields: `ped seat veh_model veh_ptr x y z loco`, `pass_local_drives`, `pass_local_seat`, `pass_veh_nseats`, `pass_seat_mask`, `slot_veh_*`. [proven:strings]
- World/entity scan: `host_scan_veh_buf/ptrs`, `find_world_vehicle_for_driver`, `world_veh_occupied`, `world_ped_vehicle_link`, `veh_world_tick`, `ws_adopt_vehicle`. [proven:strings]

**Vehicle creation/assignment**
- `ws_vehicle_create_request`, `ws_vehicle_created`, `slot_veh_spawn_model/ticks/kind/id/tick`, `ws_set_ped_into_vehicle`, `veh_create_room`. [proven:strings]
- Owner/identity: `veh_owner`, `psx_veh_owner_step`, `veh_world_id_in_player_use`, `veh_local_*`, `veh_epoch`. [proven:strings]

**Steering/physics sync (inferred from field names)**
- Steering: `ws_steer_bias`, `ws_steer_bias_skipped_no_component`, `veh_steer_bias`, `veh_set_steer_bias`, `veh_steering_angle_safe`. [inferred]
- Speed/drive: `veh_prev_fwd_speed`, `local_prev_veh_speed`, `pass_car_is_sync`, `vehicle_task_target/mode`, `slot_vehicle_tick`. [inferred]
- Position/rotation/interpolation: `entity_set_rotation/get_rotation/get_quaternion`, `entity_set_angular_velocity`, `veh_prev_pos*`, `world_slot_reset_interp`, `veh_tp_seq`. [inferred]
- State/components: `veh_door_mask_cap`, `veh_body_q_cap`, `veh_component_ptr/missing_skipped`, `vehicle_component_missing_skipped`, `veh_class_*`. [inferred]

**Compact network/debug snapshot (very informative)**
The string shows the transferred/logged vehicle/player state format (field order, not byte format):
`ms frame owner model hp dead loco blend flags ext weapon aim pos vel veh id seat steer anim ... tasks ...`
It explicitly contains `veh`, `seat`, `steer`, `anim`, `weapon`, `aim`, `pos`, `vel`, `hp/dead`. [proven:string]

**Implication note for NextGenM (driving cars)**
- Do not just copy position: vehicle owner, seat, steering/bias, velocity/rotation, anim/tasks, and component existence must be handled separately. [inferred from symbols]
- There is an "adopt/create/set-into-vehicle" path instead of only "teleport to coordinate". [inferred]
- "Find driver world vehicle" and occupied/protected vehicle checks suggest conflict avoidance with the local world/streaming. [inferred]

### 6.4 Combat/weapon/health sync

Symbols/strings: `combat_local_update/publish`, `combat_slot_tick`, `combat_apply_weapon`, `combat_get_weapon/equip`, `combat_aim_step/assist`, `combat_muzzle`, `combat_replica_shot`, `combat_stat_*`, `cnpc_fill_ped_combat`, `weapon`, `hp`, `dead`, `aim`. [proven:strings]

Interpretation (inferred): local combat is published; remote hits/replica shots are applied; weapon/aim/reload state is synchronized. Exact hit authority (host/local/hybrid) is not provable from strings alone, but host/authority fields exist in parallel.

### 6.5 Entities/world slots

- `world slots (...) kind net model ptr x y z` / `player slots (...)` debug layouts. [proven:string]
- `entity_*` helpers: coords/velocity/rotation/quaternion/angular velocity/mission/alive/delete/status/place/pending_delete. [proven:strings]
- `world_aoi_centers`, `pass_freeze_entity`, `world_last_tick/world_slot_tick` suggest AOI/slot-based streaming/update. [inferred]

## 7. Voice chat (proximity)

- Default on: "Proximity voice chat is on by default. Your mic only opens when you talk near other players". [proven:INSTALL/string]
- Control: `/data/nexHEN/psxnet.voice` (`off`/`listen`), mute file `psxnet.voice.mute`. [proven:INSTALL/strings]
- Audio imports: `sceAudioIn*`, `sceAudioOut*`, `libSceAudioIn/Out/System/AudioIn/Out*.sprx`, `sceVoice*`-related library. [proven:nm/strings]
- Status/debug: `VOICE: %s`, `MIC LIVE`, voice counters in the nb line (`voice=%u/%u`), self-test file. [proven:strings]

## 8. HUD / UI / user feedback

- In-game/overlay hints through `sceKernelSendNotificationRequest` (imported) and many `psxnet:` status strings. [proven:nm/strings]
- Playerlist/HUD symbols: `gta6_playerlist_hud.c`, `psx_playerlist_hud_build`, `psx_online_hud_*`, `hud_font/alloc/shape`. [proven:symbols]
- Visible texts: `Online: %lu/%d Players%s%s`, `PLAYERS`, queue/lobby/host/link messages, update hints. [proven:strings]
- Safety: `psxnet-safe-nohud` and `skip_hud_hook`. [proven:strings]

## 9. Security / limits / operational notes

- TLS with certificate verification plus a numeric host address (no DNS in the payload). [proven:config/INSTALL]
- Console identity is local in `psxnet.conf`; it should stay private. [proven:INSTALL]
- No PSN access function; private hosted network. [proven:INSTALL]
- Beta notes: PSN coverage incomplete, no retail game certification, global PRX for title processes, ShellUI/Sony services not covered. [proven:INSTALL]
- Unrelated socket traffic is supposed to pass unchanged. [proven:INSTALL]

## 10. Concrete takeaways for NextGenM

Directly usable design ideas (do not copy code, rebuild the behavior):

1. **Vehicle replication as an owner+seat+state model**: synchronize owner entity, passenger seating, vehicle id/model/seat/steer/velocity/rotation separately; "adopt existing world vehicle" before spawn. (Source: psxnet vehicle/world symbols)
2. **Script/game-thread marshalling**: run game natives only on the game thread; payload/network thread only carries commands/state. (NextGenM already has a mailbox; psxnet shows a similar split through hook/native/task strings.)
3. **Slot/AOI-based world sync**: world/player slots + AOI centers + tick/heartbeat + authority/zone owner.
4. **Robust lobby states**: queue, join/leave/closed, host changed, reconnect/update checks, clear user notices.
5. **Local debug artifacts**: pose dump / safe-nohud / voice selftest toggles as files for a console without UI.
6. **Auto-update + config migration**: keep config, backup ini, auto-update, chunked download.

## 11. Open points / status after deep RE

- [resolved] Relays are Base64-wrapped binary payloads; the channels are largely assigned (see 14.3).
- [resolved] `local_port` is a local loopback adapter of the payload, not the remote server port.
- [resolved] The vehicle path contains explicit `ws_adopt_vehicle` and `ws_vehicle_create_request` steps with ownership/slot tracking.
- [partial] CNPC and voice payload headers are reconstructed; event/interaction/environment codecs are proven only through their symbols/strings.
- [open] Exact C structs of `w`, `sync_state`, `crash_dbg` and the half-disassembly features of PS5 natives need a decompiler with a FreeBSD-x64/PS5 profile.
- [open] Server behavior (relay fan-out, authority decisions) remains `[inferred]` without server code.
- [open] NextGenM and psxnet hook the same title `PPSA38500`; parallel in-process hooks/trampolines could overwrite each other.

## 12. Deep binary analysis: methodology and artifacts

- Static, without execution: `readelf -h/-S/-s/-r`, `nm -C`, `strings -a -t x`, `objdump -d -M intel`, plus Python/Capstone for address xrefs and callgraphs.
- Addresses below are PIE virtual addresses from `psxnet.elf`; for loaded segments `file_offset = vaddr - 0x4000`.
- Reproducible extra artifacts (not part of the repo): `elf_info.txt`, `prx_info.txt`, `elf_funcs.txt`, `prx_funcs.txt`, `elf_objects.txt`, `elf_strings_addr.txt`, `elf_string_xrefs.txt`, `elf_callgraph.txt`, `elf_relocs.txt`, `elf_dis_full.txt` and targeted `dis_*.txt` excerpts.
- Counts: ELF `.symtab` 1550 entries, 1006 defined FUNC symbols, 313 OBJECT symbols; PRX `.symtab` 533 entries, 420 defined FUNC symbols. All `psx*` functions occur in both files. [proven:symbols]
- ELF sections: `.text @0x0` (off `0x4000`, size `0x51414`), `.rodata @0x5d840` (off `0x61840`, size `0x4074b`), `.data @0xa8000`, `.bss @0xa90c0` (size `0x32fefc`). PRX `.text @0x0` (off `0x4000`, size `0x15434`), `.rodata @0x1c060`. [proven:readelf]

### 12.1 Large/leading functions (ELF)

| Function | Address | Size | Role |
|---|---:|---:|---|
| `psxnet_gta6_payload_run` | `0xDCF0` | `15684` | main loop/orchestration |
| `psxnet_agent_run` | `0xC760` | `5513` | local TCP agent + TLS upstream |
| `pump_session_socket` | `0x123B0` | `4652` | session JSON, events, voice, world |
| `psx_gta6_world_build_entity_line` | `0x1A530` | `4546` | build entity/vehicle relay |
| `psx_gta6_bridge_sync_slots` | `0x2BA10` | `4031` | synchronize game/world slots |
| `psx_gta6_world_on_event` | `0x17320` | `3954` | relay event dispatch |
| `psx_gta6_voice_jitter_pop` | `0x20910` | `3768` | voice jitter buffer |
| `voice_sync` | `0x22BB0` | `3175` | voice sync/speaker setup |
| `handle_relay_locked` | `0x18300` | `2784` | central relay handler |
| `build_tick_locked` | `0x199D0` | `2622` | build pose/vehicle tick |
| `psxnet_transport_connect` | `0x2E0D0` | `2759` | TLS handshake |
| `psx_gta6_voice_mix` | `0x217D0` | `2251` | spatial voice mixing |
| `psx_gta6_env_encode` | `0x25D50` | `2006` | environment snapshot |
| `psx_np_udp_send` | `0x31A90` | `2636` | NP UDP/signaling relay |
| `psx_np_check_callback` | `0x30B30` | `2835` | NP callback pump |

### 12.2 Central globals (ELF, selection)

`w @0x18AEC8` (75088) is the large world/sync context; `sync_state @0xA8088` (4124); `config @0xA9A10` (536); `psx_hooks @0x1A34F0` (13312); `interact_ctx @0xB4418` (20728); `crash_dbg @0x1747F0` (16976); `env_receiver @0x17AA58` (5528); `spk_fifo @0x17DA70` (4864); `voice_mutes @0x174310` (1025); `psx_gta6_bridge_read_crash_context.snap @0x19D4C8` (24576); `net_fast_tick.members @0x183800` (30400); `net_fast_tick.lines @0x17F7F0` (16384). [proven:symbols]

## 13. Session, agent, and network loop

### 13.1 Loopback architecture

- `psxnet_agent_run` binds `0x100007f` (= `127.0.0.1`) on port `config+0x100` (`local_port`), `listen`, `accept`; client slots are `0x10018` bytes each (four slots visible). [proven:disassembly]
- `open_session_socket` creates `AF_INET/SOCK_STREAM`, sets `sin_addr=0x100007f`, port from `ctx+0x100` via `movbe WORD PTR`, `connect`, then non-blocking via `fcntl`. The game therefore connects locally to the agent, not directly to the remote server. [proven:disassembly]
- `close_session_socket` sends `{"type":"room_leave","id":"gta6-exit","room_id":"%s"}` and cleans up the session. [proven:disassembly/string]
- The agent uses `psxnet_transport_init/connect/send/recv/close` with BearSSL and the configured certificate verification. [proven:symbols/callgraph]
- Hello/status responses include `welcome`, pairing challenge, username set, server update, admin notice, `pong`, adapter ready, connected text, and a console-link prompt. Exact identity/account values are omitted here. [proven:strings]
- Error/state responses: `restart_required`, `offline` (`psxnet is reconnecting`), `upstream_lost`, `disconnected`, `psxnet: cannot bind loopback adapter`, `psxnet: server disconnected; retrying`. [proven:strings]
- The managed configuration format stores identity/account fields plus host/port/local port/auto-update; exact endpoint and identity values are omitted from this note. [proven:string]

### 13.2 `pump_session_socket`

- Reads line-oriented JSON via `poll`/`recv`; parses with `psx_json_value`, `psx_json_string`, `psx_json_u64`, `psx_base64_decode`. [proven:callgraph/disassembly]
- Calls among others `psx_gta6_world_on_event`, `psx_gta6_world_on_room_joined`, `psx_gta6_world_admin_destination`, `psx_gta6_world_leave`, `psx_gta6_world_member_handle`, `psx_gta6_env_apply`, `psx_gta6_event_decode`, `psx_gta6_event_guard_accept`, `psx_gta6_interact_init/receive_relay`, `psx_gta6_bridge_push_event`, `psx_gta6_bridge_status`, `psx_gta6_bridge_teleport`, `voice_receive`, `voice_parse_setting`, `voice_set_relay_multi`. [proven:callgraph]
- Important JSON keys: `type`, `error`, `code`, `channel`, `data`, `room_id`, `from`, `to`, `account`, `joined`, `host_id`, `handle`, `local`, `position`, `queue_count`, `relay_multi`, `limits`, `console_id`. [proven:strings]
- Link reminders run through `next_link_reminder` + `psxnet_agent_link_prompt`; the pairing window reports `psxnet: WARNING plaintext development transport`. [proven:strings/symbol]

## 14. GTA VI world, vehicle, and combat logic

### 14.1 Main loop (`psxnet_gta6_payload_run`)

Order of the relevant steps from callgraph + strings:

1. `psx_gta6_bridge_install` / `psx_gta6_bridge_status`; messages `bridge_install`, `bridge_ready`, `attach`, `fingerprints`, `psxnet: Starting up, retrying...`, `psxnet: Startup failed (%s). Restart GTA VI.`. [proven:strings/callgraph]
2. Dynamic loading and patching: `dlopen`/`dlsym` on `libSceNpAuth.sprx`, `libSceNpCommerce.sprx`, `libSceUserService.sprx`, `libSceAudioIn/Out.sprx`; `install_commerce_hook`, `patch_jmp`, `patch_stub`; safety flags `psxnet-safe-nomenu`, `psxnet-safe-nonp`. [proven:strings/callgraph]
3. Open session (`open_session_socket`), `psx_gta6_world_set_local_pose/entities/combat`, `psx_gta6_bridge_sync_roster/slots/world/world_update`, `psx_gta6_bridge_clock_tick`. [proven:callgraph]
4. Network ticks: `psx_netbudget_take/force`, `psx_netbudget_pose_cap_hz`, `psx_gta6_world_send_interval_ms`, `send_lines_nb`, `b64_encode`. [proven:callgraph/symbol]
5. Bridge reads: `psx_gta6_bridge_read_pose/entities/combat`, `read_local_pose`, `store_probe_table`, `crash_dbg_sample/note/write`. [proven:callgraph]
6. Events/interaction/voice/environment: `psx_gta6_event_build_relay_json`, `psx_gta6_interact_pop/set_local_position/set_peer_position/tick`, `voice_tick/sync`, `voice_mic_wanted/output_wanted/parse_setting/set_mutes/set_relay_multi`, `pump_session_socket`. [proven:callgraph]

Status strings in the loop: `psxnet: Still starting up, try Online again in a few seconds.`, `psxnet: Online could not start (%s). Restart GTA VI.`, `psxnet: Account linked. Joining GTA VI Online...`, `psxnet: In GTA VI lobby (%lu/50%s)`, `psxnet: Interaction (%u) from %.32s`, `psxnet: Proximity voice ON (mic only near players)...`, `psxnet: Proximity voice is listen-only`, `Online: %lu/%d Players%s%s`. [proven:strings]

### 14.2 World/authority state

- `psx_gta6_world_on_event` parses `type`, `room_id`, `from`, `channel`, `data`, `account`, `joined`, `host_id`, `handle`; dispatch through `handle_relay_locked`, `find_member_locked`, `upsert_member_locked`, `refresh_host_flags_locked`. [proven:disassembly/callgraph]
- Receive paths: `rx_pose_v5_locked`, `unpack_pose`, `unpack_entity32`, `unpack_entity_v3_desc`, `apply_entity_v3_delta`, `entity_sane`, `pose_sane`, `refresh_zone_leader_locked`. [proven:symbols/disassembly]
- Authority/zone: `psx_gta6_world_zone_authority`, `psx_gta6_world_rx_generation`, `psx_gta6_world_cluster_centers`, `psx_gta6_world_combat_resolve`, `psx_gta6_bridge_set_host/set_lobby/sync_world_owner`. [proven:symbols]
- `gta6_region_labels @0x63440` contains 17 regions: `KELLY COUNTY`, `LEONARD COUNTY`, `LUMMOX COUNTY`, `MARIANA COUNTY`, `GRASSRIVERS`, `VICE CITY AIRPORT`, `VICE CITY`, `WATSON BAY`, `CRUDE ISLANDS`, `FEATHERSTONE ISLANDS`, `FRAMPTON ISLANDS`, `SAINT ATTAWAY ISLANDS`, `ZEPHYR ISLANDS`, `BAYSIDE`, `PEACOCK BAY`, `PORT VICE CITY`, `RIALTO ISLANDS`. It is followed by 76 `int16` coordinate pairs (x/y, step 4 bytes), which `psx_gta6_bridge_sync_roster` evaluates by squared distance to the nearest region/zone. [proven:disassembly/data]

### 14.3 Relay channels (deep-RE status)

| Channel | Producer | Contents |
|---:|---|---|
| `0` | `psx_np_udp_send` | NP/UDP/signaling relay, `id":"np-%u"` |
| `1` | `psx_np_udp_send` | NP relay with `to` field, `id":"np-%u"` |
| `2` | `build_tick_locked` | pose/queue, `id":"gta6-p-%u"` / `gta6-q-%u` |
| `3` | `build_tick_locked`, `psx_gta6_world_build_entity_line`, `psx_gta6_world_build_combat_line` | vehicle/spatial entity and combat lines (`gta6-w-`, `gta6-b-`, `gta6-es-`, `gta6-eb-`, `gta6-n-`) |
| `4` | `voice_tick`, `append_frame`, `voice_receive` | voice, `id":"gta6-v-%u"` |
| `5` | interaction path | direct interaction with `to`, `id":"gta6-i-%u-%u-%u"` |
| dynamic | `psx_gta6_event_build_relay_json` | events `gta6-ev-%u`, with/without `to` |

All `data` fields are Base64. Combat/entity ticks additionally use the CNPC binary codec (15.1). Voice uses its own 10-byte header format (15.2). [proven:strings/disassembly]

### 14.4 Vehicles and combat

- Step names show an explicit state machine: `ws_adopt_vehicle`, `ws_vehicle_create_request`, `ws_vehicle_created`, `ws_set_ped_into_vehicle`, `ws_steer_bias`, `ws_brake_lights`, `ws_task_go_straight`, `player_vehicle_tick/spawn`, `ambient_ped_vehicle_query`, `host_scan`, `local_sample`, `adopt_rejected`, `vehicle_component_missing_skipped`, `frame_budget_skip`. [proven:data table/disassembly]
- Slot structure (from crash/sync dumps): `idx want state kind net model ptr x y z`, player slots `idx want state ped seat veh_model veh_ptr x y z loco`; ownership through `veh_owner`, `veh_epoch`, `psx_veh_owner_step`. [proven:strings]
- Combat: `psx_gta6_world_build_combat_line` calls `psx_cnpc_encode` + `psx_base64_encode`, sets channel `3`, uses `psx_cnpc_encode(..., 0x2000)` with max `0x23fd`; receive through `psx_gta6_world_combat_snapshot/resolve`, `combat_apply_weapon`, `combat_replica_shot`. [proven:disassembly/symbols]

## 15. Binary payload formats

### 15.1 CNPC encode (pose/vehicle/combat)

`psx_cnpc_encode` builds a header plus `count` entries of `0x38` bytes each; the receiver `psx_cnpc_receive` validates the magic bytes `4e 01` (LE `0x014e`) and `count <= 12`. [proven:disassembly]

Header (offsets relative to payload start):

| Offset | Type | Meaning |
|---:|---|---|
| `0x00` | u16 | `0x014e` magic/version |
| `0x02` | u8 | number of entries |
| `0x03` | u8 | flags (from ctx+`0x240a`) |
| `0x04` | u32 | incrementing counter (ctx+`0x240c`) |
| `0x08` | u32 | caller-provided value (e.g. time/sequence) |
| `0x0c` | u16 | extra field (ctx+`0x2414`) |
| `0x44` | ... | entries begin here in the documented layout |

Entry (`0x38` bytes, source stride in context `0x40`):

| Offset | Type | Meaning |
|---:|---|---|
| `0x00` | u32 | entity/slot ID |
| `0x04` | u8[4] | flags/status (model/hp/loco-like) |
| `0x08`, `0x0c` | u32/u32 | state fields |
| `0x10`, `0x14`, `0x18` | f32 | position x/y/z |
| `0x1c` | i16 | heading, wrapped to `[-pi,pi]` and quantized with `10000` |
| `0x1e`, `0x22` | i16,i16,i16 | velocity x/y/z quantized with `100` |
| `0x24`, `0x28` | u32,u32 | additional state fields |
| `0x2c` | u8[4] | flags/anim/compression |
| `0x30`, `0x32`, `0x34` | u16,u16,u16 | tasks/blend/animation |
| `0x36` | ... | rest of the 0x38 block |

Constants: `fmodf` wrap with `2*pi`, `pi`, `-2*pi`; heading scale `10000.0`, velocity scale `100.0`. [proven:rodata constants/disassembly]

### 15.2 Voice packet (channel 4)

`psx_gta6_voice_packet_write/read` use a 10-byte header:

| Offset | Type | Meaning |
|---:|---|---|
| `0` | u8 | version, must be `1` |
| `1` | u8 | speaker/channel index (read accepts <2) |
| `2` | u16 | sequence/time |
| `4` | u8 | flags/mode, <`0x10` |
| `5` | u8 | codec: `0`=PCM16, `1`=ADPCM |
| `6` | u8 | sample-rate index, allowed `{8,16,24,32,48}` |
| `7` | u8 | frame-ms index, allowed `{10,20,40}` |
| `8` | u16 | sample count |
| `10` | ... | audio payload |

Sample count: PCM16 = `2*rate*frame_ms`; ADPCM = `rate*frame_ms/2 + 4`; max `0x780` samples. `psx_gta6_voice_adpcm_size` returns `samples/2+4`. The relay wrapper Base64-encodes this block. [proven:disassembly/constants]

Further voice components: `psx_gta6_voice_adpcm_encode/decode`, `jitter_push/pop`, `psx_gta6_voice_rms`, `vad_init/process`, `spatial_gain`, `listener_heading`, `mix`, `upsample`, `ps5_step`. [proven:symbols]

## 16. Bridge install, hooks, crash/debug tables

### 16.1 Bridge/hook install

`psx_gta6_bridge_install` calls `connect_debugger`, `dbg_alloc/dbg_free`, `find_native_lock_call`, `find_tramp_cave`, `inproc_alloc`, `install_hud_batches`, `install_pause_hook`, `kernel_get_vmem_protection`, `kernel_mprotect`, `kernel_proc_copyin/copyout`, `mdbg_copyout`, `psx_gta6_proc_read`. [proven:callgraph]
Error/switch strings: `fail_read_saved`, `fail_elf_hdr`, `fail_image_size`, `fail_elf_end`, `fail_call_site`, `dbg_alloc_bogus`, `fail_protect_image`, `fail_alloc_image`, `tramp_cave`, `fail_write_image`, `fail_write_tramp`, `fail_tramp_cave`, `fail_reprotect`, `fail_patch_call`, `fail_not_exec`, `skip_hud_hook`, `skip_pause_hook`. [proven:strings]
Safety/debug files: `/data/nexHEN/psxnet-safe-nohud`, `psxnet-safe-nopause`, `psxnet-safe-nomenu`, `psxnet-safe-nonp`, `psxnet-trace.once`, `psxnet-pose.txt`, `psxnet-voice-selftest`, `psxnet.voice.mute`. [proven:strings]

### 16.2 Step-name table

`psx_gta6_bridge_step_name @0x27EE0` uses a table at `0x63EC0` with 76 entries (i32 offsets relative to the table); unoccupied indexes return `?`. [proven:disassembly/data]

```text
0  ws_resolve                    1  ws_set_coords
2  ws_set_velocity               3  ws_set_angular_velocity
4  ws_steer_bias                 5  ws_steer_bias_skipped_no_component
6  ws_brake_lights               7  ws_set_ped_into_vehicle
8  ws_task_go_straight           9  ws_ped_move_blend
10 ws_clear_ped_tasks           11 ws_delete
12 ws_release_without_delete    13 ws_adopt_vehicle
14 ws_vehicle_create_request    15 ws_vehicle_created
16 ws_ped_create                17 ws_ped_setup
18 ws_request_model             19 ws_missing
20 ws_pointer_changed           21 ws_wrong_type
22 ws_pending_delete            23 ws_valid
24 ws_release_ai                25 ws_scenario
31 player_ped_create            32 player_ped_setup
33 player_ped_delete            34 player_set_coords
35 player_move_task             36 player_aim_task
37 player_clear_tasks           38 player_vehicle_tick
39 player_vehicle_spawn         40 player_apply_state
41 player_corpse_delete         63 ambient_delete
64 ambient_ped_vehicle_query    65 host_scan
66 local_sample                 67 busy_token_force_cleared
68 stale_handle_skipped         69 pending_delete_skipped
70 vehicle_component_missing_skipped  71 delete_refused
72 frame_budget_skip           73 nametag_project
74 engine_call                  75 adopt_rejected
```

### 16.3 Stability/crash context

`psx_gta6_bridge_format_crash_context` works on a 24576-byte snapshot (`psx_gta6_bridge_read_crash_context.snap`):

- `+0x1c/+0x58/+0x64/+0xbc`: status numbers; `+0x20..0x2c`: local x/y/z as f32.
- `+0x34a0`: number of step entries (max 32); `+0x34b0`: ring 32 * `0x20` bytes with frame, slot, step ID, state/kind, pointers/model, and distance.
- `+0x4ec0`: 32 u32 counters; name table `psx_stability_format.names.rel @0x63350`.

Counters (index -> name): `0 ver`, `1 frames`, `2 natives`, `3 max_calls`, `4 max_cost`, `5 budget_skips`, `6 stale`, `7 pending`, `8 wrong_type`, `9 replaced`, `10 deletes`, `11 released`, `12 refused`, `13 del_fallback`, `14 busy_orphan`, `15 busy_stuck`, `16 spawn_fail`, `17 model_req`, `18 model_rel`, `19 comp_skip`, `20 amb_del`, `21 adopt_reject`, `22 err_step`, `23 err_frame`, `24 reentry`, `25 slow_frames`, `26 start_frame`, `27 veh_gate`, `28 veh_mgr_max`, `29 r29`, `30 r30`, `31 r31`. [proven:data/disassembly]

## 17. Prioritized NextGenM implementation

1. **Separate transport/adapter:** local loopback agent with `local_port`, JSON line protocol, TLS upstream; game/mod talks only locally. This psxnet design transfers directly.
2. **Adopt channel plan:** 0/1 NP, 2 pose, 3 entity/vehicle/combat, 4 voice, 5 interaction, dynamic events; Base64 + binary codec instead of large JSON structures.
3. **Rebuild a CNPC-like compact codec:** header + 0x38 entries, quantized heading/velocity, ownership/slot ID; do not send only position.
4. **Vehicle ownership:** `adopt` before `create`, separate owner+seat+steer+velocity+rotation+component validation; use step names as a state machine/comparison.
5. **Voice pipeline:** 10-byte header, PCM16/ADPCM, jitter buffer, VAD/RMS, spatial gain, mute file; mic only near other players.
6. **Crash/stability telemetry:** 32 counters + ring of the last 32 hook/native steps; a low-threshold instrument for NextGenM debugging.
7. **Safety flags:** separate switches for HUD/pause/menu/NP/voice instead of one global switch.
8. **Do not copy:** no psxnet binaries, no copied service identity material, no hosting code; rebuild only behavior/structure.
