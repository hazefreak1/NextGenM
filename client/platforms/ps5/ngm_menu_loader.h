#ifndef NGM_MENU_LOADER_H
#define NGM_MENU_LOADER_H

#include <stdint.h>
#include "gta6_ped.h"
#include "ngm_menu.h"

int ps5_menu_install(int pid, const gta6_offsets *off);
void ps5_menu_poll(int pid, const gta6_offsets *off, ngm_menu *menu, uint64_t now_ms);
void ps5_menu_process_reset(void);

#endif
