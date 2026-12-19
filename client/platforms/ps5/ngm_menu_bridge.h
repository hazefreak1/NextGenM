/* Shared state between the PS5 payload and the small in-game UI module.
 * The structure lives in page-aligned memory allocated inside GTA VI. */
#ifndef NGM_MENU_BRIDGE_H
#define NGM_MENU_BRIDGE_H

#include <stdint.h>

#define NGM_MENU_BRIDGE_MAGIC UINT64_C(0x3249554d4d474e) /* "NGMMUI2" */
#define NGM_MENU_BRIDGE_MAX_LINES 68
#define NGM_MENU_BRIDGE_LINE_LEN 128
#define NGM_MENU_BRIDGE_TEXT_LEN 201

typedef struct ngm_menu_bridge {
    uint64_t magic;
    uint64_t image_base;
    uint64_t image_size;
    uint64_t module_fingerprint;
    uint64_t trampoline;
    uint64_t original_pad;
    uint64_t script_call_address;
    int32_t original_script_rel;
    uint32_t reserved_01;

    volatile uint32_t pad_seq;
    volatile uint32_t heartbeat_seq;
    volatile uint32_t pad_buttons;
    volatile uint32_t toggle_seq;
    volatile uint32_t menu_open;

    uint32_t view_revision;
    uint32_t view_visible;
    int32_t count;
    int32_t selected;
    uint32_t wants_text;
    uint32_t text_secret;
    int32_t keyboard_row;
    int32_t keyboard_col;
    int32_t keyboard_shift;
    uint32_t reserved_00;

    char title[128];
    char lines[NGM_MENU_BRIDGE_MAX_LINES][NGM_MENU_BRIDGE_LINE_LEN];
    char status[256];
    char detail[256];
    char text_prompt[128];
    char text_value[NGM_MENU_BRIDGE_TEXT_LEN];
} ngm_menu_bridge;

#endif
