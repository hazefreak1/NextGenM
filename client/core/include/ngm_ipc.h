/* Line protocol between the NextGenM launcher app and the payload, over TCP
 * on 127.0.0.1:NGM_IPC_PORT. One command per line, one answer line each:
 *
 *   status              -> "status <conn> <game> <files_done> <files_total>
 *                           <bytes_done> <bytes_total> <ready> <text>"
 *   join <host> <port>  -> "ok" | "err <text>": connect now (files download
 *                           before the game runs), then start GTA VI
 *   leave               -> "ok": disconnect, do not start the game
 *
 * conn: 0 disconnected, 1 connecting, 2 connected. game: 1 while GTA VI runs.
 * ready: 1 once every file is there. text: the last error or the server name.
 */
#ifndef NGM_IPC_H
#define NGM_IPC_H

#include <stddef.h>
#include <stdint.h>

#include "ngm_client.h"
#include "ngm_serverlist.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NGM_IPC_PORT 27461
#define NGM_IPC_LINE_MAX 512

typedef enum ngm_ipc_cmd { NGM_IPC_BAD = 0, NGM_IPC_STATUS, NGM_IPC_JOIN, NGM_IPC_LEAVE } ngm_ipc_cmd;

typedef struct ngm_ipc_join {
    char host[NGM_MAX_HOST_LEN + 1];
    uint16_t port;
} ngm_ipc_join;

/* Parses one line (without or with its trailing newline). */
ngm_ipc_cmd ngm_ipc_parse(const char *line, ngm_ipc_join *join);
/* The answer to "status", newline included. Returns its length. */
size_t ngm_ipc_status(const ngm_client *c, int game_running, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
