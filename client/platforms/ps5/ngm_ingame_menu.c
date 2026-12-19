/* Minimal in-game NextGenM overlay.
 * Runs inside GTA VI on its script thread. The payload owns menu logic and
 * publishes a pointer-free snapshot through ngm_menu_bridge.h. */
#include "ngm_menu_bridge.h"

#include <stddef.h>
#include <stdint.h>

#define GAME_HUD_LIST UINT64_C(0x0EB6F4D0)
#define GAME_UI_SET_MEMBER UINT64_C(0x0214C170)
#define GAME_UI_CREATE_OBJECT UINT64_C(0x0214F9B0)
#define GAME_UI_INVOKE_METHOD UINT64_C(0x021516D0)
#define GAME_UI_FIND_OBJECT UINT64_C(0x091DF110)

typedef struct UiValue {
    uint64_t reserved0, reserved1, reserved2;
    uint32_t type, padding;
    uint64_t value;
    uint64_t extra;
} UiValue;

typedef int (*PadCallback)(int, uint32_t *);
typedef int (*UiMemberFn)(void *, uintptr_t, const char *, UiValue *, int, int);
typedef int (*UiCreateFn)(void *, UiValue *, const char *, UiValue *, int, int);
typedef int (*UiInvokeFn)(void *, uintptr_t, void *, const char *, UiValue *, int);

uintptr_t ngm_menu_bridge_address;

static volatile ngm_menu_bridge *bridge(void) {
    if (!ngm_menu_bridge_address) return 0;
    return (volatile ngm_menu_bridge *)ngm_menu_bridge_address;
}

static uint32_t g_frame;
static uint32_t g_script_frame = UINT32_MAX;
static int g_first_handle;
static int g_have_handle;
static int g_prev_combo;
static uintptr_t g_hud;
static uintptr_t g_movie;
static uintptr_t g_field;
static int g_field_ready;
static int g_last_visible;
static uint32_t g_last_rendered_revision = UINT32_MAX;
static uint32_t g_last_heartbeat_seq;
static volatile uint32_t g_last_heartbeat_frame;
static volatile uint32_t g_payload_active;
static uint32_t g_hud_retry_frame;

static int contains_text(const char *haystack, const char *needle) {
    if (!haystack || !needle || !*needle) return 0;
    for (size_t i = 0; i < 0x80 && haystack[i]; ++i) {
        size_t a = i, b = 0;
        while (a < 0x80 && haystack[a] && needle[b] && haystack[a] == needle[b]) {
            ++a;
            ++b;
        }
        if (!needle[b]) return 1;
    }
    return 0;
}

static uintptr_t read_ptr(uintptr_t address) {
    return address ? *(volatile uintptr_t *)address : 0;
}

/* The HUD list contains several objects; the active GTA VI HUD identifies
 * itself by the known movie descriptor token. */
static uintptr_t find_hud(void) {
    uintptr_t list = read_ptr((uintptr_t)GAME_HUD_LIST);
    if (!list) return 0;
    uint32_t count = *(volatile uint32_t *)(list + 0x1c);
    uintptr_t entries = read_ptr(list + 0x20);
    if (!entries || !count) return 0;
    if (count > 64) count = 64;

    uint32_t best = 0;
    uintptr_t result = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uintptr_t entry = read_ptr(entries + (uintptr_t)i * 8);
        if (!entry) continue;
        uintptr_t obj = read_ptr(entry + 0x1348);
        if (!obj) continue;
        uintptr_t desc = read_ptr(obj + 0xc0);
        if (!desc) continue;
        uintptr_t info = read_ptr(desc + 0x48);
        if (!info) continue;
        uintptr_t name_ptr = read_ptr(info + 0x68);
        if (!name_ptr || !contains_text((const char *)name_ptr, ",824569,")) continue;

        uintptr_t score_base = read_ptr(desc + 0x58);
        uintptr_t score_ptr = score_base ? read_ptr(score_base + 0xd8) : 0;
        score_ptr = score_ptr ? read_ptr(score_ptr) : 0;
        uint32_t score = score_ptr ? *(volatile uint32_t *)(score_ptr + 0xe0) : 0;
        if (score >= best) {
            best = score;
            result = obj;
        }
    }
    return best >= 10 ? result : 0;
}

static void value_init(UiValue *v, uint32_t type, uint64_t value) {
    v->reserved0 = UINT64_MAX;
    v->reserved1 = UINT64_MAX;
    v->reserved2 = 0;
    v->type = type;
    v->padding = 0;
    v->value = value;
    v->extra = 0;
}

static int set_value(void *movie, uintptr_t object, const char *name, uint32_t type, uint64_t value) {
    UiValue v;
    value_init(&v, type, value);
    return ((UiMemberFn)(uintptr_t)GAME_UI_SET_MEMBER)(movie, object, name, &v, 0, 0);
}

static int set_number(void *movie, uintptr_t object, const char *name, double number) {
    union { double d; uint64_t u; } bits;
    bits.d = number;
    return set_value(movie, object, name, 5, bits.u);
}

static void ensure_field(uintptr_t hud, uintptr_t movie) {
    if (g_field_ready && g_hud == hud && g_movie == movie) return;
    g_hud = hud;
    g_movie = movie;
    g_last_visible = 0;
    g_field = 0;
    g_field_ready = 0;
    g_last_rendered_revision = UINT32_MAX;

    UiValue root, field;
    value_init(&root, 0, 0);
    value_init(&field, 0, 0);
    if (!((UiCreateFn)(uintptr_t)GAME_UI_FIND_OBJECT)( (void *)movie, &root, "root", 0, 0, 0) || !root.value)
        return;
    if (!((UiCreateFn)(uintptr_t)GAME_UI_CREATE_OBJECT)((void *)movie, &field, "flash.text.TextField", 0, 0, 0) ||
        !field.value)
        return;
    if (!((UiInvokeFn)(uintptr_t)GAME_UI_INVOKE_METHOD)((void *)movie, (uintptr_t)root.value, 0, "addChild", &field, 1))
        return;

    g_field = (uintptr_t)field.value;
    set_number((void *)movie, g_field, "x", 1860.0);
    set_number((void *)movie, g_field, "y", 260.0);
    set_number((void *)movie, g_field, "width", 1550.0);
    set_number((void *)movie, g_field, "height", 1450.0);
    set_value((void *)movie, g_field, "background", 2, 1);
    set_number((void *)movie, g_field, "backgroundColor", 0x101827);
    set_number((void *)movie, g_field, "alpha", 0.94);
    set_value((void *)movie, g_field, "multiline", 2, 1);
    set_value((void *)movie, g_field, "wordWrap", 2, 1);
    set_value((void *)movie, g_field, "selectable", 2, 0);
    set_value((void *)movie, g_field, "mouseEnabled", 2, 0);
    set_value((void *)movie, g_field, "border", 2, 1);
    set_value((void *)movie, g_field, "visible", 2, 0);
    g_field_ready = 1;
}

static void append_char(char *out, size_t cap, size_t *used, char c) {
    if (*used + 1 >= cap) return;
    out[(*used)++] = c;
    out[*used] = 0;
}

static void append_text(char *out, size_t cap, size_t *used, const char *s) {
    if (!s) return;
    while (*s && *used + 1 < cap) append_char(out, cap, used, *s++);
}

static void append_html(char *out, size_t cap, size_t *used, const char *s) {
    if (!s) return;
    while (*s && *used + 1 < cap) {
        switch (*s) {
        case '&': append_text(out, cap, used, "&amp;"); break;
        case '<': append_text(out, cap, used, "&lt;"); break;
        case '>': append_text(out, cap, used, "&gt;"); break;
        case '"': append_text(out, cap, used, "&quot;"); break;
        default: append_char(out, cap, used, *s); break;
        }
        ++s;
    }
}

static char g_html[12000];

static int render_view(volatile ngm_menu_bridge *b) {
    size_t used = 0;
    g_html[0] = 0;
    append_text(g_html, sizeof(g_html), &used,
        "<font face='Arial' size='30' color='#F3F6FC'><b>NextGenM</b></font><br/>");
    append_text(g_html, sizeof(g_html), &used,
        "<font face='Arial' size='20' color='#91A4BE'>ONLINE MODE</font><br/><br/>");
    append_text(g_html, sizeof(g_html), &used,
        "<font face='Arial' size='28' color='#FFFFFF'><b>");
    append_html(g_html, sizeof(g_html), &used, (const char *)b->title);
    append_text(g_html, sizeof(g_html), &used, "</b></font><br/>");

    if (b->detail[0]) {
        append_text(g_html, sizeof(g_html), &used,
            "<font face='Arial' size='18' color='#9FB0C6'>");
        append_html(g_html, sizeof(g_html), &used, (const char *)b->detail);
        append_text(g_html, sizeof(g_html), &used, "</font><br/>");
    }
    append_text(g_html, sizeof(g_html), &used, "<br/>");

    int count = b->count;
    if (count < 0) count = 0;
    if (count > NGM_MENU_BRIDGE_MAX_LINES) count = NGM_MENU_BRIDGE_MAX_LINES;
    int start = 0, end = count;
    if (count > 18) {
        start = b->selected - 8;
        if (start < 0) start = 0;
        if (start > count - 18) start = count - 18;
        end = start + 18;
    }
    if (start > 0) append_text(g_html, sizeof(g_html), &used, "<font color='#91A4BE'>    ...</font><br/>");
    for (int i = start; i < end; ++i) {
        if (i == b->selected)
            append_text(g_html, sizeof(g_html), &used,
                "<font color='#64D8FF'><b>  &gt; ");
        else
            append_text(g_html, sizeof(g_html), &used,
                "<font color='#E5EAF2'>    ");
        append_html(g_html, sizeof(g_html), &used, (const char *)b->lines[i]);
        append_text(g_html, sizeof(g_html), &used, "</font><br/>");
    }
    if (end < count) append_text(g_html, sizeof(g_html), &used, "<font color='#91A4BE'>    ...</font><br/>");

    if (b->wants_text) {
        append_text(g_html, sizeof(g_html), &used,
            "<br/><font color='#FFD166'><b>");
        append_html(g_html, sizeof(g_html), &used, (const char *)b->text_prompt);
        append_text(g_html, sizeof(g_html), &used, "</b></font><br/><font color='#FFFFFF'>");
        if (b->text_secret) {
            for (const char *p = (const char *)b->text_value; *p; ++p)
                append_char(g_html, sizeof(g_html), &used, '*');
        } else {
            append_html(g_html, sizeof(g_html), &used, (const char *)b->text_value);
        }
        append_text(g_html, sizeof(g_html), &used, "_</font><br/>");
        append_text(g_html, sizeof(g_html), &used,
            "<font color='#91A4BE' size='18'>D-pad: move  Cross: select  Square: delete  Circle: cancel  Triangle: space</font><br/><br/>");
        static const char *const keys[2][4] = {
            {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm.:_"},
            {"!@#$%&*()/", "QWERTYUIOP", "ASDFGHJKL+", "ZXCVBNM,;?"}
        };
        static const char *const actions[4] = {"Shift", "Space", "Delete", "Done"};
        int row = b->keyboard_row;
        int col = b->keyboard_col;
        if (row < 0) row = 0;
        if (row > 4) row = 4;
        int cols = row < 4 ? 10 : 4;
        if (col < 0) col = 0;
        if (col >= cols) col = cols - 1;
        append_text(g_html, sizeof(g_html), &used,
            "<font face='Arial' size='22' color='#DDE7F5'>");
        for (int r = 0; r < 5; ++r) {
            int n = r < 4 ? 10 : 4;
            for (int c = 0; c < n; ++c) {
                if (r == row && c == col)
                    append_text(g_html, sizeof(g_html), &used, "<font color='#64D8FF'><b>[ ");
                else
                    append_text(g_html, sizeof(g_html), &used, "<font color='#DDE7F5'>  ");
                if (r < 4) {
                    char key[2] = {keys[b->keyboard_shift ? 1 : 0][r][c], 0};
                    append_text(g_html, sizeof(g_html), &used, key);
                } else {
                    append_text(g_html, sizeof(g_html), &used, actions[c]);
                }
                append_text(g_html, sizeof(g_html), &used,
                    (r == row && c == col) ? " ]</b></font>  " : "</font>  ");
            }
            append_text(g_html, sizeof(g_html), &used, "<br/>");
        }
    } else {
        append_text(g_html, sizeof(g_html), &used,
            "<br/><font color='#91A4BE' size='18'>D-pad: move  Cross: select  Circle: back  Square: remove  Triangle: refresh</font><br/>");
    }

    if (b->status[0]) {
        append_text(g_html, sizeof(g_html), &used,
            "<br/><font color='#FFD166' size='20'>");
        append_html(g_html, sizeof(g_html), &used, (const char *)b->status);
        append_text(g_html, sizeof(g_html), &used, "</font>");
    }
    return set_value((void *)g_movie, g_field, "htmlText", 6, (uintptr_t)g_html);
}

int pad_hook(int handle, uint32_t *pad) {
    volatile ngm_menu_bridge *b = bridge();
    if (!b) return 0;
    uintptr_t original = b->magic == NGM_MENU_BRIDGE_MAGIC ? (uintptr_t)b->original_pad : 0;
    int result = original ? ((PadCallback)original)(handle, pad) : 0;
    if (result || !pad || b->magic != NGM_MENU_BRIDGE_MAGIC) return result;

    if (!g_have_handle) {
        g_first_handle = handle;
        g_have_handle = 1;
    }
    if (handle != g_first_handle) return result;

    uint32_t frame = __atomic_add_fetch(&g_frame, 1, __ATOMIC_RELEASE);
    uint32_t buttons = *pad;
    __atomic_store_n(&b->pad_buttons, buttons, __ATOMIC_RELEASE);
    __atomic_add_fetch(&b->pad_seq, 1, __ATOMIC_RELEASE);

    int combo = (buttons & 0x8002u) == 0x8002u;
    uint32_t active = __atomic_load_n(&g_payload_active, __ATOMIC_ACQUIRE);
    uint32_t heartbeat_frame = __atomic_load_n(&g_last_heartbeat_frame, __ATOMIC_ACQUIRE);
    if (active && (uint32_t)(frame - heartbeat_frame) > 180) {
        __atomic_store_n(&g_payload_active, 0, __ATOMIC_RELEASE);
        __atomic_store_n(&b->menu_open, 0, __ATOMIC_RELEASE);
        active = 0;
    }
    if (active) {
        if (combo && !g_prev_combo) {
            __atomic_add_fetch(&b->toggle_seq, 1, __ATOMIC_RELEASE);
            uint32_t open = __atomic_load_n(&b->menu_open, __ATOMIC_ACQUIRE);
            __atomic_store_n(&b->menu_open, open ? 0u : 1u, __ATOMIC_RELEASE);
        }

        /* Keep the menu's controls from also activating the game. The raw
           word has already been published to the payload for navigation. */
        *pad &= ~0x8002u;
        if (__atomic_load_n(&b->menu_open, __ATOMIC_ACQUIRE))
            *pad &= ~(0x0010u | 0x0020u | 0x0040u | 0x0080u | 0x1000u |
                      0x2000u | 0x4000u | 0x8000u);
    }
    g_prev_combo = combo;
    return result;
}

void script_hook(void) {
    volatile ngm_menu_bridge *b = bridge();
    if (!b || b->magic != NGM_MENU_BRIDGE_MAGIC) return;
    uint32_t frame = __atomic_load_n(&g_frame, __ATOMIC_ACQUIRE);
    if (g_script_frame == frame) return;
    g_script_frame = frame;

    uint32_t heartbeat = __atomic_load_n(&b->heartbeat_seq, __ATOMIC_ACQUIRE);
    if (heartbeat != g_last_heartbeat_seq) {
        g_last_heartbeat_seq = heartbeat;
        __atomic_store_n(&g_last_heartbeat_frame, frame, __ATOMIC_RELEASE);
        __atomic_store_n(&g_payload_active, 1, __ATOMIC_RELEASE);
    } else if (__atomic_load_n(&g_payload_active, __ATOMIC_ACQUIRE) &&
               (uint32_t)(frame - __atomic_load_n(&g_last_heartbeat_frame, __ATOMIC_ACQUIRE)) > 180) {
        /* If the payload is unloaded or the script thread stalls, do not
           leave the overlay visible or keep swallowing controls indefinitely. */
        __atomic_store_n(&g_payload_active, 0, __ATOMIC_RELEASE);
        __atomic_store_n(&b->menu_open, 0, __ATOMIC_RELEASE);
        if (g_field_ready && g_last_visible)
            set_value((void *)g_movie, g_field, "visible", 2, 0);
        g_last_visible = 0;
        return;
    }

    uint32_t revision = __atomic_load_n(&b->view_revision, __ATOMIC_ACQUIRE);

    if (!__atomic_load_n(&b->view_visible, __ATOMIC_ACQUIRE)) {
        if (g_field_ready && g_last_visible) {
            set_value((void *)g_movie, g_field, "visible", 2, 0);
            g_last_visible = 0;
        }
        return;
    }
    if (!__atomic_load_n(&g_payload_active, __ATOMIC_ACQUIRE)) {
        if (g_field_ready && g_last_visible) {
            set_value((void *)g_movie, g_field, "visible", 2, 0);
            g_last_visible = 0;
        }
        return;
    }

    if ((!g_hud && (g_hud_retry_frame == 0 || (uint32_t)(frame - g_hud_retry_frame) >= 60)) ||
        (g_hud && (uint32_t)(frame - g_hud_retry_frame) >= 60)) {
        g_hud_retry_frame = frame;
        uintptr_t hud = find_hud();
        if (hud != g_hud) {
            g_hud = hud;
            g_movie = 0;
            g_field = 0;
            g_field_ready = 0;
            g_last_visible = 0;
            g_last_rendered_revision = UINT32_MAX;
        }
    }
    if (!g_hud) return;
    uintptr_t holder = read_ptr(g_hud + 0xc0);
    if (!holder) return;
    uintptr_t movie = read_ptr(holder + 0x18);
    if (!movie) return;
    ensure_field(g_hud, movie);
    if (!g_field_ready) return;

    if (!g_last_visible) {
        set_value((void *)g_movie, g_field, "visible", 2, 1);
        g_last_visible = 1;
    }
    if (revision != g_last_rendered_revision && render_view(b))
        g_last_rendered_revision = revision;
}

/* The loader resolves these two exported symbols from this ET_DYN image. */
void ngm_menu_module_entry(void) {
    g_script_frame = UINT32_MAX;
}
