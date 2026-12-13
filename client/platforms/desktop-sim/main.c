/* NextGenM desktop simulator.
 *
 * A stand-in "game" for development and CI: it implements ngm_game_api with a
 * player that walks in a circle and prints what a real port would draw.
 * Real ports (PS5, later Xbox/PC) implement the same table against the game.
 *
 *   ngm-sim query <address>
 *   ngm-sim join  <address> <name> [--seconds N] [--expect N] [--platform ps5|xbox|pc]
 *                 [--at X Y Z] [--radius R]   walk around this world point (e.g. next to
 *                                            a console player, to see the figure in game)
 *   ngm-sim menu  <address> <name>      scripted walk through the "Online Mode" menu
 */
#include "ngm_menu.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  include <windows.h>
static uint64_t now_ms(void) { return (uint64_t)GetTickCount64(); }
static void sleep_ms(unsigned ms) { Sleep(ms); }
#else
#  include <time.h>
static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}
static void sleep_ms(unsigned ms) {
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
}
#endif

typedef struct sim {
    uint64_t start;
    float cx, cy, cz, radius;
    int spawned_total;
} sim;

static int g_verbose = 0;
static int g_have_at = 0;
static float g_at[3], g_radius = 10.0f;
static float g_speed = 1.4f;            /* m/s along the circle */
static uint64_t g_car_model = 0;        /* --car: drive our own vehicle of this model */
static int g_ride_owner = 0, g_ride_seat = 0; /* --ride: passenger in another player's vehicle */

static int sim_get_local_state(void *u, ngm_player_state *s) {
    sim *g = (sim *)u;
    float t = (float)(now_ms() - g->start) / 1000.0f;
    memset(s, 0, sizeof(*s));
    float w = g_speed / g->radius;
    t *= w;
    s->pos[0] = g->cx + g->radius * cosf(t);
    s->pos[1] = g->cy + g->radius * sinf(t);
    s->pos[2] = g->cz;
    s->vel[0] = -g->radius * w * sinf(t);
    s->vel[1] = g->radius * w * cosf(t);
    s->heading = atan2f(s->vel[1], s->vel[0]);
    if (g_car_model) {
        s->flags |= NGM_FLAG_IN_VEHICLE;
        s->vehicle_model = g_car_model;
        s->seat = NGM_SEAT_DRIVER;
    } else if (g_ride_owner) {
        s->flags |= NGM_FLAG_IN_VEHICLE;
        s->vehicle_owner = (uint16_t)g_ride_owner;
        s->seat = (int8_t)g_ride_seat;
    }
    return 1;
}

static int sim_remote_spawn(void *u, uint16_t id, const char *name, uint8_t platform, const ngm_player_state *s) {
    sim *g = (sim *)u;
    g->spawned_total++;
    printf("[spawn]   #%u %s (%s) at %.1f %.1f %.1f\n", id, name, ngm_platform_name(platform), s->pos[0], s->pos[1], s->pos[2]);
    fflush(stdout);
    return 0;
}

static void sim_remote_update(void *u, uint16_t id, const ngm_player_state *s) {
    (void)u;
    if (!g_verbose) return;
    if (s->flags & NGM_FLAG_IN_VEHICLE)
        printf("[update]  #%u %.1f %.1f %.1f in vehicle %016llx owner %u seat %d\n", id, s->pos[0], s->pos[1], s->pos[2],
               (unsigned long long)s->vehicle_model, s->vehicle_owner, s->seat);
    else
        printf("[update]  #%u %.1f %.1f %.1f\n", id, s->pos[0], s->pos[1], s->pos[2]);
}

static void sim_remote_despawn(void *u, uint16_t id) {
    (void)u;
    printf("[despawn] #%u\n", id);
    fflush(stdout);
}

static void sim_notify(void *u, const char *msg) {
    (void)u;
    printf("[notice] %s\n", msg);
    fflush(stdout);
}

static uint8_t parse_platform(const char *s) {
    if (!strcmp(s, "ps5")) return NGM_PLATFORM_PS5;
    if (!strcmp(s, "xbox")) return NGM_PLATFORM_XBOX_SERIES;
    if (!strcmp(s, "pc")) return NGM_PLATFORM_PC;
    return NGM_PLATFORM_UNKNOWN;
}

static ngm_client *make_client(sim *g, const char *name, uint8_t platform) {
    ngm_game_api api;
    ngm_client_config cfg;
    unsigned h = 0;
    const char *p;
    memset(&api, 0, sizeof(api));
    api.user = g;
    api.get_local_state = sim_get_local_state;
    api.remote_spawn = sim_remote_spawn;
    api.remote_update = sim_remote_update;
    api.remote_despawn = sim_remote_despawn;
    api.notify = sim_notify;
    memset(&cfg, 0, sizeof(cfg));
    cfg.platform = platform;
    cfg.game_version = 1;
    snprintf(cfg.name, sizeof(cfg.name), "%s", name);
    for (p = name; *p; p++) h = h * 31 + (unsigned char)*p;
    g->start = now_ms();
    g->cx = g_have_at ? g_at[0] : (float)(h % 200);
    g->cy = g_have_at ? g_at[1] : (float)((h / 200) % 200);
    g->cz = g_have_at ? g_at[2] : 30.0f;
    g->radius = g_radius;
    return ngm_client_create(&cfg, &api);
}

static int cmd_query(const char *address) {
    static ngm_server_list list;
    const ngm_server_entry *e;
    uint64_t deadline;
    ngm_serverlist_init(&list);
    if (ngm_serverlist_add(&list, address) < 0) {
        fprintf(stderr, "Invalid address: %s\n", address);
        return 2;
    }
    ngm_serverlist_refresh(&list, now_ms());
    deadline = now_ms() + 5000;
    while (list.entries[0].status == NGM_SRV_QUERYING && now_ms() < deadline) {
        ngm_serverlist_update(&list, now_ms());
        sleep_ms(10);
    }
    e = &list.entries[0];
    if (e->status != NGM_SRV_ONLINE) {
        printf("%s:%u is not reachable\n", e->host, (unsigned)e->port);
        ngm_serverlist_close(&list);
        return 1;
    }
    printf("Name:        %s\nDescription: %s\nPlayers:     %u/%u\nPing:        %d ms\nGame version:%u\nPlatforms:   %s%s%s\n",
           e->name, e->description, (unsigned)e->players, (unsigned)e->max_players, e->ping_ms, (unsigned)e->game_version,
           (e->platform_mask & (1 << NGM_PLATFORM_PS5)) ? "PS5 " : "", (e->platform_mask & (1 << NGM_PLATFORM_XBOX_SERIES)) ? "Xbox " : "",
           (e->platform_mask & (1 << NGM_PLATFORM_PC)) ? "PC" : "");
    ngm_serverlist_close(&list);
    return 0;
}

static int cmd_join(const char *address, const char *name, int seconds, int expect, uint8_t platform) {
    sim g;
    char host[NGM_MAX_HOST_LEN + 1];
    uint16_t port;
    ngm_client *c;
    uint64_t end;
    int i, ok;
    memset(&g, 0, sizeof(g));
    if (ngm_parse_address(address, host, sizeof(host), &port) != NGM_OK) {
        fprintf(stderr, "Invalid address: %s\n", address);
        return 2;
    }
    c = make_client(&g, name, platform);
    if (!c) {
        fprintf(stderr, "Invalid name: %s\n", name);
        return 2;
    }
    if (ngm_client_connect(c, host, port, now_ms()) != NGM_OK) {
        fprintf(stderr, "Error: %s\n", ngm_client_last_error(c));
        ngm_client_destroy(c);
        return 1;
    }
    end = now_ms() + (uint64_t)seconds * 1000u;
    while (now_ms() < end) {
        ngm_client_update(c, now_ms());
        if (ngm_client_state(c) == NGM_CONN_DISCONNECTED) break;
        sleep_ms(10);
    }
    ok = ngm_client_state(c) == NGM_CONN_CONNECTED;
    printf("Status: %s, player id %u, ping %d ms, visible players: %d\n", ok ? "connected" : ngm_client_last_error(c),
           ngm_client_player_id(c), ngm_client_ping_ms(c), ngm_client_remote_count(c));
    for (i = 0; i < ngm_client_remote_count(c); i++) {
        ngm_remote_info r;
        if (ngm_client_remote(c, i, &r) == NGM_OK)
            printf("  #%u %-20s %-4s %s\n", r.id, r.name, ngm_platform_name(r.platform), r.spawned ? "visible" : "waiting");
    }
    ok = ok && g.spawned_total >= expect;
    ngm_client_destroy(c);
    return ok ? 0 : 1;
}

static void print_view(ngm_menu *m, const char *step) {
    ngm_menu_view v;
    int i;
    ngm_menu_view_get(m, &v);
    printf("\n--- %s ---\n", step);
    if (!v.visible) {
        printf("(menu closed – player is in the world)\n");
        return;
    }
    printf("%s\n", v.title);
    for (i = 0; i < v.count; i++) printf(" %s %s\n", i == v.selected ? ">" : " ", v.lines[i]);
    if (v.status && *v.status) printf(" [%s]\n", v.status);
    if (v.wants_text) printf(" (keyboard: %s)\n", v.text_prompt);
    fflush(stdout);
}

static void pump(ngm_menu *m, unsigned ms) {
    uint64_t end = now_ms() + ms;
    while (now_ms() < end) {
        ngm_menu_update(m, now_ms());
        sleep_ms(10);
    }
}

static int cmd_menu(const char *address, const char *name) {
    sim g;
    const char *path = "ngm-sim-servers.txt";
    ngm_client *c;
    ngm_menu *m;
    int ok;
    memset(&g, 0, sizeof(g));
    remove(path);
    c = make_client(&g, name, NGM_PLATFORM_PS5);
    if (!c) return 2;
    m = ngm_menu_create(c, path);
    if (!m) return 2;

    ngm_menu_open(m, now_ms());
    print_view(m, "Main menu → \"Online Mode\"");
    ngm_menu_input(m, NGM_IN_ACCEPT, now_ms());
    print_view(m, "\"+ Add server\"");
    ngm_menu_text(m, address, now_ms());
    pump(m, 800);
    print_view(m, "Address entered");
    ngm_menu_input(m, NGM_IN_ACCEPT, now_ms());
    print_view(m, "Server selected");
    pump(m, 1500);
    print_view(m, "After connecting");
    ok = ngm_client_state(c) == NGM_CONN_CONNECTED;
    pump(m, 2500);
    ngm_menu_open(m, now_ms());
    print_view(m, "Pause menu → \"Online Mode\"");
    ngm_menu_input(m, NGM_IN_DOWN, now_ms());
    ngm_menu_input(m, NGM_IN_ACCEPT, now_ms());
    pump(m, 300);
    print_view(m, "\"Leave server\"");

    ngm_menu_destroy(m);
    ngm_client_destroy(c);
    remove(path);
    return ok ? 0 : 1;
}

static void usage(void) {
    fprintf(stderr,
            "NextGenM desktop simulator\n"
            "  ngm-sim query <address>\n"
            "  ngm-sim join  <address> <name> [--seconds N] [--expect N] [--platform ps5|xbox|pc] [--verbose]\n"
            "                [--at X Y Z] [--radius R] [--speed M/S]\n"
            "                [--car MODEL_HEX | --ride OWNER_ID SEAT]   drive a vehicle / ride in someone's\n"
            "  ngm-sim menu  <address> <name>\n");
}

int main(int argc, char **argv) {
    int rc, i, seconds = 10, expect = 0;
    uint8_t platform = NGM_PLATFORM_PC;
    if (argc < 3) { usage(); return 2; }
    if (ngm_net_init() != NGM_OK) { fprintf(stderr, "Network init failed\n"); return 1; }
    setvbuf(stdout, NULL, _IOLBF, 0);

    if (!strcmp(argv[1], "query")) {
        rc = cmd_query(argv[2]);
    } else if (!strcmp(argv[1], "join") && argc >= 4) {
        for (i = 4; i < argc; i++) {
            if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atoi(argv[++i]);
            else if (!strcmp(argv[i], "--expect") && i + 1 < argc) expect = atoi(argv[++i]);
            else if (!strcmp(argv[i], "--platform") && i + 1 < argc) platform = parse_platform(argv[++i]);
            else if (!strcmp(argv[i], "--verbose")) g_verbose = 1;
            else if (!strcmp(argv[i], "--at") && i + 3 < argc) {
                g_at[0] = (float)atof(argv[i + 1]);
                g_at[1] = (float)atof(argv[i + 2]);
                g_at[2] = (float)atof(argv[i + 3]);
                g_have_at = 1;
                i += 3;
            } else if (!strcmp(argv[i], "--radius") && i + 1 < argc) g_radius = (float)atof(argv[++i]);
            else if (!strcmp(argv[i], "--speed") && i + 1 < argc) g_speed = (float)atof(argv[++i]);
            else if (!strcmp(argv[i], "--car") && i + 1 < argc) g_car_model = strtoull(argv[++i], NULL, 16);
            else if (!strcmp(argv[i], "--ride") && i + 2 < argc) {
                g_ride_owner = atoi(argv[i + 1]);
                g_ride_seat = atoi(argv[i + 2]);
                i += 2;
            }
            else { usage(); return 2; }
        }
        if (seconds <= 0 || seconds > 3600 || platform == NGM_PLATFORM_UNKNOWN || !(g_radius >= 0.5f && g_radius <= 1000.0f) ||
            !(g_speed > 0.0f && g_speed <= 100.0f) || (g_car_model && g_ride_owner) || g_ride_owner < 0 ||
            g_ride_owner > 65535 || g_ride_seat < -1 || g_ride_seat > 15) {
            usage();
            return 2;
        }
        rc = cmd_join(argv[2], argv[3], seconds, expect, platform);
    } else if (!strcmp(argv[1], "menu") && argc >= 4) {
        rc = cmd_menu(argv[2], argv[3]);
    } else {
        usage();
        rc = 2;
    }
    ngm_net_shutdown();
    return rc;
}
