#include "ngm_ipc.h"

#include "ngm_serverlist.h"

#include <stdio.h>
#include <string.h>

ngm_ipc_cmd ngm_ipc_parse(const char *line, ngm_ipc_join *join) {
    char cmd[16], host[NGM_MAX_HOST_LEN + 2], extra[2];
    unsigned port = 0;
    int n;
    if (!line) return NGM_IPC_BAD;
    n = sscanf(line, "%15s %254s %u %1s", cmd, host, &port, extra);
    if (n == 1 && !strcmp(cmd, "status")) return NGM_IPC_STATUS;
    if (n == 1 && !strcmp(cmd, "leave")) return NGM_IPC_LEAVE;
    if (n == 3 && !strcmp(cmd, "join") && join && port >= 1 && port <= 65535 && strlen(host) <= NGM_MAX_HOST_LEN) {
        uint16_t p;
        /* the host must pass the same check as a typed address */
        if (ngm_parse_address(host, join->host, sizeof(join->host), &p) != NGM_OK) return NGM_IPC_BAD;
        join->port = (uint16_t)port;
        return NGM_IPC_JOIN;
    }
    return NGM_IPC_BAD;
}

size_t ngm_ipc_status(const ngm_client *c, int game_running, char *out, size_t cap) {
    ngm_download_info d;
    const char *text = "";
    char clean[128];
    size_t i;
    int n;
    memset(&d, 0, sizeof(d));
    if (c) {
        ngm_client_downloads(c, &d);
        text = ngm_client_state(c) == NGM_CONN_DISCONNECTED ? ngm_client_last_error(c) : ngm_client_server_name(c);
    }
    snprintf(clean, sizeof(clean), "%s", text ? text : "");
    for (i = 0; clean[i]; i++)
        if (clean[i] == '\n' || clean[i] == '\r') clean[i] = ' '; /* one answer = one line */
    n = snprintf(out, cap, "status %d %d %d %d %llu %llu %d %s\n", c ? (int)ngm_client_state(c) : 0, game_running ? 1 : 0,
                 d.files_done, d.files_total, (unsigned long long)d.bytes_done, (unsigned long long)d.bytes_total,
                 d.ready ? 1 : 0, clean);
    if (n < 0) return 0;
    return (size_t)n < cap ? (size_t)n : cap - 1;
}
