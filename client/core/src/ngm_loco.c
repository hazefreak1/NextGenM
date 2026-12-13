#include "ngm_loco.h"

#include <math.h>
#include <string.h>

#define PI_F 3.14159265f

void ngm_loco_reset(ngm_loco *l) { memset(l, 0, sizeof(*l)); }

float ngm_loco_blend(float v) {
    if (!(v > 0.0f)) return 0.0f;
    if (v <= NGM_LOCO_WALK_SPEED) return v / NGM_LOCO_WALK_SPEED;
    if (v <= NGM_LOCO_RUN_SPEED) return 1.0f + (v - NGM_LOCO_WALK_SPEED) / (NGM_LOCO_RUN_SPEED - NGM_LOCO_WALK_SPEED);
    if (v <= NGM_LOCO_SPRINT_SPEED)
        return 2.0f + (v - NGM_LOCO_RUN_SPEED) / (NGM_LOCO_SPRINT_SPEED - NGM_LOCO_RUN_SPEED);
    return 3.0f;
}

static float dist2d(const float a[3], const float b[3]) {
    float dx = a[0] - b[0], dy = a[1] - b[1];
    return sqrtf(dx * dx + dy * dy);
}

/* Smallest absolute difference of two angles in radians. */
static float angle_diff(float a, float b) {
    float d = fmodf(a - b, 2.0f * PI_F);
    if (d < -PI_F) d += 2.0f * PI_F;
    if (d > PI_F) d -= 2.0f * PI_F;
    return fabsf(d);
}

static int finite3(const float v[3]) { return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]); }

ngm_loco_action ngm_loco_step(ngm_loco *l, const float ped_pos[3], float ped_heading, const ngm_player_state *s,
                              uint32_t age_ms, uint32_t now_ms, ngm_loco_cmd *out) {
    float now_pos[3], lead[3], speed, err, age;
    int moving, i, stuck;
    memset(out, 0, sizeof(*out));
    out->heading = s->heading;
    if (!finite3(s->pos) || !finite3(s->vel) || !isfinite(s->heading) || !finite3(ped_pos)) return NGM_LOCO_NONE;

    age = (float)(age_ms > NGM_LOCO_MAX_AGE_MS ? NGM_LOCO_MAX_AGE_MS : age_ms) / 1000.0f;
    speed = sqrtf(s->vel[0] * s->vel[0] + s->vel[1] * s->vel[1]);
    moving = speed >= NGM_LOCO_MOVING_MS;
    for (i = 0; i < 3; i++) { /* dead reckoning: where the player is now */
        now_pos[i] = s->pos[i] + s->vel[i] * age;
        lead[i] = now_pos[i] + (moving ? s->vel[i] * NGM_LOCO_LEAD_S : 0.0f);
    }
    lead[2] = now_pos[2];

    err = dist2d(ped_pos, now_pos);
    stuck = 0;
    if (err <= NGM_LOCO_STUCK_M || !l->have_check) { /* close enough, or first look: restart the watch */
        memcpy(l->check_pos, ped_pos, sizeof(l->check_pos));
        l->check_ms = now_ms;
        l->have_check = 1;
    } else if (now_ms - l->check_ms >= NGM_LOCO_STUCK_MS) {
        stuck = dist2d(ped_pos, l->check_pos) < NGM_LOCO_STUCK_MOVE_M; /* blocked by a wall, a car, a person */
        memcpy(l->check_pos, ped_pos, sizeof(l->check_pos));
        l->check_ms = now_ms;
    }
    if (stuck || err > NGM_LOCO_SNAP_M || fabsf(ped_pos[2] - now_pos[2]) > NGM_LOCO_SNAP_M) {
        memcpy(out->target, now_pos, sizeof(now_pos));
        out->action = NGM_LOCO_SNAP;
        l->have_order = 0;
        l->was_moving = 0;
        return out->action;
    }

    if (moving) {
        float blend = ngm_loco_blend(speed);
        int due = !l->have_order || !l->was_moving || now_ms - l->order_ms >= NGM_LOCO_REFRESH_MS ||
                  (now_ms - l->order_ms >= NGM_LOCO_RENEW_MS && dist2d(lead, l->order_target) > NGM_LOCO_RENEW_M);
        if (!due) return NGM_LOCO_NONE;
        if (blend < 1.0f) blend = 1.0f; /* the game's walk is the slowest gait it plays */
        memcpy(out->target, lead, sizeof(lead));
        out->blend = blend;
        out->action = NGM_LOCO_WALK;
    } else if (err > NGM_LOCO_ARRIVE_M) { /* stopped away from the character: walk there and face */
        if (l->have_order && !l->was_moving && dist2d(now_pos, l->order_target) < 0.1f &&
            now_ms - l->order_ms < NGM_LOCO_REFRESH_MS)
            return NGM_LOCO_NONE;
        memcpy(out->target, now_pos, sizeof(now_pos));
        out->blend = 1.0f;
        out->action = NGM_LOCO_WALK;
    } else if (angle_diff(ped_heading, s->heading) > NGM_LOCO_TURN_RAD) {
        if (l->have_order && !l->was_moving && fabsf(l->order_heading - s->heading) < 0.01f &&
            now_ms - l->order_ms < NGM_LOCO_REFRESH_MS)
            return NGM_LOCO_NONE;
        memcpy(out->target, now_pos, sizeof(now_pos));
        out->action = NGM_LOCO_TURN;
    } else {
        return NGM_LOCO_NONE;
    }
    memcpy(l->order_target, out->target, sizeof(out->target));
    l->order_heading = s->heading;
    l->order_ms = now_ms;
    l->have_order = 1;
    l->was_moving = moving;
    return out->action;
}
