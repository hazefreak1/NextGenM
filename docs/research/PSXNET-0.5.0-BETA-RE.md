# psxnet 0.5.0 beta (nexHEN client) - Reverse Engineering

Analyseziel: Funktionsumfang der gelieferten Beta extrahieren, damit NextGenM spaeter aehnliche Features (Routen/Fahren, Lobby/Sync, Voice, Hooks) nachbauen kann.

**Methode / Evidenz**
- Statische Analyse der gelieferten Binaries (`payloads/psxnet.elf`, `plugins/psxnet.prx`) mit `strings`, `readelf`, `nm` (keine Ausfuehrung, kein Decompile in dieser Notiz). Aussagen sind als **[proven:string/symbol]** markiert, wenn direkt aus Symbol/String sichtbar, sonst **[inferred]**.
- Paketdoku: `INSTALL.txt`, `install.bat/.sh`, `psxnet.conf`.
- Keine Server-/Quellcode-Seite analysiert; Protokollserver-Verhalten nur aus Client-Strings abgeleitet.

## 1. Paketinhalt / Rolle der Komponenten

| Datei | Rolle |
|---|---|
| `payloads/psxnet.elf` | Hauptpayload (ELF64, FreeBSD/PS5, PIE/DYN). Enthaelt Netz, Identity, Update, GTA6-World-Sync, Voice, HUD, NP-Hooks. [proven:readelf/strings] |
| `plugins/psxnet.prx` | Globales Plugin (`/data/nexHEN/plugins/psxnet.prx?autoload`). Enthaelt NP/Socket-Hook-Symbole und GTA6-Online/World-Glue (`gta6_online.c`, `gta6_world.c`, `np_hooks.c`, `np_sockets.c`, `game_plugin.c`, `inline_hook.c`). [proven:strings/symbols] |
| `psxnet.conf` | Verwaltete Service-Konfig (host/port/tls_pin/local_port/auto_update). [proven:file] |
| `install.bat` / `install.sh` | Upload per FTP nach `/data/nexHEN/` (payloads/, plugins/, optional conf), traegt autoload in `payloads.ini`/`plugins.ini` ein, haelt bestehende `psxnet.conf`. [proven:file] |

Installations-/Bootfluss (aus Installer/INSTALL):
1. `psxnet.elf` nach `/data/nexHEN/payloads/`, `psxnet.prx` nach `/data/nexHEN/plugins/`.
2. `psxnet.conf` nur anlegen, wenn noch keine existiert (Console-Identity bleibt erhalten). [proven:install scripts]
3. Autoload: `psxnet.elf?autoload` in `payloads.ini`, `/data/nexHEN/plugins/psxnet.prx?autoload` unter `[DEFAULT]` in `plugins.ini`.
4. PS5-Neustart; Payload verbindet sich per gepinntem TLS zum gehosteten Dienst. [proven:INSTALL]

## 2. Konfiguration / lokale Dateien

`psxnet.conf` (ausgeliefert): `host=187.4.216.127`, `port=9443`, `tls_pin=08200c82fb53228f372ae59553447bad2663ab1299725660e1ae1c7a8fe65215`, `local_port=19050`, `auto_update=1`. Kommentar: numerische IP noetig, weil PS5-Payload keine Hostnamen aufloest. [proven:file]

Laufzeitdateien unter `/data/nexHEN/` (aus Strings):
- `psxnet.conf` - gespeicherte Identity/Credentials/Config (`psxnet: could not save console identity to psxnet.conf`, `identity saved`). [proven:string]
- `psxnet.voice` - Voice-Modus: `off` oder `listen` (Default: Proximity Voice an). [proven:INSTALL/string]
- `psxnet.voice.mute` - Namen zeilenweise stummschalten. [proven:INSTALL/string]
- `psxnet-pose.txt` - Pose/Debug-Dump. [proven:string]
- `psxnet-voice-selftest` - Voice-Selbsttest Trigger/Datei. [proven:string]
- `psxnet-safe-nohud` - HUD/Overlay deaktivieren (Safety-Schalter). [proven:string]
- Backup-Dateien beim Install: `payloads.psxnet-backup.ini`, `plugins.psxnet-backup.ini`. [proven:install scripts]

## 3. Identity, Account-Linking, Service-Verbindung

- Beim ersten Boot erstellt der Client eine private Console-Identity und speichert sie in `psxnet.conf` (gepinntes TLS). [proven:INSTALL/strings]
- Fehlerpfade: `enrollment unavailable` / `could not connect to the hosted network`, `enrollment limit reached`, `could not save console identity`. [proven:INSTALL]
- Account-Linking optional: Website `https://kaziko.tech/psxnet/#account`; Nutzer gibt Console ID ein, PS5 zeigt 8-stelligen Pairing-Code (`Link Code: %s ... enter on kaziko.tech/psxnet to link your username`). [proven:strings]
- Relevante Strings/Symbole: `pair_challenge`/`pair_cha*`, `username*`, `token`, `device_id`, `online_id`, `account`, `psxnet-private-identity`, `sceNpGetOnlineId`, `sceNpGetAccountId(A)`, `sceNpAuthGetIdToken(A)`. [proven:string/symbol]
- Hello/Status-Messages: `{"type":"hello","v":1,"token":"%s","device_id":"%s","client":"ps5",...}`, Caps u.a. `pairing_v1`, `interest_v1`; Client meldet `client_info` mit `proto/build/title/version/caps` (`title":"PPSA38500"`). [proven:string]
- PSN wird nicht bereitgestellt (`psxnet is a private hosted network. It does not provide access to Sony PSN.`). [proven:INSTALL]

## 4. Netzwerk / Transport / Update

**Transport**
- TLS zum Service (gepinntes Zertifikat, numerischer Host). [proven:config/strings]
- Lokaler Port `19050` (Config). [inferred: lokaler Listener/Bind fuer Hooks/Loopback; exakter Zweck nicht im String belegt]
- Socket-APIs importiert: `socket/bind/listen/accept/connect/send/recv/sendto/recvfrom`, `sceNetSendto/Recvfrom/Bind/Close`. [proven:nm/strings]
- PRX-Hook-Symbole fuer Sockets/NP: `psx_net_sendto/recvfrom/bind`, `psx_sceNetSendto/Recvfrom/Bind/Close`, `psx_np_install_socket_hooks`, `real_sendto/recvfrom/bind`, `send_virtual`, `loopback_socket`. [proven:symbols]

**Daemon/Service-Kommunikation (JSON-aehnliche Strings, aus ELF)**
- `{"type":"update_check","id":"psxnet-update-check","client":"ps5","current_version":"%s"}`
- `{"type":"update_download","id":"psxnet-update-chunk","version":"%s","file":"%s","offset":%llu}`
- `{"type":"matchmake","id":"gta6-online-%ld","game_id":"%s"}`
- Raum/Lobby: `room_list/room_create/room_join/room_leave`, `room_member`, `room_closed`, `host_changed`, Queue-Updates. [proven:strings]
- Relay: `{"type":"relay",...,"channel":N,...}` (siehe GTA6-Kanaele unten). [proven:strings]

**Auto-Update**
- `auto_update=1` (Config/Strings). Download verifizierter Client-Updates, chunked (`update_chunk`/`update_available`), Neustart/Push-Meldungen: `psxnet update ready. Restart your console.`, `updated service could not restart; reboot to activate it`. [proven:strings]

## 5. NP/Matchmaking-Hooking (Sony NP Matching2/Signaling)

PRX/ELF enthalten Wrapper/Hook-Symbole fuer `sceNpMatching2*` und `sceNpSignaling*` (install/terminate/create/join/search/leave/send room message/callbacks/signaling connection info). [proven:symbols]

Beobachtete Bedeutung (inferred aus Namen):
- Matchmaking/Rooms werden ueber NP-Matching2-APIs abgefangen bzw. nachgebildet (`matchmake_worker`, `hook_installed`, `psx_np_install_hooks`, `run_np_hooks`). [proven:symbol names]
- `online_commerce_open/close`, `sceNpCommerceDialogTerminate` -> Commerce-Flow wird fuer "GTA VI Online" umgebogen/gehookt (`psxnet: GTA VI Online commerce action hooked`, `GTA6 Store label changed to Online`). [proven:strings]
- Socket-Hooks leiten Traffic ueber psxnet (`psxnet: cannot bind game loopback adapter`, `loopback_socket`). Nicht-psxnet/Sony-unrelated traffic soll laut INSTALL unveraendert passieren. [proven:INSTALL/string]

## 6. GTA VI (PPSA38500) Spielintegration

Zielspiel-Indikatoren: `PPSA38500`, `gta6-online-%ld`, `Finding a 50-player lobby`, `Joined GTA VI lobby (%lu/50%s)`, Version-Mismatch-Meldung. [proven:strings]

### 6.1 Lobby/Session/Authority
- Lobby-Groesse 50 (User-facing Strings). Queue-Position (`queue_count/queue_up*`). [proven:strings]
- Host/Authority-Indikatoren: `You are now lobby host`, `host_id/host_changed`, `lobby_was_active`, `lobby_last_hb/_frame`, `zone_owner`, `ws_prev_is_host`, `psx_gta6_world_zone_authority`, `authority_epoch`, `cluster_centers`. [proven:strings]
- "Interest" / Welt-Takt: `interest_v1`, `psx_gta6_world_send_interval_ms`, `ws_has_pose`, `snapshot`-aehnliche Weltpfade (Symbolnamen `*_snapshot`). [proven:strings]

### 6.2 Spieler-Spawn/Bewegung/Animation (Remote Player Replication)

Kernsymbole (ELF): `player_ped_create/setup/delete`, `player_set_coords`, `player_move_task`, `player_clear_tasks`, `player_aim_task`, `player_apply_state`, `player_vehicle_tick`, `player_ped_vehicle_link`, `player_corpse_delete`. [proven:symbol/string]

Beobachtbare Verhaltenshinweise:
- Spawn/Create-Pfad existiert (`player_ped_create`, `ws_vehicle_create_request`, `world_slot_*`, `spawn_fail`, `pass_local_*`). [proven:strings]
- Positions-/Bewegungsanwendung: `player_set_coords`, `entity_set_velocity`, `entity_coords_no_offset`, `pass_freeze_entity`, `world_ped_motion(.scn)`, `ws_steer_bias(_skipped_no_component)`. [proven:strings]
- Animation/Tasks: `player_move_task/clear_tasks/aim_task`, `anim`-Felder in kompaktem Statusdump. [proven:strings]
- Native/Script-Hook Kontext: `in_script_hook`, `native: active=0x%x last_completed=0x%x frame=%u`, `native_result`, `hook_calls`, `skip_pause_hook/skip_hud_hook`. [proven:strings]

### 6.3 Fahrzeug-Sync / Auto fahren (wichtig fuer NextGenM)

Dies ist der sichtbarste "Auto fahren"-Bereich im Binary.

**State/Slots**
- Pro-Spieler/Slot Felder: `ped seat veh_model veh_ptr x y z loco`, `pass_local_drives`, `pass_local_seat`, `pass_veh_nseats`, `pass_seat_mask`, `slot_veh_*`. [proven:strings]
- Welt/Entity-Scan: `host_scan_veh_buf/ptrs`, `find_world_vehicle_for_driver`, `world_veh_occupied`, `world_ped_vehicle_link`, `veh_world_tick`, `ws_adopt_vehicle`. [proven:strings]

**Fahrzeug-Erzeugung/Zuordnung**
- `ws_vehicle_create_request`, `ws_vehicle_created`, `slot_veh_spawn_model/ticks/kind/id/tick`, `ws_set_ped_into_vehicle`, `veh_create_room`. [proven:strings]
- Besitzer/Identitaet: `veh_owner`, `psx_veh_owner_step`, `veh_world_id_in_player_use`, `veh_local_*`, `veh_epoch`. [proven:strings]

**Steuerung/Physik-Sync (inferred aus Feldnamen)**
- Lenkung: `ws_steer_bias`, `ws_steer_bias_skipped_no_component`, `veh_steer_bias`, `veh_set_steer_bias`, `veh_steering_angle_safe`. [inferred]
- Geschwindigkeit/Antrieb: `veh_prev_fwd_speed`, `local_prev_veh_speed`, `pass_car_is_sync`, `vehicle_task_target/mode`, `slot_vehicle_tick`. [inferred]
- Position/Rotation/Interpolation: `entity_set_rotation/get_rotation/get_quaternion`, `entity_set_angular_velocity`, `veh_prev_pos*`, `world_slot_reset_interp`, `veh_tp_seq`. [inferred]
- Zustand/Komponenten: `veh_door_mask_cap`, `veh_body_q_cap`, `veh_component_ptr/missing_skipped`, `vehicle_component_missing_skipped`, `veh_class_*`. [inferred]

**Kompakter Netz-/Debug-Snapshot (sehr aufschlussreich)**
Der String zeigt das uebertragene/geloggte Fahrzeug-/Spielerzustandsformat (Feldreihenfolge, nicht Byteformat):
`ms frame owner model hp dead loco blend flags ext weapon aim pos vel veh id seat steer anim ... tasks ...`
Enthaelt explizit `veh`, `seat`, `steer`, `anim`, `weapon`, `aim`, `pos`, `vel`, `hp/dead`. [proven:string]

**Implikations-Hinweis fuer NextGenM (Auto fahren)**
- Nicht nur Position kopieren: Fahrzeug-Owner, Seat, Steering/Bias, Velocity/Rotation, Anim/Tasks und Komponenten-Existenz muessen getrennt behandelt werden. [inferred aus Symbolen]
- Es gibt einen "adopt/create/set-into-vehicle"-Pfad statt nur "Teleport auf Koordinate". [inferred]
- "Driver world vehicle finden" und "occupied/protected vehicle"-Checks deuten auf Konfliktvermeidung mit lokaler Welt/Streaming hin. [inferred]

### 6.4 Kampf/Weapon/Health Sync

Symbole/Strings: `combat_local_update/publish`, `combat_slot_tick`, `combat_apply_weapon`, `combat_get_weapon/equip`, `combat_aim_step/assist`, `combat_muzzle`, `combat_replica_shot`, `combat_stat_*`, `cnpc_fill_ped_combat`, `weapon`, `hp`, `dead`, `aim`. [proven:strings]

Interpretation (inferred): lokaler Kampf wird publiziert; Remote-Hits/Replica-Shots werden angewendet; Waffen-/Aim-/Reload-Zustand wird synchronisiert. Genaue Trefferautoritaet (host/local/hybrid) nicht aus Strings allein beweisbar, aber Host/Authority-Felder existieren parallel.

### 6.5 Entities/World Slots

- `world slots (...) kind net model ptr x y z` / `player slots (...)` Debug-Layouts. [proven:string]
- `entity_*` Helpers: coords/velocity/rotation/quaternion/angular velocity/mission/alive/delete/status/place/pending_delete. [proven:strings]
- `world_aoi_centers`, `pass_freeze_entity`, `world_last_tick/world_slot_tick` deuten auf AOI/Slot-basiertes Streaming/Update. [inferred]

## 7. Voice Chat (Proximity)

- Default an: "Proximity voice chat is on by default. Your mic only opens when you talk near other players". [proven:INSTALL/string]
- Steuerung: `/data/nexHEN/psxnet.voice` (`off`/`listen`), Mute-Datei `psxnet.voice.mute`. [proven:INSTALL/strings]
- Audio-Imports: `sceAudioIn*`, `sceAudioOut*`, `libSceAudioIn/Out/System/AudioIn/Out*.sprx`, `sceVoice*`-bezogene Lib. [proven:nm/strings]
- Status/Debug: `VOICE: %s`, `MIC LIVE`, `voice` counters in nb-Line (`voice=%u/%u`), Selftest-Datei. [proven:strings]

## 8. HUD / UI / Nutzerfeedback

- In-Game/Overlay-Hinweise ueber `sceKernelSendNotificationRequest` (importiert) und viele `psxnet:` Statusstrings. [proven:nm/strings]
- Playerlist/HUD-Symbole: `gta6_playerlist_hud.c`, `psx_playerlist_hud_build`, `psx_online_hud_*`, `hud_font/alloc/shape`. [proven:symbols]
- Sichtbare Texte: `Online: %lu/%d Players%s%s`, `PLAYERS`, Queue/Lobby/Host/Link-Meldungen, Update-Hinweise. [proven:strings]
- Safety: `psxnet-safe-nohud` und `skip_hud_hook`. [proven:strings]

## 9. Sicherheit / Grenzen / Betriebsnotizen

- TLS-Pinning (`tls_pin`) + numerische Host-Adresse (kein DNS im Payload). [proven:config/INSTALL]
- Console-Identity lokal in `psxnet.conf`; soll privat bleiben. [proven:INSTALL]
- Keine PSN-Zugangsfunktion; privates gehostetes Netz. [proven:INSTALL]
- Beta-Hinweise: PSN-Coverage unvollstaendig, keine Retail-Game-Zertifizierung, globale PRX fuer Titelprozesse, ShellUI/Sony-Services nicht abgedeckt. [proven:INSTALL]
- Nicht verwandter Socket-Traffic soll unveraendert durchlaufen. [proven:INSTALL]

## 10. Konkrete Uebernahme-Punkte fuer NextGenM

Direkt nutzbare Design-Ideen (nicht Code kopieren, sondern Verhalten nachbauen):

1. **Fahrzeug-Replikation als Owner+Seat+State-Modell**: Owner-Entity, Passenger-Seating, veh-id/model/seat/steer/vel/rot getrennt syncen; "adopt existing world vehicle" vor Spawn. (Quelle: psxnet vehicle/world symbols)
2. **Script-/Game-Thread-Marshalling**: Spielnatives nur im Spielthread ausfuehren; Payload/Netzthread nur Kommandos/State. (NextGenM hat bereits mailbox; psxnet zeigt aehnliche Trennung ueber hook/native/task Strings.)
3. **Slot/AOI-basierter Welt-Sync**: world/player slots + AOI centers + tick/heartbeat + authority/zone owner.
4. **Robuste Lobby-Zustaende**: queue, join/leave/closed, host changed, reconnect/update checks, klare User-Notices.
5. **Lokale Debug-Artefakte**: pose dump / safe-nohud / voice selftest toggles als Dateien fuer Konsole ohne UI.
6. **Auto-Update + Config-Migration**: config behalten, backup ini, auto_update, chunked download.

## 11. Offene Punkte / Stand nach Deep-RE

- [resolved] Relays sind Base64-kapselte Binärpayloads; Kanäle sind weitgehend zugeordnet (siehe 14.3).
- [resolved] `local_port` ist ein lokaler Loopback-Adapter des Payloads, nicht der Remote-Serverport.
- [resolved] Fahrzeugpfad enthält explizite `ws_adopt_vehicle`- und `ws_vehicle_create_request`-Schritte mit Ownership-/Slot-Tracking.
- [partial] CNPC- und Voice-Payload-Header sind rekonstruiert; Event-/Interaktions-/Environment-Codecs sind nur über ihre Symbole/Strings belegt.
- [open] Exakte C-Structs von `w`, `sync_state`, `crash_dbg` und die Half-Disassembly-Features von PS5-Natives brauchen einen Decompiler mit FreeBSD-x64/PS5-Profil.
- [open] Serververhalten (Relay-Fanout, Authority-Entscheidungen) bleibt ohne Servercode `[inferred]`.
- [open] NextGenM und psxnet hooken denselben Titel `PPSA38500`; parallele In-Process-Hooks/Trampolines koennten sich gegenseitig ueberschreiben.

## 12. Deep Binary Analysis: Methodik und Artefakte

- Statisch, ohne Ausfuehrung: `readelf -h/-S/-s/-r`, `nm -C`, `strings -a -t x`, `objdump -d -M intel`, plus Python/Capstone fuer Adress-Xrefs und Callgraphs.
- Adressen unten sind PIE-Virtuelladressen aus `psxnet.elf`; fuer geladene Segmente gilt `file_offset = vaddr - 0x4000`.
- Reproduzierbare Extra-Artefakte (nicht Teil des Repos): `elf_info.txt`, `prx_info.txt`, `elf_funcs.txt`, `prx_funcs.txt`, `elf_objects.txt`, `elf_strings_addr.txt`, `elf_string_xrefs.txt`, `elf_callgraph.txt`, `elf_relocs.txt`, `elf_dis_full.txt` und gezielte `dis_*.txt`-Ausschnitte.
- Zaehlwerte: ELF `.symtab` 1550 Eintraege, 1006 definierte FUNC-Symbole, 313 OBJECT-Symbole; PRX `.symtab` 533 Eintraege, 420 definierte FUNC-Symbole. Alle `psx*`-Funktionen kommen in beiden Dateien vor. [proven:symbols]
- ELF-Sektionen: `.text @0x0` (off `0x4000`, size `0x51414`), `.rodata @0x5d840` (off `0x61840`, size `0x4074b`), `.data @0xa8000`, `.bss @0xa90c0` (size `0x32fefc`). PRX `.text @0x0` (off `0x4000`, size `0x15434`), `.rodata @0x1c060`. [proven:readelf]

### 12.1 Grosse/leitende Funktionen (ELF)

| Funktion | Adresse | Groesse | Rolle |
|---|---:|---:|---|
| `psxnet_gta6_payload_run` | `0xDCF0` | `15684` | Haupt-Loop/Orchestrierung |
| `psxnet_agent_run` | `0xC760` | `5513` | lokaler TCP-Agent + TLS-Upstream |
| `pump_session_socket` | `0x123B0` | `4652` | Session-JSON, Events, Voice, World |
| `psx_gta6_world_build_entity_line` | `0x1A530` | `4546` | Entity-/Fahrzeug-Relay bauen |
| `psx_gta6_bridge_sync_slots` | `0x2BA10` | `4031` | Spiel-/Welt-Slots synchronisieren |
| `psx_gta6_world_on_event` | `0x17320` | `3954` | Relay-Event-Dispatch |
| `psx_gta6_voice_jitter_pop` | `0x20910` | `3768` | Voice-Jitter-Buffer |
| `voice_sync` | `0x22BB0` | `3175` | Voice-Sync/Speaker-Setup |
| `handle_relay_locked` | `0x18300` | `2784` | zentraler Relay-Handler |
| `build_tick_locked` | `0x199D0` | `2622` | Pose-/Fahrzeug-Tick bauen |
| `psxnet_transport_connect` | `0x2E0D0` | `2759` | TLS-Handshake (BearSSL) |
| `psx_gta6_voice_mix` | `0x217D0` | `2251` | raeumliches Voice-Mixing |
| `psx_gta6_env_encode` | `0x25D50` | `2006` | Environment-Snapshot |
| `psx_np_udp_send` | `0x31A90` | `2636` | NP-UDP-/Signal-Relay |
| `psx_np_check_callback` | `0x30B30` | `2835` | NP-Callback-Pump |

### 12.2 Zentrale Globals (ELF, Auswahl)

`w @0x18AEC8` (75088) ist der grosse World-/Sync-Kontext; `sync_state @0xA8088` (4124); `config @0xA9A10` (536); `psx_hooks @0x1A34F0` (13312); `interact_ctx @0xB4418` (20728); `crash_dbg @0x1747F0` (16976); `env_receiver @0x17AA58` (5528); `spk_fifo @0x17DA70` (4864); `voice_mutes @0x174310` (1025); `psx_gta6_bridge_read_crash_context.snap @0x19D4C8` (24576); `net_fast_tick.members @0x183800` (30400); `net_fast_tick.lines @0x17F7F0` (16384). [proven:symbols]

## 13. Session-, Agent- und Netzwerk-Loop

### 13.1 Loopback-Architektur

- `psxnet_agent_run` bindet `0x100007f` (= `127.0.0.1`) auf Port `config+0x100` (`local_port`), `listen`, `accept`; Client-Slots sind `0x10018` Bytes gross (vier Slots sichtbar). [proven:disassembly]
- `open_session_socket` erzeugt `AF_INET/SOCK_STREAM`, setzt `sin_addr=0x100007f`, Port aus `ctx+0x100` via `movbe WORD PTR`, `connect`, danach nichtblockierend via `fcntl`. Das Spiel verbindet sich also lokal zum Agenten, nicht direkt zum Remote-Server. [proven:disassembly]
- `close_session_socket` sendet `{"type":"room_leave","id":"gta6-exit","room_id":"%s"}` und raeumt die Session. [proven:disassembly/string]
- Der Agent nutzt `psxnet_transport_init/connect/send/recv/close` mit BearSSL (`br_ssl_client_init_full`, `br_ssl_engine_*`, `br_x509_minimal_run`) und dem konfigurierten `tls_pin`. [proven:symbols/callgraph]
- Hello: `{"type":"hello","v":1,"token":"%s","device_id":"%s","client":"ps5","caps":["pairing_v1"]}\n`; Antworten/Status: `welcome`, `pair_challenge`, `username_set`, `server_update`, `admin_notice`, `pong`, `adapter_ready`, `psxnet connected`, `Console ID: ... Link your username at https://kaziko.tech/psxnet/#account`. [proven:strings]
- Fehler-/Zustandsantworten: `restart_required`, `offline` (`psxnet is reconnecting`), `upstream_lost`, `disconnected`, `psxnet: cannot bind loopback adapter`, `psxnet: server disconnected; retrying`. [proven:strings]
- Config-Format aus dem Binary: `# psxnet managed client. Credentials were created automatically on first boot.\nhost=%s\nport=%u\ntoken=%s\ndevice_id=%s\ntls_pin=%s\nonline_id=%s\nlocal_port=%u\nauto_update=%d\n`. [proven:string]

### 13.2 `pump_session_socket`

- Liest zeilenorientiertes JSON via `poll`/`recv`; parst mit `psx_json_value`, `psx_json_string`, `psx_json_u64`, `psx_base64_decode`. [proven:callgraph/disassembly]
- Ruft u.a. `psx_gta6_world_on_event`, `psx_gta6_world_on_room_joined`, `psx_gta6_world_admin_destination`, `psx_gta6_world_leave`, `psx_gta6_world_member_handle`, `psx_gta6_env_apply`, `psx_gta6_event_decode`, `psx_gta6_event_guard_accept`, `psx_gta6_interact_init/receive_relay`, `psx_gta6_bridge_push_event`, `psx_gta6_bridge_status`, `psx_gta6_bridge_teleport`, `voice_receive`, `voice_parse_setting`, `voice_set_relay_multi`. [proven:callgraph]
- Wichtige JSON-Keys: `type`, `error`, `code`, `channel`, `data`, `room_id`, `from`, `to`, `account`, `joined`, `host_id`, `handle`, `local`, `position`, `queue_count`, `relay_multi`, `limits`, `console_id`. [proven:strings]
- Link-Erinnerungen laufen ueber `next_link_reminder` + `psxnet_agent_link_prompt`; Pairing-Fenster meldet `psxnet: WARNING plaintext development transport`. [proven:strings/symbol]

## 14. GTA-VI Welt-, Fahrzeug- und Kampf-Logik

### 14.1 Haupt-Loop (`psxnet_gta6_payload_run`)

Reihenfolge der relevanten Theilschritte aus Callgraph + Strings:

1. `psx_gta6_bridge_install` / `psx_gta6_bridge_status`; Meldungen `bridge_install`, `bridge_ready`, `attach`, `fingerprints`, `psxnet: Starting up, retrying...`, `psxnet: Startup failed (%s). Restart GTA VI.`. [proven:strings/callgraph]
2. dynamisches Laden und Patchen: `dlopen`/`dlsym` auf `libSceNpAuth.sprx`, `libSceNpCommerce.sprx`, `libSceUserService.sprx`, `libSceAudioIn/Out.sprx`; `install_commerce_hook`, `patch_jmp`, `patch_stub`; Safety-Flags `psxnet-safe-nomenu`, `psxnet-safe-nonp`. [proven:strings/callgraph]
3. Session oeffnen (`open_session_socket`), `psx_gta6_world_set_local_pose/entities/combat`, `psx_gta6_bridge_sync_roster/slots/world/world_update`, `psx_gta6_bridge_clock_tick`. [proven:callgraph]
4. Netz-Ticks: `psx_netbudget_take/force`, `psx_netbudget_pose_cap_hz`, `psx_gta6_world_send_interval_ms`, `send_lines_nb`, `b64_encode`. [proven:callgraph/symbol]
5. Bridge-Reads: `psx_gta6_bridge_read_pose/entities/combat`, `read_local_pose`, `store_probe_table`, `crash_dbg_sample/note/write`. [proven:callgraph]
6. Events/Interaktion/Voice/Environment: `psx_gta6_event_build_relay_json`, `psx_gta6_interact_pop/set_local_position/set_peer_position/tick`, `voice_tick/sync`, `voice_mic_wanted/output_wanted/parse_setting/set_mutes/set_relay_multi`, `pump_session_socket`. [proven:callgraph]

Statusstrings im Loop: `psxnet: Still starting up, try Online again in a few seconds.`, `psxnet: Online could not start (%s). Restart GTA VI.`, `psxnet: Account linked. Joining GTA VI Online...`, `psxnet: In GTA VI lobby (%lu/50%s)`, `psxnet: Interaction (%u) from %.32s`, `psxnet: Proximity voice ON (mic only near players)...`, `psxnet: Proximity voice is listen-only`, `Online: %lu/%d Players%s%s`. [proven:strings]

### 14.2 Welt-/Authority-Zustand

- `psx_gta6_world_on_event` parst `type`, `room_id`, `from`, `channel`, `data`, `account`, `joined`, `host_id`, `handle`; Dispatch ueber `handle_relay_locked`, `find_member_locked`, `upsert_member_locked`, `refresh_host_flags_locked`. [proven:disassembly/callgraph]
- Receive-Pfade: `rx_pose_v5_locked`, `unpack_pose`, `unpack_entity32`, `unpack_entity_v3_desc`, `apply_entity_v3_delta`, `entity_sane`, `pose_sane`, `refresh_zone_leader_locked`. [proven:symbols/disassembly]
- Authority/Zone: `psx_gta6_world_zone_authority`, `psx_gta6_world_rx_generation`, `psx_gta6_world_cluster_centers`, `psx_gta6_world_combat_resolve`, `psx_gta6_bridge_set_host/set_lobby/sync_world_owner`. [proven:symbols]
- `gta6_region_labels @0x63440` enthaelt 17 Regionen: `KELLY COUNTY`, `LEONARD COUNTY`, `LUMMOX COUNTY`, `MARIANA COUNTY`, `GRASSRIVERS`, `VICE CITY AIRPORT`, `VICE CITY`, `WATSON BAY`, `CRUDE ISLANDS`, `FEATHERSTONE ISLANDS`, `FRAMPTON ISLANDS`, `SAINT ATTAWAY ISLANDS`, `ZEPHYR ISLANDS`, `BAYSIDE`, `PEACOCK BAY`, `PORT VICE CITY`, `RIALTO ISLANDS`. Danach folgen 76 `int16`-Koordinatenpaare (x/y, Schritt 4 Bytes), die `psx_gta6_bridge_sync_roster` per quadrierter Distanz zur naechsten Region/Zone auswertet. [proven:disassembly/data]

### 14.3 Relay-Kanäle (Stand Deep-RE)

| Kanal | Erzeuger | Inhalt |
|---:|---|---|
| `0` | `psx_np_udp_send` | NP-/UDP-/Signaling-Relay, `id":"np-%u"` |
| `1` | `psx_np_udp_send` | NP-Relay mit `to`-Feld, `id":"np-%u"` |
| `2` | `build_tick_locked` | Pose/Queue, `id":"gta6-p-%u"` / `gta6-q-%u` |
| `3` | `build_tick_locked`, `psx_gta6_world_build_entity_line`, `psx_gta6_world_build_combat_line` | Fahrzeug-/Spatial-Entity- und Kampf-Zeilen (`gta6-w-`, `gta6-b-`, `gta6-es-`, `gta6-eb-`, `gta6-n-`) |
| `4` | `voice_tick`, `append_frame`, `voice_receive` | Voice, `id":"gta6-v-%u"` |
| `5` | Interaktionspfad | direkte Interaktion mit `to`, `id":"gta6-i-%u-%u-%u"` |
| dynamisch | `psx_gta6_event_build_relay_json` | Events `gta6-ev-%u`, mit/ohne `to` |

Alle `data`-Felder sind Base64. Kampf/Entity-Ticks nutzen zusaetzlich den CNPC-Binärcodec (15.1). Voice nutzt ein eigenes 10-Byte-Headerformat (15.2). [proven:strings/disassembly]

### 14.4 Fahrzeuge und Kampf

- Step-Namen zeigen eine explizite Zustandsmaschine: `ws_adopt_vehicle`, `ws_vehicle_create_request`, `ws_vehicle_created`, `ws_set_ped_into_vehicle`, `ws_steer_bias`, `ws_brake_lights`, `ws_task_go_straight`, `player_vehicle_tick/spawn`, `ambient_ped_vehicle_query`, `host_scan`, `local_sample`, `adopt_rejected`, `vehicle_component_missing_skipped`, `frame_budget_skip`. [proven:data table/disassembly]
- Slot-Struktur (aus Crash-/Sync-Dumps): `idx want state kind net model ptr x y z`, Spieler-Slots `idx want state ped seat veh_model veh_ptr x y z loco`; Ownership ueber `veh_owner`, `veh_epoch`, `psx_veh_owner_step`. [proven:strings]
- Kampf: `psx_gta6_world_build_combat_line` ruft `psx_cnpc_encode` + `psx_base64_encode`, setzt channel `3`, nutzt `psx_cnpc_encode(..., 0x2000)` mit max `0x23fd`; Receive ueber `psx_gta6_world_combat_snapshot/resolve`, `combat_apply_weapon`, `combat_replica_shot`. [proven:disassembly/symbols]

## 15. Binäre Payload-Formate

### 15.1 CNPC-Encode (Pose/Fahrzeug/Kampf)

`psx_cnpc_encode` baut einen Header plus `count` Eintraege zu je `0x38` Bytes; der Empfaenger `psx_cnpc_receive` validiert die Magic-Bytes `4e 01` (LE `0x014e`) und `count <= 12`. [proven:disassembly]

Header (Offsets relativ zum Payload-Anfang):

| Offset | Typ | Bedeutung |
|---:|---|---|
| `0x00` | u16 | `0x014e` Magic/Version |
| `0x02` | u8 | Anzahl Eintraege |
| `0x03` | u8 | Flags (aus ctx+`0x240a`) |
| `0x04` | u32 | inkrementierender Counter (ctx+`0x240c`) |
| `0x08` | u32 | vom Caller uegebener Wert (z.B. Zeit/Sequenz) |
| `0x0c` | u16 | Extra-Feld (ctx+`0x2414`) |
| `0x44` | ... | Eintraege beginnen hier |

Eintrag (`0x38` Bytes, Quellstride im Kontext `0x40`):

| Offset | Typ | Bedeutung |
|---:|---|---|
| `0x00` | u32 | Entity-/Slot-ID |
| `0x04` | u8[4] | Flags/Status (model/hp/loco/aehnlich) |
| `0x08`, `0x0c` | u32/u32 | Zustandsfelder |
| `0x10`, `0x14`, `0x18` | f32 | Position x/y/z |
| `0x1c` | i16 | Heading, auf `[-pi,pi]` gewrappt und mit `10000` quantisiert |
| `0x1e`, `0x22` | i16,i16,i16 | Velocity x/y/z mit `100` quantisiert |
| `0x24`, `0x28` | u32,u32 | zusaetzliche Zustandsfelder |
| `0x2c` | u8[4] | Flags/Anim/Kompression |
| `0x30`, `0x32`, `0x34` | u16,u16,u16 | Tasks/Blend/Animation |
| `0x36` | ... | Rest des 0x38-Blocks |

Konstanten: `fmodf`-Wrap mit `2*pi`, `pi`, `-2*pi`; Heading-Scale `10000.0`, Velocity-Scale `100.0`. [proven:rodata constants/disassembly]

### 15.2 Voice-Paket (Kanal 4)

`psx_gta6_voice_packet_write/read` verwenden einen 10-Byte-Header:

| Offset | Typ | Bedeutung |
|---:|---|---|
| `0` | u8 | Version, muss `1` sein |
| `1` | u8 | Speaker-/Kanal-Index (Read akzeptiert <2) |
| `2` | u16 | Sequenz/Zeit |
| `4` | u8 | Flags/Mode, <`0x10` |
| `5` | u8 | Codec: `0`=PCM16, `1`=ADPCM |
| `6` | u8 | Sample-Rate-Index, erlaubt `{8,16,24,32,48}` |
| `7` | u8 | Frame-ms-Index, erlaubt `{10,20,40}` |
| `8` | u16 | Sample-Count |
| `10` | ... | Audio-Payload |

Sample-Count: PCM16 = `2*rate*frame_ms`; ADPCM = `rate*frame_ms/2 + 4`; max `0x780` Samples. `psx_gta6_voice_adpcm_size` liefert `samples/2+4`. Der Relay-Wrapper base64-kodiert diesen Block. [proven:disassembly/constants]
Weitere Voice-Komponenten: `psx_gta6_voice_adpcm_encode/decode`, `jitter_push/pop`, `psx_gta6_voice_rms`, `vad_init/process`, `spatial_gain`, `listener_heading`, `mix`, `upsample`, `ps5_step`. [proven:symbols]

## 16. Bridge-Install, Hooks, Crash-/Debug-Tabellen

### 16.1 Bridge/Hook-Install

`psx_gta6_bridge_install` ruft `connect_debugger`, `dbg_alloc/dbg_free`, `find_native_lock_call`, `find_tramp_cave`, `inproc_alloc`, `install_hud_batches`, `install_pause_hook`, `kernel_get_vmem_protection`, `kernel_mprotect`, `kernel_proc_copyin/copyout`, `mdbg_copyout`, `psx_gta6_proc_read`. [proven:callgraph]
Fehler-/Schalterstrings: `fail_read_saved`, `fail_elf_hdr`, `fail_image_size`, `fail_elf_end`, `fail_call_site`, `dbg_alloc_bogus`, `fail_protect_image`, `fail_alloc_image`, `tramp_cave`, `fail_write_image`, `fail_write_tramp`, `fail_tramp_cave`, `fail_reprotect`, `fail_patch_call`, `fail_not_exec`, `skip_hud_hook`, `skip_pause_hook`. [proven:strings]
Safety-/Debug-Dateien: `/data/nexHEN/psxnet-safe-nohud`, `psxnet-safe-nopause`, `psxnet-safe-nomenu`, `psxnet-safe-nonp`, `psxnet-trace.once`, `psxnet-pose.txt`, `psxnet-voice-selftest`, `psxnet.voice.mute`. [proven:strings]

### 16.2 Step-Namen-Tabelle

`psx_gta6_bridge_step_name @0x27EE0` nutzt eine Tabelle bei `0x63EC0` mit 76 Eintraegen (i32-Offsets relativ zur Tabelle); unbesetzte Indizes liefern `?`. [proven:disassembly/data]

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

### 16.3 Stability-/Crash-Kontext

`psx_gta6_bridge_format_crash_context` arbeitet auf einem 24576-Byte-Snapshot (`psx_gta6_bridge_read_crash_context.snap`):

- `+0x1c/+0x58/+0x64/+0xbc`: Statuszahlen; `+0x20..0x2c`: lokale x/y/z als f32.
- `+0x34a0`: Anzahl Step-Eintraege (max 32); `+0x34b0`: Ring 32 * `0x20` Bytes mit Frame, Slot, Step-ID, State/Kind, Pointern/Model und Distanz.
- `+0x4ec0`: 32 u32-Zaehler; Namenstabelle `psx_stability_format.names.rel @0x63350`.

Zaehler (Index -> Name): `0 ver`, `1 frames`, `2 natives`, `3 max_calls`, `4 max_cost`, `5 budget_skips`, `6 stale`, `7 pending`, `8 wrong_type`, `9 replaced`, `10 deletes`, `11 released`, `12 refused`, `13 del_fallback`, `14 busy_orphan`, `15 busy_stuck`, `16 spawn_fail`, `17 model_req`, `18 model_rel`, `19 comp_skip`, `20 amb_del`, `21 adopt_reject`, `22 err_step`, `23 err_frame`, `24 reentry`, `25 slow_frames`, `26 start_frame`, `27 veh_gate`, `28 veh_mgr_max`, `29 r29`, `30 r30`, `31 r31`. [proven:data/disassembly]

## 17. Priorisierte NextGenM-Umsetzung

1. **Transport/Adapter trennen:** lokaler Loopback-Agent mit `local_port`, JSON-Zeilenprotokoll, TLS-Upstream; Spiel/Mod spricht nur lokal. Dieses psxnet-Design ist direkt uebertragbar.
2. **Kanalplan uebernehmen:** 0/1 NP, 2 Pose, 3 Entity/Vehicle/Combat, 4 Voice, 5 Interaction, dynamisch Events; Base64 + Binärcodec statt grosser JSON-Strukturen.
3. **CNPC-aehnlichen Kompaktcodec nachbauen:** Header + 0x38-Eintraege, quantisierte Heading/Velocity, Ownership-/Slot-ID; nicht nur Position senden.
4. **Fahrzeug-Ownership:** `adopt` vor `create`, Owner+Seat+Steer+Velocity+Rotation+Component-Validierung trennen; Step-Namen als Zustandsmaschine/Vergleich heranziehen.
5. **Voice-Pipeline:** 10-Byte-Header, PCM16/ADPCM, Jitter-Buffer, VAD/RMS, raeumlicher Gain, Mute-Datei; mic nur bei Nahe anderer Spieler.
6. **Crash-/Stability-Telemetrie:** 32 Zaehler + Ring der letzten 32 Hook-/Native-Schritte; das ist ein niedrigschwelliges Instrument fuer NextGenM-Debugging.
7. **Safety-Flags:** getrennte Schalter fuer HUD/Pause/Menu/NP/Voice statt eines einzelnen Global-Switches.
8. **Nicht kopieren:** keine psxnet-Binaries, keine TLS-Pins/Identitaeten, kein Hosting-Code; nur Verhalten/Struktur nachbauen.
