/* NextGenM PS5 payload entry point.
 *
 * Runs the network side of NextGenM on its own thread. Load it with a payload
 * loader on a jailbroken PS5 while the game runs.
 *
 * Until the game hooks exist (game_ps5.c), you can test networking from the
 * console: put a server address into /data/nextgenm/autoconnect.txt and the
 * payload joins that server on start (you appear in the server's player list
 * and the log shows other players). */
#include "game_ps5.h"
#include "gta6_ped.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define NGM_DATA_DIR "/data/nextgenm"
#define NGM_SERVERS_FILE NGM_DATA_DIR "/servers.txt"
#define NGM_AUTOCONNECT_FILE NGM_DATA_DIR "/autoconnect.txt"
#define NGM_NAME_FILE NGM_DATA_DIR "/name.txt"
#define NGM_LOG_FILE NGM_DATA_DIR "/client.log" /* readable over FTP; new each start */
#define NGM_PID_FILE NGM_DATA_DIR "/client.pid" /* lets tools stop this payload */


static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

/* While a ped or vehicle is being created (seconds at worst) the server
   must still hear from us. */
static void keep_alive(void *client) { ngm_client_keepalive((ngm_client *)client, now_ms()); }

static void read_line(const char *path, char *out, size_t cap) {
    FILE *f = fopen(path, "r");
    out[0] = 0;
    if (!f) return;
    if (fgets(out, (int)cap, f)) out[strcspn(out, "\r\n")] = 0;
    fclose(f);
}

static void autoconnect_try(ngm_client *client, const char *address) {
    char host[NGM_MAX_HOST_LEN + 1];
    uint16_t port;
    if (ngm_parse_address(address, host, sizeof(host), &port) == NGM_OK &&
        ngm_client_connect(client, host, port, now_ms()) == NGM_OK)
        printf("[NextGenM] autoconnect to %s:%u\n", host, (unsigned)port);
    else
        printf("[NextGenM] autoconnect.txt: %s\n", ngm_client_last_error(client));
}

int main(void) {
    ngm_game_api api;
    ngm_client_config cfg;
    ngm_client *client;
    ngm_menu *menu;
    char autoconnect[300];
    int hooks;

    mkdir(NGM_DATA_DIR, 0755);
    if (freopen(NGM_LOG_FILE, "w", stdout)) setvbuf(stdout, NULL, _IOLBF, 0); /* no console log on PS5 */
    {
        FILE *f = fopen(NGM_PID_FILE, "w");
        if (f) {
            fprintf(f, "%d\n", (int)getpid());
            fclose(f);
        }
    }
    if (ngm_net_init() != NGM_OK) {
        printf("[NextGenM] network not available\n");
        return 1;
    }

    memset(&cfg, 0, sizeof(cfg));
    cfg.platform = NGM_PLATFORM_PS5;
    cfg.game_version = ps5_game_version(); /* 0 if the game is not running yet */
    read_line(NGM_NAME_FILE, cfg.name, sizeof(cfg.name));
    if (!ngm_name_is_valid(cfg.name)) snprintf(cfg.name, sizeof(cfg.name), "PS5-Player");

    ps5_game_api(&api);
    client = ngm_client_create(&cfg, &api);
    menu = client ? ngm_menu_create(client, NGM_SERVERS_FILE) : NULL;
    if (!menu) {
        printf("[NextGenM] start failed\n");
        return 1;
    }
    gta6_set_idle(keep_alive, client);

    hooks = ps5_game_install_hooks(menu);
    printf("[NextGenM] loaded as \"%s\", game menu hooks: %s\n", cfg.name,
           hooks == NGM_OK ? "active" : "not yet (autoconnect only)");

    read_line(NGM_AUTOCONNECT_FILE, autoconnect, sizeof(autoconnect));
    if (autoconnect[0]) autoconnect_try(client, autoconnect);

    for (;;) {
        uint64_t t = now_ms();
        static uint64_t last_try;
        /* autoconnect: connect again after a lost connection (e.g. a game restart) */
        if (autoconnect[0] && ngm_client_state(client) == NGM_CONN_DISCONNECTED && t - last_try >= 10000) {
            last_try = t;
            autoconnect_try(client, autoconnect);
        }
        ps5_game_poll(menu, t);
        ngm_menu_update(menu, t);
        ps5_game_set_player_id(ngm_client_player_id(client));
        usleep(10 * 1000);
    }
    /* not reached: the payload lives as long as the game process */
}
