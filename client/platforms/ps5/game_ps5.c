/* PS5 implementation of ngm_game_api for GTA VI.
 *
 * Everything here depends on the exact GTA VI build running on the console
 * (gta6_offsets.h); an unknown build is detected and left alone. Remote
 * players are created and moved in the game (gta6_ped.c): this WRITES into
 * the game process (a hook, a call mailbox and ped positions).
 *
 * To finish the port, for ONE game build (set NGM_PS5_GAME_VERSION):
 *   1. get_local_state  – DONE for 01.002.001 (position from a static global,
 *                         heading from the player's matrix, velocity derived).
 *   2. remote_spawn     – DONE: Jason ped via the game's creation queue
 *                         (gta6_ped.c).
 *   3. remote_update    – DONE: the game walks the ped (TASK_GO_STRAIGHT_TO_COORD,
 *                         pace from speed, see ngm_loco), direct placement only when far.
 *   4. remote_despawn   – DONE: deletes the ped.
 *   5. hooks            – add an "Online Modus" item to the main menu, draw
 *                         ngm_menu_view, forward buttons, open the system
 *                         keyboard for the server address.
 * Game calls must run on the game's main thread. The network thread
 * (main.c) must only queue work; see the TODO in ps5_game_poll. */
#include "game_ps5.h"
#include "gta6_offsets.h"
#include "gta6_ped.h"
#include "ngm_loco.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef NGM_PS5 /* real console build */
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <ps5/kernel.h>
#endif

/* ------------------------------------------------------------ game process */

typedef struct game_state {
    int pid;                     /* -1 = not found */
    const gta6_offsets *off;
    uint64_t last_search_ms;
    uint64_t last_verify_ms;
    int have_prev;
    float prev[3];
    uint64_t prev_ms;
    float heading;
} game_state;

static game_state g_game = {-1, NULL, 0, 0, 0, {0, 0, 0}, 0, 0};

static uint64_t mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

#ifdef NGM_PS5
static int game_read(uint64_t addr, void *buf, size_t len) {
    return kernel_proc_copyout(g_game.pid, (intptr_t)addr, buf, len);
}

/* Finds the running GTA VI process and a matching offset table (by checking
 * a known vtable pointer). Never writes anything. */
static void find_game(void) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t len = 0, i;
    char *buf, *p;
    g_game.pid = -1;
    g_game.off = NULL;
    if (sysctl(mib, 4, NULL, &len, NULL, 0) != 0) return;
    len = len * 4 / 3;
    buf = malloc(len);
    if (!buf) return;
    if (sysctl(mib, 4, buf, &len, NULL, 0) == 0) {
        for (p = buf; p < buf + len;) {
            struct kinfo_proc *ki = (struct kinfo_proc *)p;
            if (ki->ki_structsize <= 0) break;
            if (!strcmp(ki->ki_comm, "eboot.bin")) {
                for (i = 0; i < GTA6_OFFSETS_COUNT; i++) {
                    uint64_t v = 0;
                    g_game.pid = ki->ki_pid;
                    if (game_read(GTA6_OFFSETS[i].sig_addr, &v, 8) == 0 && v == GTA6_OFFSETS[i].sig_value) {
                        g_game.off = &GTA6_OFFSETS[i];
                        printf("[NextGenM] GTA VI %s found (pid %d)\n", g_game.off->version, g_game.pid);
                        free(buf);
                        return;
                    }
                }
                g_game.pid = -1;
            }
            p += ki->ki_structsize;
        }
    }
    free(buf);
}
#else
static int game_read(uint64_t addr, void *buf, size_t len) { (void)addr; (void)buf; (void)len; return -1; }
static void find_game(void) {}
#endif

uint32_t ps5_game_version(void) {
    if (!g_game.off) find_game();
    return g_game.off ? g_game.off->game_version : 0;
}

/* Reads the local player. Position comes straight from the game; velocity
 * and heading are derived from consecutive samples until the player entity
 * itself is mapped (see docs/research/PPSA38500.md). */
static int ps5_get_local_state(void *user, ngm_player_state *out) {
    float pos[3];
    uint64_t now = mono_ms();
    (void)user;
    if (!g_game.off) {
        if (now - g_game.last_search_ms < 2000) return 0;
        g_game.last_search_ms = now;
        find_game();
        if (!g_game.off) return 0;
    }
    if (now - g_game.last_verify_ms >= 2000) {
        /* Reading a finished game's pid can still succeed with foreign data
         * (proven after a restart), so check the version signature again. */
        uint64_t v = 0;
        g_game.last_verify_ms = now;
        if (game_read(g_game.off->sig_addr, &v, 8) != 0 || v != g_game.off->sig_value) {
            printf("[NextGenM] game (pid %d) is gone, searching again\n", g_game.pid);
            g_game.off = NULL;
            g_game.pid = -1;
            g_game.have_prev = 0;
            return 0;
        }
    }
    if (game_read(g_game.off->player_pos, pos, sizeof(pos)) != 0) {
        g_game.off = NULL; /* game closed or restarted */
        g_game.have_prev = 0;
        return 0;
    }
    if (!(isfinite(pos[0]) && isfinite(pos[1]) && isfinite(pos[2])) || (pos[0] == 0 && pos[1] == 0)) return 0;

    memset(out, 0, sizeof(*out));
    memcpy(out->pos, pos, sizeof(pos));
    if (g_game.have_prev && now > g_game.prev_ms) {
        float dt = (float)(now - g_game.prev_ms) / 1000.0f;
        int i;
        for (i = 0; i < 3; i++) out->vel[i] = (pos[i] - g_game.prev[i]) / dt;
        if (fabsf(out->vel[0]) > 999 || fabsf(out->vel[1]) > 999 || fabsf(out->vel[2]) > 999)
            memset(out->vel, 0, sizeof(out->vel)); /* teleport/respawn */
        if (out->vel[0] * out->vel[0] + out->vel[1] * out->vel[1] > 0.25f)
            g_game.heading = atan2f(out->vel[1], out->vel[0]);
        if (out->vel[0] * out->vel[0] + out->vel[1] * out->vel[1] > 30.0f) out->flags |= NGM_FLAG_SPRINTING;
    }
    { /* the player's own facing, from its matrix (proven layout, gta6_ped_read) */
        uint64_t ped = 0;
        float ppos[3], h;
        if (game_read(g_game.off->ped.player_ped, &ped, 8) == 0 && ped &&
            gta6_ped_read(g_game.pid, ped, ppos, &h) == 0 && isfinite(h))
            g_game.heading = h;
    }
    out->heading = g_game.heading;
    memcpy(g_game.prev, pos, sizeof(pos));
    g_game.prev_ms = now;
    g_game.have_prev = 1;
    return 1;
}

/* ------------------------------------------------------------ remote players
 * Every remote player is a Jason ped created through the game's creation
 * queue (gta6_ped.c). The game walks it: each update ngm_loco decides whether
 * it gets a new "go straight to" order (aimed a little ahead, at a pace from
 * the player's speed), a turn, or - when far off - a direct placement. A ped
 * whose player left is deleted. Without the natives (unknown handlers) the
 * ped is placed directly instead, as before. */

#define MAX_PEDS 32

typedef struct remote_ped {
    uint64_t ped;   /* address in the game, 0 = slot unused */
    uint16_t id;    /* remote player id */
    gta6_ref ref;   /* script reference for natives */
    int have_ref;
    int fails; /* orders failed in a row (log only the first) */
    ngm_loco loco;
} remote_ped;

static remote_ped g_peds[MAX_PEDS];
static int g_peds_pid = -1;
static int g_natives_ok = 0; /* 1 = natives checked for this process, -1 = unusable */

static void peds_check_process(void) {
    if (g_peds_pid != g_game.pid) { /* game restarted: old addresses are gone */
        memset(g_peds, 0, sizeof(g_peds));
        g_peds_pid = g_game.pid;
        g_natives_ok = 0;
    }
    if (!g_natives_ok && g_game.off) {
        g_natives_ok = gta6_natives_ready(g_game.pid, g_game.off) == 0 ? 1 : -1;
        if (g_natives_ok < 0) printf("[NextGenM] natives unavailable, placing peds directly: %s\n", gta6_ped_error());
    }
}

/* Peds can only be made while the local player is in the world (the script
 * thread that runs our calls is idle while loading). */
static int player_in_world(void) {
    uint64_t ped = 0;
    return g_game.off && game_read(g_game.off->ped.player_ped, &ped, 8) == 0 && ped != 0;
}

static remote_ped *ped_of(uint16_t id) {
    int i;
    for (i = 0; i < MAX_PEDS; i++)
        if (g_peds[i].ped && g_peds[i].id == id) return &g_peds[i];
    return NULL;
}

static int ps5_remote_spawn(void *user, uint16_t id, const char *name, uint8_t platform, const ngm_player_state *s) {
    int i;
    remote_ped *r = NULL;
    (void)user;
    if (!g_game.off) return -1;
    peds_check_process();
    if (ped_of(id)) return 0;
    if (!player_in_world()) return -1; /* the core asks again with the next update */
    for (i = 0; i < MAX_PEDS && !r; i++)
        if (!g_peds[i].ped) r = &g_peds[i];
    if (!r) return -1;
    memset(r, 0, sizeof(*r));
    r->ped = gta6_ped_spawn(g_game.pid, g_game.off, GTA6_MODEL_JASON, s->pos, s->heading);
    if (!r->ped) {
        printf("[NextGenM] #%u %s: ped not created: %s\n", id, name, gta6_ped_error());
        return -1; /* the core tries again on the next update */
    }
    r->id = id;
    ngm_loco_reset(&r->loco);
    if (g_natives_ok > 0) r->have_ref = gta6_ped_ref(g_game.pid, g_game.off, r->ped, &r->ref) == 0;
    printf("[NextGenM] #%u %s (%s): ped 0x%llx%s\n", id, name, ngm_platform_name(platform),
           (unsigned long long)r->ped, r->have_ref ? "" : " (no reference: placed directly)");
    return 0;
}

static void ps5_remote_update(void *user, uint16_t id, const ngm_player_state *s) {
    remote_ped *r;
    float pos[3], heading;
    ngm_loco_cmd c;
    int rc = 0;
    (void)user;
    if (!g_game.off) return;
    peds_check_process();
    r = ped_of(id);
    if (!r) { /* lost with a game restart: make it again, at most every 3 s */
        static uint64_t last_try[MAX_PEDS];
        uint64_t now = mono_ms();
        if (now - last_try[id % MAX_PEDS] < 3000) return;
        last_try[id % MAX_PEDS] = now;
        ps5_remote_spawn(user, id, "(again)", NGM_PLATFORM_UNKNOWN, s);
        return;
    }
    if (!r->have_ref || gta6_ped_read(g_game.pid, r->ped, pos, &heading) != 0) {
        gta6_ped_place(g_game.pid, r->ped, s->pos, s->heading);
        return;
    }
    switch (ngm_loco_step(&r->loco, pos, heading, s, 0, (uint32_t)mono_ms(), &c)) {
    case NGM_LOCO_WALK:
        rc = gta6_ped_walk(g_game.pid, g_game.off, &r->ref, c.target, c.blend, c.heading);
        break;
    case NGM_LOCO_TURN:
        rc = gta6_ped_turn(g_game.pid, g_game.off, &r->ref, c.heading);
        break;
    case NGM_LOCO_SNAP:
        rc = gta6_ped_snap(g_game.pid, g_game.off, &r->ref, c.target, c.heading);
        break;
    default:
        break;
    }
    if (rc != 0) { /* order not taken: try again next update */
        ngm_loco_reset(&r->loco);
        if (r->fails++ == 0) printf("[NextGenM] #%u: order failed: %s\n", id, gta6_ped_error());
        g_game.last_verify_ms = 0; /* maybe the game is gone: check now */
    } else if (r->fails) {
        printf("[NextGenM] #%u: orders work again (%d failed)\n", id, r->fails);
        r->fails = 0;
    }
}

static void ps5_remote_despawn(void *user, uint16_t id) {
    remote_ped *r;
    (void)user;
    peds_check_process();
    r = ped_of(id);
    printf("[NextGenM] despawn #%u\n", id);
    if (!r) return;
    if (g_natives_ok > 0 && gta6_ped_delete(g_game.pid, g_game.off, r->ped) == 0) {
        memset(r, 0, sizeof(*r));
        return;
    }
    /* could not delete: put it out of sight and forget it */
    {
        static const float park[3] = {0.0f, 0.0f, -300.0f};
        printf("[NextGenM] #%u: delete failed (%s), parked\n", id, gta6_ped_error());
        gta6_ped_place(g_game.pid, r->ped, park, 0);
        memset(r, 0, sizeof(*r));
    }
}

static void ps5_notify(void *user, const char *msg) {
    (void)user;
    /* TODO(system): show an on-screen notification. For now: payload log. */
    printf("[NextGenM] %s\n", msg);
}

void ps5_game_api(ngm_game_api *api) {
    memset(api, 0, sizeof(*api));
    api->get_local_state = ps5_get_local_state;
    api->remote_spawn = ps5_remote_spawn;
    api->remote_update = ps5_remote_update;
    api->remote_despawn = ps5_remote_despawn;
    api->notify = ps5_notify;
}

int ps5_game_install_hooks(ngm_menu *menu) {
    (void)menu;
    /* TODO(game): install menu/input/draw hooks for the supported game build. */
    return NGM_ERR_UNIMPLEMENTED;
}

void ps5_game_poll(ngm_menu *menu, uint64_t now_ms) {
    (void)menu;
    (void)now_ms;
    /* TODO(game): drain a lock-free queue filled by the game-thread hooks:
     *   button  -> ngm_menu_input(menu, ..., now_ms)
     *   "Online Modus" chosen -> ngm_menu_open(menu, now_ms)
     *   keyboard result -> ngm_menu_text(menu, text, now_ms)
     * and publish ngm_menu_view for the draw hook. */
}
