#include "guard_ai_3d.h"
#include <math.h>

static float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void guard_ai_3d_hear_shot(GuardAI3D *ai, float sx, float sz, float radius) {
    if (!ai || !ai->alive) return;
    float dx = sx - ai->x;
    float dz = sz - ai->z;
    if (dx * dx + dz * dz <= radius * radius) {
        ai->alert_timer = fmaxf(ai->alert_timer, 6.0f);
        ai->last_known_x = sx;
        ai->last_known_z = sz;
        if (ai->state == GUARD_AI_PATROL) {
            ai->state = GUARD_AI_ALERT;
        }
    }
}

void guard_ai_3d_update(GuardAI3D *ai, float dt, float px, float pz, int has_los) {
    if (!ai || !ai->alive) return;
    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    if (dt > 0.1f) dt = 0.1f;

    ai->want_fire = 0;
    if (ai->fire_cooldown > 0.0f) {
        ai->fire_cooldown -= dt;
    }
    if (ai->alert_timer > 0.0f) {
        ai->alert_timer -= dt;
    }

    float dx = px - ai->x;
    float dz = pz - ai->z;
    float dist = sqrtf(dx * dx + dz * dz);
    float sight_range = (ai->sight_range > 1.0f) ? ai->sight_range : 55.0f;
    float speed = (ai->move_speed > 0.1f) ? ai->move_speed : 2.8f;

    if (has_los && dist <= sight_range) {
        ai->last_known_x = px;
        ai->last_known_z = pz;
        ai->alert_timer = 6.0f;
        ai->state = GUARD_AI_ATTACK;
    } else if (ai->alert_timer > 0.0f) {
        ai->state = GUARD_AI_ALERT;
    } else {
        ai->state = GUARD_AI_PATROL;
    }

    if (ai->state == GUARD_AI_ATTACK) {
        ai->yaw = atan2f(dx, dz);

        /* Hold afstand uden at fryse helt */
        if (dist > 14.0f) {
            float step = speed * 0.65f * dt;
            ai->x += (dx / (dist + 0.0001f)) * step;
            ai->z += (dz / (dist + 0.0001f)) * step;
        }

        if (has_los && ai->fire_cooldown <= 0.0f) {
            ai->want_fire = 1;
            ai->fire_cooldown = (ai->fire_interval > 0.1f) ? ai->fire_interval : 0.75f;
        }
    } else if (ai->state == GUARD_AI_ALERT) {
        float tx = ai->last_known_x - ai->x;
        float tz = ai->last_known_z - ai->z;
        float td = sqrtf(tx * tx + tz * tz);
        if (td > 1.5f) {
            ai->yaw = atan2f(tx, tz);
            float step = speed * 0.85f * dt;
            ai->x += (tx / td) * step;
            ai->z += (tz / td) * step;
        }
    } else {
        float min_x = ai->patrol_min_x;
        float max_x = ai->patrol_max_x;
        if (max_x > min_x + 0.5f) {
            if (ai->patrol_dir == 0) ai->patrol_dir = 1;
            ai->x += ai->patrol_dir * speed * 0.5f * dt;
            if (ai->x >= max_x) { ai->x = max_x; ai->patrol_dir = -1; }
            if (ai->x <= min_x) { ai->x = min_x; ai->patrol_dir = 1; }
            ai->yaw = (ai->patrol_dir > 0) ? 1.5708f : -1.5708f;
        }
    }

    ai->x = clampf(ai->x, -26.0f, 29.0f);
}
