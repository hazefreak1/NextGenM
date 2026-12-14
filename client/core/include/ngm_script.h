/* Client scripts: runs the client_script / shared_script files of a modded
 * server's resources in Lua 5.4 (client/vendor/lua), with a FiveM-like
 * client API (see docs/SCRIPTING.md, "Client scripts").
 *
 * Each resource gets its own Lua state with only the safe libraries (no io,
 * os, file loading); a call longer than 2 s is stopped and a state may use
 * at most 64 MiB. Scripts reach the game only through ngm_game_api and the
 * server only through events. */
#ifndef NGM_SCRIPT_H
#define NGM_SCRIPT_H

#include "ngm_game.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ngm_script ngm_script;

/* What the script host needs from the client. */
typedef struct ngm_script_env {
    void *user;
    /* TriggerServerEvent */
    int (*send_event)(void *user, const char *name, const uint8_t *args, size_t len);
    /* Local path of a downloaded resource file (LoadResourceFile). */
    int (*file_path)(void *user, const char *resource, const char *path, char *out, size_t cap);
    /* Our id on the server. */
    uint16_t (*server_id)(void *user);
    /* Ids of the other players (at most max); returns the count. */
    int (*players)(void *user, uint16_t *ids, int max);
    /* Name of a player id, NULL if unknown. */
    const char *(*player_name)(void *user, uint16_t id);
    /* A chat line / "/command" to the server (ExecuteCommand without a local command). */
    int (*send_chat)(void *user, const char *text);
    /* Last known state of a player id (also our own); 0 if unknown. */
    int (*player_state)(void *user, uint16_t id, ngm_player_state *out);
} ngm_script_env;

#define NGM_SCRIPT_MAX_RESOURCES 32

ngm_script *ngm_script_create(const ngm_game_api *game, const ngm_script_env *env);
void ngm_script_destroy(ngm_script *s);

/* Runs one script file of a resource (its Lua state is made on first use).
 * Returns 0, or < 0 if it could not be loaded or failed (logged). */
int ngm_script_load(ngm_script *s, const char *resource, const char *path, const char *code, size_t len);
/* Sends onClientResourceStart(name) for every loaded resource. */
void ngm_script_started(ngm_script *s);
/* An event from the server (TriggerClientEvent). Only handlers of events a
 * script registered with RegisterNetEvent run. Returns 1 if one did. */
int ngm_script_server_event(ngm_script *s, const char *name, const uint8_t *args, size_t len);
/* A command line without the '/' ("tp 1 2 3"): runs a command a client
 * script registered (RegisterCommand). Returns 1 if one did, 0 if none has
 * this name (then it is the server's). */
int ngm_script_command(ngm_script *s, const char *line);
/* Resumes threads and timers; call every update. */
void ngm_script_tick(ngm_script *s, uint64_t now_ms);
/* Number of resources with scripts. */
int ngm_script_resources(const ngm_script *s);

#ifdef __cplusplus
}
#endif
#endif
