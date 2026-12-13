/* Memory locations in GTA VI (PS5), found with ngm-probe.
 * See docs/research/PPSA38500.md for how they were found and verified.
 * Read at runtime from the running game process; gta6_ped.c also writes
 * (hook, call mailbox, ped positions). */
#ifndef NGM_GTA6_OFFSETS_H
#define NGM_GTA6_OFFSETS_H

#include <stdint.h>

typedef struct gta6_offsets {
    const char *title_id;
    const char *version;       /* contentVersion of param.json */
    uint32_t game_version;     /* sent to the server, e.g. 1002001 */
    uint64_t sig_addr;         /* address of a known vtable pointer ... */
    uint64_t sig_value;        /* ... and its expected value (version check) */
    uint64_t player_pos;       /* float x, y, z: local player position */
    /* Ped creation (gta6_ped.c). Method and addresses from the GTA VI Web Menu
     * (0x6162, XeMo), each checked against our own dump; see docs/research. */
    struct {
        uint64_t player_ped;     /* pointer to the player's ped */
        uint64_t script_site;    /* PLAYER_PED_ID handler: hooked to run our calls on the script thread */
        uint64_t script_cave;    /* free code bytes for the hook (91) */
        uint64_t thunk;          /* free code bytes for the SysV call stub (55) */
        uint64_t adapter;        /* free code bytes for the creation adapter (244 of 320) */
        uint64_t mailbox;        /* free bss (256 bytes) */
        uint64_t queue_fn;       /* raw creation queue */
        uint64_t alloc_fn;       /* game allocator (size, align) */
        uint64_t free_fn;        /* game free (checked only) */
        uint64_t stream_request; /* model streaming: request, ready a/b, release, context */
        uint64_t stream_ready_a;
        uint64_t stream_ready_b;
        uint64_t stream_release;
        uint64_t stream_ctx;
        uint64_t archetype_map;  /* model hash -> model id */
    } ped;
    /* Script natives, called directly: handler(ctx). Each handler is checked at
     * run time against its native id (its error path writes that id), so a
     * wrong address is refused instead of called. Names and ids: GTA VI
     * NativeDB (ScriptHook VI, CC BY 4.0); addresses found in our dump. */
    struct {
        uint64_t ref_of;           /* entity -> 16-byte script reference (fn(ent, out, 2), from PLAYER_PED_ID) */
        uint64_t delete_entity;    /* removes an entity (fn(ent) -> bool; what DELETE_PED calls for the owner) */
        uint64_t go_straight;      /* TASK_GO_STRAIGHT_TO_COORD */
        uint64_t achieve_heading;  /* TASK_ACHIEVE_HEADING */
        uint64_t coords_no_offset; /* SET_ENTITY_COORDS_NO_OFFSET */
        uint64_t set_heading;      /* SET_ENTITY_HEADING */
        uint64_t does_exist;       /* DOES_ENTITY_EXIST */
        uint64_t delete_ped;       /* DELETE_PED handler: only to check delete_entity (call at +0x103) */
    } nat;
} gta6_offsets;

/* Native ids, the same on every platform and version. */
#define GTA6_NAT_TASK_GO_STRAIGHT_TO_COORD 0xB0E190742894A84Bull
#define GTA6_NAT_TASK_ACHIEVE_HEADING 0x6780E0C26C46C5C8ull
#define GTA6_NAT_SET_ENTITY_COORDS_NO_OFFSET 0x53E25C7ADC65CCAEull
#define GTA6_NAT_SET_ENTITY_HEADING 0xBA3B9AE430D463F9ull
#define GTA6_NAT_DOES_ENTITY_EXIST 0xD1F0E9882BD42914ull
#define GTA6_NAT_DELETE_PED 0x066C9A3A33F10EBFull
#define GTA6_NAT_PLAYER_PED_ID 0x6471F11FF69D8A77ull

/* The executable is loaded at a fixed base (0x400000), so static data
 * addresses are stable for a given game version. */
static const gta6_offsets GTA6_OFFSETS[] = {
    {"PPSA38500", "01.002.001", 1002001, 0x0E0D9000ull, 0x0A6889D0ull, 0x0E0D9050ull,
     {0x0E0DBCB0ull, 0x0707C1D0ull, 0x0936BD00ull, 0x0936BD60ull, 0x093698C0ull, 0x0EBC7E00ull,
      0x02EF2290ull, 0x009D0100ull, 0x007A4CA0ull, 0x01D08520ull, 0x00A93730ull, 0x00A85DF0ull,
      0x00AB9DA0ull, 0x0D064B30ull, 0x0E961800ull},
     {0x00C962F0ull, 0x02CD2150ull, 0x071308A0ull, 0x07129CD0ull, 0x06F69AE0ull, 0x06F5FA60ull, 0x06F5D230ull,
      0x07033B20ull}},
};

#define GTA6_OFFSETS_COUNT (sizeof(GTA6_OFFSETS) / sizeof(GTA6_OFFSETS[0]))

#endif
