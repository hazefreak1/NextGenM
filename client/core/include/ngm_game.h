/* The interface every platform port implements (PS5, later Xbox/PC).
 *
 * The client core never touches game memory itself. Everything that depends
 * on a specific game build – reading the local player, creating characters
 * for other players, showing text – goes through this table. A new platform
 * only has to fill it in; protocol, menu and server stay identical, which is
 * what makes crossplay possible.
 *
 * Everything after `notify` is optional (NULL = not supported): what a port
 * cannot do yet is simply skipped, and server scripts still work. */
#ifndef NGM_GAME_H
#define NGM_GAME_H

#include "ngm_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ngm_game_api {
    void *user;

    /* Fills *out with the local player's world state. Returns 1 if the
     * player currently exists in the world, 0 otherwise (loading, menus). */
    int (*get_local_state)(void *user, ngm_player_state *out);

    /* Creates a visible character for another player. `model` is the
     * character model a server script chose (0 = the port's default).
     * Returns 0 on success; if it fails, the core retries on the next snapshot.
     * When a script changes the model later, the core despawns and spawns again. */
    int (*remote_spawn)(void *user, uint16_t id, const char *name, uint8_t platform, uint64_t model,
                        const ngm_player_state *s);

    /* New network state for a spawned remote player (about tick_rate per second).
     * The port should interpolate between updates for smooth movement. */
    void (*remote_update)(void *user, uint16_t id, const ngm_player_state *s);

    /* Removes the character of a remote player. */
    void (*remote_despawn)(void *user, uint16_t id);

    /* Optional: short on-screen notification. May be NULL. */
    void (*notify)(void *user, const char *msg);

    /* ---- optional, server features (protocol v3) ---- */

    /* A chat line. from = player id, 0 = the server. Without it the core
     * shows "author: text" through notify. */
    void (*chat)(void *user, uint16_t from, const char *author, const char *text);

    /* Built-in client event "ngm:teleport": move the local player (and its
     * vehicle). heading is NAN to keep the current one. Returns 0 on success. */
    int (*teleport)(void *user, const float pos[3], float heading);

    /* Built-in client event "ngm:spawnVehicle": a vehicle of this model next
     * to the local player, with the player in the driver seat. */
    int (*spawn_vehicle)(void *user, uint64_t model);

    /* Any other event a server script sent (TriggerClientEvent). The
     * arguments can be read with ngm_args_open (ngm_value.h). */
    void (*server_event)(void *user, const char *name, const uint8_t *args, size_t args_len);

    /* A resource file is downloaded and checked (or was in the cache):
     * local_path is where it lies. */
    void (*file_ready)(void *user, const char *resource, const char *path, const char *local_path);
} ngm_game_api;

#ifdef __cplusplus
}
#endif
#endif
