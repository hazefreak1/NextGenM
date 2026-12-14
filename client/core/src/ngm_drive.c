#include "ngm_drive.h"

#include <math.h>
#include <string.h>

int ngm_drive_step(const float car_pos[3], const ngm_player_state *s, float age_s, ngm_drive_cmd *out) {
    float target[3], err[3], dist, speed, pull = 1.0f;
    int i;
    if (!out) return NGM_DRIVE_NONE;
    memset(out, 0, sizeof(*out));
    if (!car_pos || !s || !ngm_state_is_valid(s)) return NGM_DRIVE_NONE;
    for (i = 0; i < 3; i++)
        if (!isfinite(car_pos[i])) return NGM_DRIVE_NONE;
    if (!(age_s >= 0.0f)) age_s = 0.0f;
    if (age_s > NGM_DRIVE_MAX_AGE_S) age_s = NGM_DRIVE_MAX_AGE_S;

    for (i = 0; i < 3; i++) {
        target[i] = s->pos[i] + s->vel[i] * age_s;
        err[i] = target[i] - car_pos[i];
    }
    dist = sqrtf(err[0] * err[0] + err[1] * err[1] + err[2] * err[2]);
    speed = sqrtf(s->vel[0] * s->vel[0] + s->vel[1] * s->vel[1] + s->vel[2] * s->vel[2]);
    out->pitch = s->pitch;
    out->roll = s->roll;
    out->heading = s->heading;

    /* fast cars fall a few metres behind on any hiccup: pull them back, place only when far off */
    if (dist > fmaxf(NGM_DRIVE_SNAP_M, speed * NGM_DRIVE_SNAP_S)) {
        out->action = NGM_DRIVE_SNAP;
        for (i = 0; i < 3; i++) {
            out->pos[i] = target[i];
            out->vel[i] = s->vel[i];
        }
        return out->action;
    }
    if (speed < NGM_DRIVE_REST_SPEED && dist < NGM_DRIVE_REST_M) return out->action = NGM_DRIVE_NONE;

    if (dist * NGM_DRIVE_PULL > NGM_DRIVE_MAX_PULL) pull = NGM_DRIVE_MAX_PULL / (dist * NGM_DRIVE_PULL);
    for (i = 0; i < 3; i++) out->vel[i] = s->vel[i] + err[i] * NGM_DRIVE_PULL * pull;
    out->action = NGM_DRIVE_PUSH;
    return out->action;
}
