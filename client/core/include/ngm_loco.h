/* Movement of another player's character, as pure logic (no game calls).
 *
 * The character is walked by the game itself: it gets one "go straight to
 * this point" order aimed a little ahead of the player, renewed only when
 * that point has moved, at a pace blended from the player's speed. Its
 * position is set directly only when it is far off. This keeps the game's
 * walk/run animation and avoids sliding feet.
 *
 * The approach follows the analysis of LeonidaMenu v0.6 in
 * TideOPL/GotTwoApples (docs/research/leonida/NOTES.md); this code is our own. */
#ifndef NGM_LOCO_H
#define NGM_LOCO_H

#include <stdint.h>
#include "ngm_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Tuning. Gait speeds measured on a Jason ped in GTA VI 01.002.001. */
#define NGM_LOCO_WALK_SPEED 1.5f   /* m/s at move blend 1 */
#define NGM_LOCO_RUN_SPEED 4.9f    /* m/s at move blend 2 */
#define NGM_LOCO_SPRINT_SPEED 6.3f /* m/s at move blend 3 */
#define NGM_LOCO_LEAD_S 0.25f      /* aim this far ahead of the player */
#define NGM_LOCO_SNAP_M 6.0f       /* set the position directly past this error */
#define NGM_LOCO_RENEW_M 1.0f      /* renew the order when the aim point moved this far */
#define NGM_LOCO_RENEW_MS 130u     /* but not more often than this */
#define NGM_LOCO_REFRESH_MS 1000u  /* renew a running order at least this often */
#define NGM_LOCO_MOVING_MS 0.3f    /* slower than this counts as standing */
#define NGM_LOCO_ARRIVE_M 0.6f     /* standing: walk back if further off than this */
#define NGM_LOCO_TURN_RAD 0.45f    /* standing: turn if the heading is off by more (about 25 deg) */
#define NGM_LOCO_MAX_AGE_MS 500u   /* do not extrapolate older samples further */
#define NGM_LOCO_STUCK_M 1.5f      /* further off than this ... */
#define NGM_LOCO_STUCK_MS 2000u    /* ... and moved less than STUCK_MOVE_M in this time: snap */
#define NGM_LOCO_STUCK_MOVE_M 0.3f

typedef enum {
    NGM_LOCO_NONE = 0, /* leave the character alone this time */
    NGM_LOCO_WALK,     /* go straight to target at blend, then face heading */
    NGM_LOCO_TURN,     /* stand and turn to heading */
    NGM_LOCO_SNAP      /* set position and heading directly */
} ngm_loco_action;

typedef struct ngm_loco_cmd {
    ngm_loco_action action;
    float target[3];
    float blend;   /* 1 walk .. 2 run .. 3 sprint (continuous) */
    float heading; /* radians, protocol convention (0 = +x, counter-clockwise) */
} ngm_loco_cmd;

typedef struct ngm_loco {
    float order_target[3];
    float order_heading;
    uint32_t order_ms;
    int have_order;
    int was_moving;
    float check_pos[3]; /* where the character was at check_ms (stuck detection) */
    uint32_t check_ms;
    int have_check;
} ngm_loco;

void ngm_loco_reset(ngm_loco *l);

/* Continuous move blend for a speed in m/s (0..3, piecewise linear between the gait speeds). */
float ngm_loco_blend(float speed);

/* Decides what to do with the character this update.
 *   ped_pos/ped_heading: where the character is now (heading in radians, protocol convention)
 *   s:   newest network state of the player, age_ms old
 *   now: monotonic milliseconds
 * Returns the action (also in out->action). */
ngm_loco_action ngm_loco_step(ngm_loco *l, const float ped_pos[3], float ped_heading, const ngm_player_state *s,
                              uint32_t age_ms, uint32_t now_ms, ngm_loco_cmd *out);

#ifdef __cplusplus
}
#endif
#endif
