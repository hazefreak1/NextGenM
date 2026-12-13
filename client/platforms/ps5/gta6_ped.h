/* Creating and moving characters ("peds") in GTA VI on PS5, from the payload.
 *
 * Method: the game's own raw creation queue, as found by the GTA VI Web Menu
 * (github.com/firmanjml/gta6-web-menu, 0x6162 and XeMo; see README credits),
 * re-implemented here. A spawned ped keeps positions we write, so the
 * server alone decides where it stands. See docs/research/PPSA38500.md. */
#ifndef NGM_GTA6_PED_H
#define NGM_GTA6_PED_H

#include <stdint.h>

#include "gta6_offsets.h"

/* Jason (player_story000_01). Every remote player is Jason for now; any other
 * ped model hash works the same way (skin = model hash). */
#define GTA6_MODEL_JASON 0xFBF1DAE41545B75Dull

/* Creates a ped of `model_hash` at world position `pos` facing `heading`
 * (radians, atan2(y, x)). Blocks until the game reports the new ped (at most
 * about 16 s). Returns the ped's address in the game, 0 on failure. Must not
 * run while another call is in flight (the payload is single-threaded). */
uint64_t gta6_ped_spawn(int pid, const gta6_offsets *o, uint64_t model_hash, const float pos[3], float heading);

/* Moves/turns a ped created above. 0 on success. */
int gta6_ped_place(int pid, uint64_t ped, const float pos[3], float heading);

/* Last error text (German, for the payload log). */
const char *gta6_ped_error(void);

#endif
