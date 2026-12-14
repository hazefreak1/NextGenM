#include "ngm_menu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct ngm_menu {
    ngm_client *client;
    ngm_server_list servers;
    char path[256];
    ngm_menu_screen screen;
    int selected;
    char status[320];
    char title[96];
    char lines[NGM_MENU_MAX_LINES][NGM_MENU_LINE_LEN];
    int line_count;
    char detail[NGM_MAX_STR + 128];
    /* ACCOUNT screen: step 0 = choose, 1 = name, 2 = password, 3 = repeat (create) */
    int acc_step, acc_create;
    char acc_name[NGM_MAX_NAME_LEN + 1];
    char acc_pw[128];
    /* 1-based server entry whose join stopped because its key changed:
       pressing accept on it once more trusts the new key */
    int key_warning;
};

/* ACCOUNT screen: 0 = Log in, 1 = Create account, 2 = Leave server. */
#define ACCOUNT_LINES 3

static void acc_clear(ngm_menu *m) {
    memset(m->acc_pw, 0, sizeof(m->acc_pw)); /* do not keep the password around */
    m->acc_step = 0;
}

/* SESSION screen: 0 = Resume, 1 = Chat, 2 = Leave server. */
#define SESSION_LINES 3

/* SERVERS screen layout: 0 = "+ Add server", 1..count = servers, last = "Back". */
static int servers_line_count(const ngm_menu *m) { return m->servers.count + 2; }

static void set_status(ngm_menu *m, const char *s) { snprintf(m->status, sizeof(m->status), "%s", s ? s : ""); }

ngm_menu *ngm_menu_create(ngm_client *client, const char *servers_path) {
    ngm_menu *m;
    if (!client || !servers_path) return NULL;
    m = (ngm_menu *)calloc(1, sizeof(*m));
    if (!m) return NULL;
    m->client = client;
    snprintf(m->path, sizeof(m->path), "%s", servers_path);
    ngm_serverlist_init(&m->servers);
    ngm_serverlist_load(&m->servers, m->path);
    m->screen = NGM_SCREEN_CLOSED;
    return m;
}

void ngm_menu_destroy(ngm_menu *m) {
    if (!m) return;
    ngm_serverlist_close(&m->servers);
    free(m);
}

void ngm_menu_open(ngm_menu *m, uint64_t now_ms) {
    if (!m) return;
    if (ngm_client_state(m->client) == NGM_CONN_CONNECTED) {
        m->screen = NGM_SCREEN_SESSION;
        m->selected = 0;
        set_status(m, "");
        return;
    }
    m->screen = NGM_SCREEN_SERVERS;
    m->selected = 0;
    set_status(m, m->servers.count ? "" : "No servers yet – add one by IP or domain");
    ngm_serverlist_refresh(&m->servers, now_ms);
}

void ngm_menu_close(ngm_menu *m) {
    if (m) m->screen = NGM_SCREEN_CLOSED;
}

static void connect_selected(ngm_menu *m, int idx, uint64_t now_ms) {
    const ngm_server_entry *e = &m->servers.entries[idx];
    char msg[320];
    if (ngm_client_connect(m->client, e->host, e->port, now_ms) != NGM_OK) {
        set_status(m, ngm_client_last_error(m->client));
        return;
    }
    m->screen = NGM_SCREEN_CONNECTING;
    snprintf(msg, sizeof(msg), "Connecting to %s:%u …", e->host, (unsigned)e->port);
    set_status(m, msg);
}

void ngm_menu_input(ngm_menu *m, ngm_menu_input_t in, uint64_t now_ms) {
    int count;
    if (!m) return;
    switch (m->screen) {
    case NGM_SCREEN_SERVERS:
        count = servers_line_count(m);
        if (m->key_warning) {
            int entry = m->key_warning;
            m->key_warning = 0;
            if (in == NGM_IN_ACCEPT && m->selected == entry && entry <= m->servers.count) {
                const ngm_server_entry *e = &m->servers.entries[entry - 1];
                ngm_client_config cfg;
                ngm_client_config_of(m->client, &cfg);
                ngm_client_trust_new_key(&cfg, e->host, e->port);
                connect_selected(m, entry - 1, now_ms);
                break;
            }
            set_status(m, "Kept the old key");
            if (in == NGM_IN_ACCEPT) break;
        }
        if (in == NGM_IN_UP) m->selected = (m->selected + count - 1) % count;
        else if (in == NGM_IN_DOWN) m->selected = (m->selected + 1) % count;
        else if (in == NGM_IN_BACK) ngm_menu_close(m);
        else if (in == NGM_IN_REFRESH) ngm_serverlist_refresh(&m->servers, now_ms);
        else if (in == NGM_IN_SECONDARY && m->selected >= 1 && m->selected <= m->servers.count) {
            ngm_serverlist_remove(&m->servers, m->selected - 1);
            ngm_serverlist_save(&m->servers, m->path);
            if (m->selected > m->servers.count) m->selected = m->servers.count;
            set_status(m, "Server removed");
        } else if (in == NGM_IN_ACCEPT) {
            if (m->selected == 0) {
                m->screen = NGM_SCREEN_ADD;
                set_status(m, "");
            } else if (m->selected <= m->servers.count) {
                connect_selected(m, m->selected - 1, now_ms);
            } else {
                ngm_menu_close(m);
            }
        }
        break;
    case NGM_SCREEN_ADD:
        if (in == NGM_IN_BACK) m->screen = NGM_SCREEN_SERVERS;
        break;
    case NGM_SCREEN_CONNECTING:
        if (in == NGM_IN_BACK) {
            ngm_client_disconnect(m->client);
            m->screen = NGM_SCREEN_SERVERS;
            set_status(m, "Cancelled");
        }
        break;
    case NGM_SCREEN_SESSION:
        if (in == NGM_IN_UP) m->selected = (m->selected + SESSION_LINES - 1) % SESSION_LINES;
        else if (in == NGM_IN_DOWN) m->selected = (m->selected + 1) % SESSION_LINES;
        else if (in == NGM_IN_BACK || (in == NGM_IN_ACCEPT && m->selected == 0)) ngm_menu_close(m);
        else if (in == NGM_IN_ACCEPT && m->selected == 1) {
            m->screen = NGM_SCREEN_CHAT;
            set_status(m, "");
        } else if (in == NGM_IN_ACCEPT && m->selected == 2) {
            ngm_client_disconnect(m->client);
            m->screen = NGM_SCREEN_SERVERS;
            m->selected = 0;
            set_status(m, "Left the server");
            ngm_serverlist_refresh(&m->servers, now_ms);
        }
        break;
    case NGM_SCREEN_CHAT:
        if (in == NGM_IN_BACK) m->screen = NGM_SCREEN_SESSION;
        break;
    case NGM_SCREEN_ACCOUNT:
        if (m->acc_step) { /* typing: Back returns to the choice */
            if (in == NGM_IN_BACK) acc_clear(m);
            break;
        }
        if (ngm_client_auth_state(m->client) == NGM_AUTH_PENDING) break;
        if (in == NGM_IN_UP) m->selected = (m->selected + ACCOUNT_LINES - 1) % ACCOUNT_LINES;
        else if (in == NGM_IN_DOWN) m->selected = (m->selected + 1) % ACCOUNT_LINES;
        else if (in == NGM_IN_ACCEPT && m->selected < 2) {
            m->acc_create = m->selected == 1;
            m->acc_step = 1;
            set_status(m, "");
        } else if (in == NGM_IN_BACK || (in == NGM_IN_ACCEPT && m->selected == 2)) {
            ngm_client_disconnect(m->client);
            acc_clear(m);
            m->screen = NGM_SCREEN_SERVERS;
            m->selected = 0;
            set_status(m, "Left the server");
            ngm_serverlist_refresh(&m->servers, now_ms);
        }
        break;
    default:
        break;
    }
}

static void acc_text(ngm_menu *m, const char *text) {
    int rc;
    if (!text) { /* keyboard cancelled */
        acc_clear(m);
        return;
    }
    switch (m->acc_step) {
    case 1:
        if (!ngm_account_name_is_valid(text)) {
            set_status(m, "Account names: 3–24 letters, digits, _ or -");
            return; /* ask again */
        }
        snprintf(m->acc_name, sizeof(m->acc_name), "%s", text);
        m->acc_step = 2;
        set_status(m, "");
        return;
    case 2:
        if (m->acc_create && strlen(text) < 6) {
            set_status(m, "The password needs at least 6 characters");
            return;
        }
        snprintf(m->acc_pw, sizeof(m->acc_pw), "%s", text);
        if (m->acc_create) {
            m->acc_step = 3;
            set_status(m, "");
            return;
        }
        break;
    case 3:
        if (strcmp(text, m->acc_pw) != 0) {
            memset(m->acc_pw, 0, sizeof(m->acc_pw));
            m->acc_step = 2;
            set_status(m, "The passwords differ – again");
            return;
        }
        break;
    default:
        return;
    }
    rc = ngm_client_login(m->client, m->acc_name, m->acc_pw, m->acc_create, 1);
    acc_clear(m);
    set_status(m, rc == NGM_OK ? (m->acc_create ? "Creating the account …" : "Logging in …") : "Could not send – try again");
}

void ngm_menu_text(ngm_menu *m, const char *text, uint64_t now_ms) {
    int idx;
    if (m && m->screen == NGM_SCREEN_ACCOUNT) {
        acc_text(m, text);
        return;
    }
    if (m && m->screen == NGM_SCREEN_CHAT) {
        m->screen = NGM_SCREEN_SESSION;
        if (!text || !*text) return;
        set_status(m, ngm_client_send_chat(m->client, text) == NGM_OK ? "Sent" : "Could not send (1–255 characters)");
        return;
    }
    if (!m || m->screen != NGM_SCREEN_ADD) return;
    m->screen = NGM_SCREEN_SERVERS;
    if (!text || !*text) return;
    idx = ngm_serverlist_add(&m->servers, text);
    if (idx < 0) {
        set_status(m, idx == NGM_ERR_SPACE ? "Server list is full" : "Invalid address – example: 203.0.113.5:27450 or play.example.com");
        return;
    }
    if (ngm_serverlist_save(&m->servers, m->path) != NGM_OK) set_status(m, "Server added (could not be saved)");
    else set_status(m, "Server added");
    m->selected = idx + 1;
    ngm_serverlist_refresh(&m->servers, now_ms);
}

void ngm_menu_update(ngm_menu *m, uint64_t now_ms) {
    if (!m) return;
    ngm_client_update(m->client, now_ms);
    if (m->screen == NGM_SCREEN_SERVERS) ngm_serverlist_update(&m->servers, now_ms);
    if (ngm_client_state(m->client) == NGM_CONN_CONNECTED) {
        ngm_auth_state a = ngm_client_auth_state(m->client);
        if (a == NGM_AUTH_NEEDED && m->screen != NGM_SCREEN_ACCOUNT) {
            /* the server asks for an account: the menu opens itself */
            const char *why = ngm_client_auth_message(m->client);
            m->screen = NGM_SCREEN_ACCOUNT;
            m->selected = 0;
            acc_clear(m);
            set_status(m, *why ? why : "This server needs an account – log in or create one");
        } else if (m->screen == NGM_SCREEN_ACCOUNT && a == NGM_AUTH_NEEDED && m->acc_step == 0 &&
                   ngm_client_auth_status(m->client) > 0) {
            set_status(m, ngm_client_auth_message(m->client)); /* wrong password etc. */
        } else if (m->screen == NGM_SCREEN_ACCOUNT && a == NGM_AUTH_OK) {
            acc_clear(m);
            m->screen = NGM_SCREEN_CLOSED; /* logged in: into the world */
            set_status(m, "");
        }
    }
    if (m->screen == NGM_SCREEN_CONNECTING) {
        ngm_conn_state st = ngm_client_state(m->client);
        ngm_auth_state a = ngm_client_auth_state(m->client);
        if (st == NGM_CONN_CONNECTED && a != NGM_AUTH_NEEDED && a != NGM_AUTH_PENDING) {
            m->screen = NGM_SCREEN_CLOSED; /* back into the world */
            set_status(m, "");
        } else if (st == NGM_CONN_DISCONNECTED) {
            m->screen = NGM_SCREEN_SERVERS;
            if (ngm_client_key_changed(m->client)) {
                char msg[320];
                m->key_warning = m->selected;
                snprintf(msg, sizeof(msg), "%.200s Press again only if the owner confirmed a new key.",
                         ngm_client_last_error(m->client));
                set_status(m, msg);
            } else {
                set_status(m, ngm_client_last_error(m->client));
            }
        }
    }
    if ((m->screen == NGM_SCREEN_SESSION || m->screen == NGM_SCREEN_CHAT || m->screen == NGM_SCREEN_ACCOUNT) &&
        ngm_client_state(m->client) != NGM_CONN_CONNECTED) {
        acc_clear(m);
        m->screen = NGM_SCREEN_SERVERS;
        m->selected = 0;
        set_status(m, ngm_client_last_error(m->client));
    }
}

static void server_line(const ngm_server_entry *e, char *out, size_t cap) {
    switch (e->status) {
    case NGM_SRV_ONLINE:
        snprintf(out, cap, "%s   [%s]   %u/%u players   %d ms", e->name, ngm_server_kind(e), (unsigned)e->players,
                 (unsigned)e->max_players, e->ping_ms);
        break;
    case NGM_SRV_QUERYING: snprintf(out, cap, "%s:%u   …", e->host, (unsigned)e->port); break;
    case NGM_SRV_OFFLINE: snprintf(out, cap, "%s:%u   offline", e->host, (unsigned)e->port); break;
    case NGM_SRV_BAD_ADDRESS: snprintf(out, cap, "%s:%u   address not found", e->host, (unsigned)e->port); break;
    default: snprintf(out, cap, "%s:%u", e->host, (unsigned)e->port); break;
    }
}

void ngm_menu_view_get(ngm_menu *m, ngm_menu_view *v) {
    int i;
    if (!m || !v) return;
    memset(v, 0, sizeof(*v));
    v->status = m->status;
    v->title = m->title;
    m->line_count = 0;
    switch (m->screen) {
    case NGM_SCREEN_CLOSED:
        return;
    case NGM_SCREEN_SERVERS:
    case NGM_SCREEN_ADD:
        snprintf(m->title, sizeof(m->title), "Online Mode – Servers");
        snprintf(m->lines[m->line_count++], NGM_MENU_LINE_LEN, "+ Add server");
        for (i = 0; i < m->servers.count; i++) server_line(&m->servers.entries[i], m->lines[m->line_count++], NGM_MENU_LINE_LEN);
        snprintf(m->lines[m->line_count++], NGM_MENU_LINE_LEN, "Back");
        if (m->selected >= 1 && m->selected <= m->servers.count) {
            const ngm_server_entry *e = &m->servers.entries[m->selected - 1];
            if (e->status == NGM_SRV_ONLINE) {
                if (e->resource_files)
                    snprintf(m->detail, sizeof(m->detail), "%s server – %s – %u files to download (%.1f MB)", ngm_server_kind(e),
                             e->description, (unsigned)e->resource_files, (double)e->download_size / 1048576.0);
                else
                    snprintf(m->detail, sizeof(m->detail), "%s server – %s", ngm_server_kind(e), e->description);
                v->detail = m->detail;
                if (e->logo_state == NGM_LOGO_READY) {
                    v->logo = e->logo;
                    v->logo_len = e->logo_len;
                }
            }
        }
        if (m->screen == NGM_SCREEN_ADD) {
            v->wants_text = 1;
            v->text_prompt = "Server address (IP or domain, optional :port)";
        }
        break;
    case NGM_SCREEN_CONNECTING:
        snprintf(m->title, sizeof(m->title), "Online Mode");
        snprintf(m->lines[m->line_count++], NGM_MENU_LINE_LEN, "Cancel");
        break;
    case NGM_SCREEN_ACCOUNT: {
        static const char *prompts[4] = {"", "Account name (3–24 letters, digits, _ -)", "Password", "Repeat the password"};
        snprintf(m->title, sizeof(m->title), "Account – %s", ngm_client_server_name(m->client));
        snprintf(m->lines[m->line_count++], NGM_MENU_LINE_LEN, "Log in");
        snprintf(m->lines[m->line_count++], NGM_MENU_LINE_LEN, "Create account");
        snprintf(m->lines[m->line_count++], NGM_MENU_LINE_LEN, "Leave server");
        snprintf(m->detail, sizeof(m->detail), "%s",
                 "Your account belongs to this server: it keeps your progress. The password never leaves your console.");
        v->detail = m->detail;
        if (m->acc_step >= 1 && m->acc_step <= 3) {
            v->wants_text = 1;
            v->text_prompt = prompts[m->acc_step];
            v->text_secret = m->acc_step >= 2;
        }
        break;
    }
    case NGM_SCREEN_SESSION:
    case NGM_SCREEN_CHAT: {
        ngm_download_info d;
        snprintf(m->title, sizeof(m->title), "%s – players: %d – %d ms", ngm_client_server_name(m->client),
                 ngm_client_remote_count(m->client), ngm_client_ping_ms(m->client));
        snprintf(m->lines[m->line_count++], NGM_MENU_LINE_LEN, "Resume");
        snprintf(m->lines[m->line_count++], NGM_MENU_LINE_LEN, "Chat");
        snprintf(m->lines[m->line_count++], NGM_MENU_LINE_LEN, "Leave server");
        ngm_client_downloads(m->client, &d);
        if (d.files_total && !d.ready) {
            snprintf(m->detail, sizeof(m->detail), "Downloading server files: %d/%d (%.1f/%.1f MB)", d.files_done + d.files_failed,
                     d.files_total, (double)d.bytes_done / 1048576.0, (double)d.bytes_total / 1048576.0);
            v->detail = m->detail;
        } else if (*ngm_client_server_description(m->client)) {
            v->detail = ngm_client_server_description(m->client);
        }
        if (m->screen == NGM_SCREEN_CHAT) {
            v->wants_text = 1;
            v->text_prompt = "Chat message or /command";
        }
        break;
    }
    }
    v->visible = 1;
    v->count = m->line_count;
    for (i = 0; i < m->line_count; i++) v->lines[i] = m->lines[i];
    v->selected = m->selected < m->line_count ? m->selected : 0;
}

ngm_menu_screen ngm_menu_screen_get(const ngm_menu *m) { return m ? m->screen : NGM_SCREEN_CLOSED; }
ngm_server_list *ngm_menu_servers(ngm_menu *m) { return m ? &m->servers : NULL; }
