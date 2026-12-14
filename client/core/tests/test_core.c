/* Unit tests for the C client core (no network needed). */
#include "ngm_menu.h"
#include "ngm_loco.h"
#include "ngm_drive.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void test_wire_layout(void) {
    /* Same bytes as protocol/src/lib.rs::wire_layout_is_stable */
    const uint8_t expect[] = {'N', 'G', NGM_PROTOCOL_VERSION, 0x01, 1, 4, 3, 2, 1, 0xDD, 0xCC, 0xBB, 0xAA, 2, 'a', 'b'};
    /* Vehicle block, same bytes as the Rust test: model, owner 7, seat -1, pitch 0.25, roll -0.5 */
    const uint8_t veh[] = {0x92, 0x70, 0x9F, 0x7E, 0xC3, 0xDB, 0x57, 0x1A, 7, 0, 0xFF,
                           0x00, 0x00, 0x80, 0x3E, 0x00, 0x00, 0x00, 0xBF};
    uint8_t buf[64], snap[128];
    ngm_player_state s = {{1, 2, 3}, 1.5f, {0.1f, 0.2f, 0.3f}, 3, 0x1A57DBC37E9F7092ull, 7, -1, 0.25f, -0.5f};
    ngm_packet *p = (ngm_packet *)malloc(sizeof(*p));
    int n = ngm_encode_hello(buf, sizeof(buf), NGM_PLATFORM_PS5, 0x01020304, 0xAABBCCDD, "ab");
    CHECK(n == (int)sizeof(expect));
    CHECK(memcmp(buf, expect, sizeof(expect)) == 0);
    n = ngm_encode_state(buf, sizeof(buf), 1, 2, &s);
    CHECK(n == NGM_HEADER_LEN + 8 + NGM_PLAYER_STATE_WIRE_LEN);
    CHECK(n == (int)sizeof(buf) - 4 && memcmp(buf + n - sizeof(veh), veh, sizeof(veh)) == 0);
    /* The same state inside a SNAPSHOT decodes back to every field. */
    {
        const uint8_t head[] = {'N', 'G', NGM_PROTOCOL_VERSION, 0x11, 9, 0, 0, 0, 1, 5, 0};
        memcpy(snap, head, sizeof(head));
        memcpy(snap + sizeof(head), buf + NGM_HEADER_LEN + 8, NGM_PLAYER_STATE_WIRE_LEN);
        CHECK(ngm_decode(snap, sizeof(head) + NGM_PLAYER_STATE_WIRE_LEN, p, NULL) == NGM_OK);
        CHECK(p->u.snapshot.count == 1 && p->u.snapshot.entries[0].player_id == 5);
        CHECK(p->u.snapshot.entries[0].state.vehicle_model == 0x1A57DBC37E9F7092ull);
        CHECK(p->u.snapshot.entries[0].state.vehicle_owner == 7 && p->u.snapshot.entries[0].state.seat == -1);
        CHECK(p->u.snapshot.entries[0].state.pitch == 0.25f && p->u.snapshot.entries[0].state.roll == -0.5f);
    }
    CHECK(ngm_encode_hello(buf, 5, NGM_PLATFORM_PS5, 0, 0, "ab") == NGM_ERR_SPACE);
    free(p);
}

static void test_decode(void) {
    /* WELCOME nonce=42 id=3 token=0xDEADBEEF tick=20 max=32 name="Test" */
    const uint8_t welcome[] = {'N', 'G', NGM_PROTOCOL_VERSION, 0x02, 42, 0, 0, 0, 3, 0, 0xEF, 0xBE, 0xAD, 0xDE, 20, 0, 32, 0, 4, 'T', 'e', 's', 't'};
    ngm_packet *p = (ngm_packet *)malloc(sizeof(*p));
    uint8_t v = 0;
    size_t i;
    CHECK(ngm_decode(welcome, sizeof(welcome), p, NULL) == NGM_OK);
    CHECK(p->type == NGM_PKT_WELCOME && p->u.welcome.client_nonce == 42 && p->u.welcome.player_id == 3);
    CHECK(p->u.welcome.session_token == 0xDEADBEEFu && p->u.welcome.tick_rate == 20);
    CHECK(strcmp(p->u.welcome.server_name, "Test") == 0);
    for (i = 0; i < sizeof(welcome); i++) CHECK(ngm_decode(welcome, i, p, NULL) < 0); /* truncation */
    {
        uint8_t longer[sizeof(welcome) + 1];
        memcpy(longer, welcome, sizeof(welcome));
        longer[sizeof(welcome)] = 0;
        CHECK(ngm_decode(longer, sizeof(longer), p, NULL) == NGM_ERR_TRAILING);
        longer[2] = 9;
        CHECK(ngm_decode(longer, sizeof(longer), p, &v) == NGM_ERR_VERSION && v == 9);
        longer[0] = 'X';
        CHECK(ngm_decode(longer, sizeof(longer), p, NULL) == NGM_ERR_MAGIC);
    }
    {
        /* SNAPSHOT with an absurd count must be rejected */
        const uint8_t snap[] = {'N', 'G', NGM_PROTOCOL_VERSION, 0x11, 0, 0, 0, 0, 200};
        CHECK(ngm_decode(snap, sizeof(snap), p, NULL) == NGM_ERR_COUNT);
        /* ROSTER name longer than 32 bytes */
        uint8_t ro[64] = {'N', 'G', NGM_PROTOCOL_VERSION, 0x12, 1, 1, 0, 1, 33};
        memset(ro + 9, 'x', 33);
        CHECK(ngm_decode(ro, 9 + 33, p, NULL) == NGM_ERR_STRING);
    }
    free(p);
}

static void test_validation(void) {
    ngm_player_state s;
    memset(&s, 0, sizeof(s));
    CHECK(ngm_name_is_valid("Lucia"));
    CHECK(!ngm_name_is_valid(""));
    CHECK(!ngm_name_is_valid("   "));
    CHECK(!ngm_name_is_valid("a\tb"));
    CHECK(!ngm_name_is_valid("123456789012345678901234567890123"));
    CHECK(ngm_state_is_valid(&s));
    s.pos[0] = NAN;
    CHECK(!ngm_state_is_valid(&s));
    s.pos[0] = 200000.0f;
    CHECK(!ngm_state_is_valid(&s));
}

static void test_parse_address(void) {
    char host[256];
    uint16_t port;
    CHECK(ngm_parse_address("play.example.com", host, sizeof(host), &port) == NGM_OK && strcmp(host, "play.example.com") == 0 && port == NGM_DEFAULT_PORT);
    CHECK(ngm_parse_address("  203.0.113.5:30000 ", host, sizeof(host), &port) == NGM_OK && strcmp(host, "203.0.113.5") == 0 && port == 30000);
    CHECK(ngm_parse_address("Server.Example.COM:1", host, sizeof(host), &port) == NGM_OK && strcmp(host, "server.example.com") == 0 && port == 1);
    CHECK(ngm_parse_address("[::1]:27451", host, sizeof(host), &port) == NGM_OK && strcmp(host, "::1") == 0 && port == 27451);
    CHECK(ngm_parse_address("2001:db8::1", host, sizeof(host), &port) == NGM_OK && port == NGM_DEFAULT_PORT);
    CHECK(ngm_parse_address("", host, sizeof(host), &port) != NGM_OK);
    CHECK(ngm_parse_address("host:0", host, sizeof(host), &port) != NGM_OK);
    CHECK(ngm_parse_address("host:70000", host, sizeof(host), &port) != NGM_OK);
    CHECK(ngm_parse_address("host:12a", host, sizeof(host), &port) != NGM_OK);
    CHECK(ngm_parse_address("bad host", host, sizeof(host), &port) != NGM_OK);
    CHECK(ngm_parse_address("evil/../x", host, sizeof(host), &port) != NGM_OK);
    CHECK(ngm_parse_address("[::1", host, sizeof(host), &port) != NGM_OK);
    CHECK(ngm_parse_address("-host", host, sizeof(host), &port) != NGM_OK);
}

static void test_serverlist_persistence(void) {
    static ngm_server_list a, b;
    const char *path = "ngm_test_servers.txt";
    ngm_serverlist_init(&a);
    CHECK(ngm_serverlist_add(&a, "one.example.com") == 0);
    CHECK(ngm_serverlist_add(&a, "10.0.0.2:30000") == 1);
    CHECK(ngm_serverlist_add(&a, "ONE.example.com:27450") == 0); /* duplicate */
    CHECK(ngm_serverlist_add(&a, "[::1]:5") == 2);
    CHECK(ngm_serverlist_add(&a, "bad host") < 0);
    CHECK(a.count == 3);
    CHECK(ngm_serverlist_save(&a, path) == NGM_OK);
    ngm_serverlist_init(&b);
    CHECK(ngm_serverlist_load(&b, path) == NGM_OK);
    CHECK(b.count == 3);
    CHECK(strcmp(b.entries[2].host, "::1") == 0 && b.entries[2].port == 5);
    CHECK(ngm_serverlist_remove(&b, 0) == NGM_OK && b.count == 2 && strcmp(b.entries[0].host, "10.0.0.2") == 0);
    CHECK(ngm_serverlist_remove(&b, 5) != NGM_OK);
    remove(path);
    ngm_serverlist_init(&b);
    CHECK(ngm_serverlist_load(&b, "does-not-exist.txt") == NGM_OK && b.count == 0);
}

static int fake_state(void *u, ngm_player_state *s) { (void)u; memset(s, 0, sizeof(*s)); return 1; }

static void test_menu_flow(void) {
    const char *path = "ngm_test_menu.txt";
    ngm_game_api api;
    ngm_client_config cfg;
    ngm_client *c;
    ngm_menu *m;
    ngm_menu_view v;
    remove(path);
    memset(&api, 0, sizeof(api));
    api.get_local_state = fake_state;
    memset(&cfg, 0, sizeof(cfg));
    cfg.platform = NGM_PLATFORM_PS5;
    snprintf(cfg.name, sizeof(cfg.name), "Tester");
    CHECK(ngm_client_create(&cfg, NULL) == NULL);
    c = ngm_client_create(&cfg, &api);
    CHECK(c != NULL);
    m = ngm_menu_create(c, path);
    CHECK(m != NULL);

    ngm_menu_view_get(m, &v);
    CHECK(!v.visible);
    ngm_menu_open(m, 1000);
    ngm_menu_view_get(m, &v);
    CHECK(v.visible && v.count == 2 && v.selected == 0); /* "+ Add server", "Back" */

    ngm_menu_input(m, NGM_IN_ACCEPT, 1000);
    ngm_menu_view_get(m, &v);
    CHECK(v.wants_text);
    ngm_menu_text(m, "not a host!", 1000);
    ngm_menu_view_get(m, &v);
    CHECK(!v.wants_text && v.count == 2 && strstr(v.status, "Invalid address") != NULL);

    ngm_menu_input(m, NGM_IN_ACCEPT, 1000);
    ngm_menu_text(m, "127.0.0.1:1", 1000);
    ngm_menu_view_get(m, &v);
    CHECK(v.count == 3 && v.selected == 1);
    CHECK(ngm_menu_servers(m)->count == 1);

    /* Up from the first entry wraps to "Back", which closes the menu. */
    ngm_menu_input(m, NGM_IN_UP, 1000);
    ngm_menu_input(m, NGM_IN_UP, 1000);
    ngm_menu_input(m, NGM_IN_ACCEPT, 1000);
    CHECK(ngm_menu_screen_get(m) == NGM_SCREEN_CLOSED);

    /* The list survives a restart */
    ngm_menu_destroy(m);
    m = ngm_menu_create(c, path);
    CHECK(ngm_menu_servers(m)->count == 1);
    ngm_menu_open(m, 2000);
    ngm_menu_input(m, NGM_IN_DOWN, 2000);
    ngm_menu_input(m, NGM_IN_SECONDARY, 2000);
    CHECK(ngm_menu_servers(m)->count == 0);

    /* keepalive: no effect without a connection, and NULL-safe */
    ngm_client_keepalive(NULL, 5000);
    ngm_client_keepalive(c, 5000);
    CHECK(ngm_client_state(c) == NGM_CONN_DISCONNECTED);

    ngm_menu_destroy(m);
    ngm_client_destroy(c);
    remove(path);
}

static void test_drive(void) {
    ngm_player_state s;
    ngm_drive_cmd c;
    float car[3] = {0, 0, 0};
    memset(&s, 0, sizeof(s));
    s.flags = NGM_FLAG_IN_VEHICLE;
    s.vehicle_model = 1;
    s.heading = 0.5f; s.pitch = 0.1f; s.roll = -0.2f;
    /* parked and in place: nothing to do */
    CHECK(ngm_drive_step(car, &s, 0, &c) == NGM_DRIVE_NONE);
    /* moving, in place: same velocity, rotation follows */
    s.vel[0] = 10;
    CHECK(ngm_drive_step(car, &s, 0, &c) == NGM_DRIVE_PUSH);
    CHECK(c.vel[0] == 10 && c.vel[1] == 0 && c.heading == 0.5f && c.pitch == 0.1f && c.roll == -0.2f);
    /* 1 m behind: pulled forward by NGM_DRIVE_PULL */
    s.pos[0] = 1;
    CHECK(ngm_drive_step(car, &s, 0, &c) == NGM_DRIVE_PUSH && fabsf(c.vel[0] - (10 + NGM_DRIVE_PULL)) < 1e-4f);
    /* the pull is capped */
    s.pos[0] = 5.9f;
    CHECK(ngm_drive_step(car, &s, 0, &c) == NGM_DRIVE_PUSH && fabsf(c.vel[0] - (10 + NGM_DRIVE_MAX_PULL)) < 1e-3f);
    /* dead reckoning: 0.3 s old at 10 m/s puts the target 3 m ahead */
    s.pos[0] = 0;
    CHECK(ngm_drive_step(car, &s, 0.3f, &c) == NGM_DRIVE_PUSH && fabsf(c.vel[0] - (10 + 3 * NGM_DRIVE_PULL)) < 1e-3f);
    /* age is capped: 10 s old is treated as NGM_DRIVE_MAX_AGE_S */
    CHECK(ngm_drive_step(car, &s, 10.0f, &c) == NGM_DRIVE_PUSH && fabsf(c.vel[0] - (10 + 5 * NGM_DRIVE_PULL * 0.8f)) < 1e-3f);
    /* far off: snap to the target */
    s.pos[1] = 7;
    CHECK(ngm_drive_step(car, &s, 0, &c) == NGM_DRIVE_SNAP && c.pos[1] == 7 && c.vel[0] == 10);
    /* parked but displaced: pulled back */
    s.vel[0] = 0; s.pos[1] = 0; s.pos[0] = 1;
    CHECK(ngm_drive_step(car, &s, 0, &c) == NGM_DRIVE_PUSH && c.vel[0] > 0);
    /* bad input */
    s.pitch = NAN;
    CHECK(ngm_drive_step(car, &s, 0, &c) == NGM_DRIVE_NONE);
    s.pitch = 0; car[2] = NAN;
    CHECK(ngm_drive_step(car, &s, 0, &c) == NGM_DRIVE_NONE);
    CHECK(ngm_drive_step(NULL, &s, 0, &c) == NGM_DRIVE_NONE && ngm_drive_step(car, NULL, 0, &c) == NGM_DRIVE_NONE);
}

static void test_loco(void) {
    ngm_loco l;
    ngm_loco_cmd c;
    ngm_player_state s;
    float ped[3] = {0, 0, 0};
    memset(&s, 0, sizeof(s));

    CHECK(ngm_loco_blend(0.0f) == 0.0f);
    CHECK(fabsf(ngm_loco_blend(NGM_LOCO_WALK_SPEED) - 1.0f) < 1e-5f);
    CHECK(fabsf(ngm_loco_blend(NGM_LOCO_RUN_SPEED) - 2.0f) < 1e-5f);
    CHECK(ngm_loco_blend(100.0f) == 3.0f);
    CHECK(ngm_loco_blend(3.2f) > 1.0f && ngm_loco_blend(3.2f) < 2.0f);

    /* standing next to the character, same heading: nothing to do */
    ngm_loco_reset(&l);
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 1000, &c) == NGM_LOCO_NONE);

    /* far away: snap to the player */
    s.pos[0] = 20.0f;
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 1000, &c) == NGM_LOCO_SNAP && c.target[0] == 20.0f);

    /* walking +x at 1.4 m/s: order aimed ahead, blend at least 1 */
    s.pos[0] = 1.0f;
    s.vel[0] = 1.4f;
    ngm_loco_reset(&l);
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 1000, &c) == NGM_LOCO_WALK);
    CHECK(c.target[0] > 1.0f && c.blend >= 1.0f && c.blend < 1.5f);
    /* same aim point soon after: no new order (no task spam) */
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 1050, &c) == NGM_LOCO_NONE);
    /* aim moved 2 m, but only 50 ms later: still wait */
    s.pos[0] = 3.0f;
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 1050, &c) == NGM_LOCO_NONE);
    /* after the minimum interval: renew */
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 1200, &c) == NGM_LOCO_WALK);
    /* refreshed at least once a second even without change */
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 2300, &c) == NGM_LOCO_WALK);

    /* dead reckoning: a 400 ms old sample is carried forward */
    ngm_loco_reset(&l);
    s.pos[0] = 0.0f;
    s.vel[0] = 2.0f;
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 400, 5000, &c) == NGM_LOCO_WALK);
    CHECK(fabsf(c.target[0] - (0.8f + 0.5f)) < 1e-4f);

    /* stopped 2 m away: walk there once, then wait */
    s.vel[0] = 0.0f;
    s.pos[0] = 2.0f;
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 6000, &c) == NGM_LOCO_WALK && c.blend == 1.0f);
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 6100, &c) == NGM_LOCO_NONE);

    /* standing on the spot, facing elsewhere: turn once */
    ngm_loco_reset(&l);
    s.pos[0] = 0.0f;
    s.heading = 1.5f;
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 7000, &c) == NGM_LOCO_TURN && c.heading == 1.5f);
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 7100, &c) == NGM_LOCO_NONE);
    /* angles wrap: -3.1 and 3.1 are close */
    s.heading = 3.1f;
    ngm_loco_reset(&l);
    CHECK(ngm_loco_step(&l, ped, -3.1f, &s, 0, 8000, &c) == NGM_LOCO_NONE);

    /* stuck: 3 m off and not moving for 2 s while the player walks: snap */
    ngm_loco_reset(&l);
    s.heading = 0.0f;
    s.pos[0] = 3.0f;
    s.pos[1] = 0.0f;
    s.vel[0] = 0.0f;
    s.vel[1] = 1.4f;
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 10000, &c) == NGM_LOCO_WALK);
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 11000, &c) != NGM_LOCO_SNAP);
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 12100, &c) == NGM_LOCO_SNAP);
    /* but a character that makes progress is left to walk */
    ngm_loco_reset(&l);
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 20000, &c) == NGM_LOCO_WALK);
    {
        float moved[3] = {1.0f, 0.0f, 0.0f};
        CHECK(ngm_loco_step(&l, moved, 0.0f, &s, 0, 22100, &c) != NGM_LOCO_SNAP);
    }

    /* broken input is ignored */
    s.pos[1] = NAN;
    CHECK(ngm_loco_step(&l, ped, 0.0f, &s, 0, 9000, &c) == NGM_LOCO_NONE);
}

int main(void) {
    if (ngm_net_init() != NGM_OK) return 2;
    test_wire_layout();
    test_decode();
    test_validation();
    test_parse_address();
    test_serverlist_persistence();
    test_menu_flow();
    test_loco();
    test_drive();
    ngm_net_shutdown();
    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("All C core tests passed\n");
    return 0;
}
