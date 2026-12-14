/* Moving another player's vehicle copy: platform independent decisions.
 *
 * Each network update the platform asks ngm_drive_step what to do with the
 * copy. Near the sender's position the copy gets the sender's velocity plus a
 * pull toward the reported position, so the game's physics keeps it moving
 * smoothly between updates; far off (or after a long gap) it is placed
 * directly. Rotation always follows the sender. */
#ifndef NGM_DRIVE_H
#define NGM_DRIVE_H

#include "ngm_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NGM_DRIVE_SNAP_M 6.0f       /* farther than this: place directly ... */
#define NGM_DRIVE_SNAP_S 0.75f      /* ... or than this many seconds of the sender's travel, if more */
#define NGM_DRIVE_PULL 2.0f         /* m/s of correction per metre of error */
#define NGM_DRIVE_MAX_PULL 8.0f     /* cap of the correction, m/s */
#define NGM_DRIVE_REST_SPEED 0.2f   /* below this the sender counts as parked */
#define NGM_DRIVE_REST_M 0.3f       /* a parked copy closer than this is left alone */
#define NGM_DRIVE_MAX_AGE_S 0.5f    /* dead reckoning limit */

enum ngm_drive_action {
    NGM_DRIVE_NONE = 0, /* leave the copy alone */
    NGM_DRIVE_PUSH = 1, /* set rotation and velocity */
    NGM_DRIVE_SNAP = 2  /* set position, rotation and velocity */
};

typedef struct ngm_drive_cmd {
    int action;
    float pos[3];  /* NGM_DRIVE_SNAP only */
    float vel[3];
    float pitch, roll, heading; /* radians; heading as in ngm_player_state */
} ngm_drive_cmd;

/* car_pos: where the copy is now. s: the sender's latest vehicle state,
 * age_s seconds old. Returns out->action. */
int ngm_drive_step(const float car_pos[3], const ngm_player_state *s, float age_s, ngm_drive_cmd *out);

#ifdef __cplusplus
}
#endif
#endif
