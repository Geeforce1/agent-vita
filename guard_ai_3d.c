#include "guard_ai_3d.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

static float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float wrap_angle(float a) {
    while (a > M_PI) a -= 2.0f * M_PI;
    while (a < -M_PI) a += 2.0f * M_PI;
    return a;
}

static float move_toward_angle(float cur, float target, float max_step) {
    float diff = wrap_angle(target - cur);
    if (fabsf(diff) <= max_step) return target;
    return wrap_angle(cur + (diff > 0.0f ? max_step : -max_step));
}

static bool segment_intersects_aabb(
    float x0, float y0, float z0,
    float x1, float y1, float z1,
    const GuardAABB3D *b,
    float *out_t
) {
    float dx = x1 - x0;
    float dy = y1 - y0;
    float dz = z1 - z0;

    float tmin = 0.0f;
    float tmax = 1.0f;

    const float starts[3] = {x0, y0, z0};
    const float deltas[3] = {dx, dy, dz};
    const float mins[3]   = {b->min_x, b->min_y, b->min_z};
    const float maxs[3]   = {b->max_x, b->max_y, b->max_z};

    for (int i = 0; i < 3; i++) {
        if (fabsf(deltas[i]) < 1e-6f) {
            if (starts[i] < mins[i] || starts[i] > maxs[i]) return false;
        } else {
            float inv = 1.0f / deltas[i];
            float t1 = (mins[i] - starts[i]) * inv;
            float t2 = (maxs[i] - starts[i]) * inv;
            if (t1 > t2) {
                float tmp = t1;
                t1 = t2;
                t2 = tmp;
            }
            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return false;
        }
    }

    if (out_t) *out_t = tmin;
    return true;
}

Guard3DProfile guard_3d_profile_classic(void) {
    Guard3DProfile p;
    memset(&p, 0, sizeof(p));
    p.fov_half_yaw_rad = 1.15f;
    p.fov_half_pitch_rad = 0.65f;
    p.view_range = 85.0f;
    p.sense_radius = 12.0f;
    p.hearing_radius = 48.0f;

    p.move_speed = 2.8f;
    p.turn_rate_rad = 5.5f;
    p.eye_height_stand = 1.85f;
    p.eye_height_crouch = 1.20f;

    p.max_hp = 100;
    p.cover_hit_threshold = 2;
    p.peek_lateral_offset = 1.1f;
    p.fire_interval_alert = 0.70f;
    p.fire_interval_peek = 0.55f;
    p.damage_alert = 6.0f;
    p.damage_peek = 8.0f;
    return p;
}

void guard_ai_3d_init(
    GuardAI3D *g,
    Guard3DProfile profile,
    float x, float y, float z,
    float patrol_start_x, float patrol_end_x, float patrol_z
) {
    if (!g) return;
    memset(g, 0, sizeof(*g));
    g->profile = profile;

    g->base.x = x;
    g->base.z = z;
    g->base.speed = profile.move_speed;
    g->base.patrol_dir = 1;
    g->base.hp = profile.max_hp;
    g->base.alive = 1;

    g->y = y;
    g->yaw = 0.0f;
    g->pitch = 0.0f;
    g->eye_height = profile.eye_height_stand;
    g->crouching = false;

    /* Gem patrulje-grænser i eksisterende felter hvis de findes i guard_ai.h */
    (void)patrol_start_x;
    (void)patrol_end_x;
    (void)patrol_z;
}

void guard_ai_3d_apply_hit(
    GuardAI3D *g,
    int base_damage,
    bool headshot,
    float src_x, float src_y, float src_z
) {
    (void)src_y;
    if (!g || g->base.state == AI_DEAD) return;

    int dmg = headshot ? (base_damage * 2) : base_damage;
    g->base.hp -= dmg;
    g->base.alert_timer = fmaxf(g->base.alert_timer, 8.0f);
    g->base.last_known_x = src_x;
    g->base.last_known_z = src_z;
    g->base.hits_taken++;

    if (g->base.hp <= 0) {
        g->base.hp = 0;
        g->base.alive = 0;
        g->base.state = AI_DEAD;
        return;
    }

    if (g->base.hits_taken >= g->profile.cover_hit_threshold) {
        g->base.state = AI_COVER;
        g->crouching = true;
        g->eye_height = g->profile.eye_height_crouch;
    } else {
        g->base.state = AI_ALERT;
    }
}

bool guard_ai_3d_can_see(
    const GuardAI3D *g,
    const GuardTarget3D *target,
    const GuardAABB3D *boxes,
    int box_count
) {
    if (!g || !target || !target->alive) return false;
    if (g->base.state == AI_DEAD) return false;

    float gx = g->base.x;
    float gy = g->y + g->eye_height;
    float gz = g->base.z;

    float tx = target->x;
    float ty = target->y + (target->eye_height > 0.1f ? target->eye_height * 0.75f : 1.2f);
    float tz = target->z;

    float dx = tx - gx;
    float dy = ty - gy;
    float dz = tz - gz;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);

    if (dist <= 0.001f) return true;
    if (dist > g->profile.view_range) return false;

    if (dist > g->profile.sense_radius) {
        float desired_yaw = atan2f(dx, dz);
        float yaw_diff = fabsf(wrap_angle(desired_yaw - g->yaw));
        if (yaw_diff > g->profile.fov_half_yaw_rad) return false;

        float horiz = sqrtf(dx * dx + dz * dz);
        float desired_pitch = atan2f(dy, horiz > 0.001f ? horiz : 0.001f);
        float pitch_diff = fabsf(wrap_angle(desired_pitch - g->pitch));
        if (pitch_diff > g->profile.fov_half_pitch_rad) return false;
    }

    for (int i = 0; i < box_count; i++) {
        float t_hit = 1.0f;
        if (segment_intersects_aabb(gx, gy, gz, tx, ty, tz, &boxes[i], &t_hit)) {
            if (t_hit > 0.01f && t_hit < 0.99f) {
                return false;
            }
        }
    }

    return true;
}

void guard_ai_3d_update(
    GuardAI3D *g,
    float dt,
    float time_sec,
    const GuardTarget3D *target,
    const GuardAABB3D *boxes,
    int box_count,
    bool *fired,
    float *damage_out,
    float *aim_end_x, float *aim_end_y, float *aim_end_z
) {
    if (fired) *fired = false;
    if (damage_out) *damage_out = 0.0f;
    if (!g || g->base.state == AI_DEAD) return;

    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    if (dt > 0.1f) dt = 0.1f;

    float gx = g->base.x;
    float gz = g->base.z;
    float eye_y = g->y + g->eye_height;

    if (aim_end_x) *aim_end_x = gx;
    if (aim_end_y) *aim_end_y = eye_y;
    if (aim_end_z) *aim_end_z = gz;

    if (g->base.fire_cooldown > 0.0f) g->base.fire_cooldown -= dt;
    if (g->base.alert_timer > 0.0f) g->base.alert_timer -= dt;

    bool can_see = guard_ai_3d_can_see(g, target, boxes, box_count);

    if (can_see && target && target->alive) {
        g->base.last_known_x = target->x;
        g->base.last_known_z = target->z;
        g->base.alert_timer = 7.0f;
        if (g->base.state != AI_COVER) {
            g->base.state = AI_ALERT;
        }
    } else if (g->base.alert_timer <= 0.0f && g->base.state != AI_DEAD) {
        g->base.state = AI_PATROL;
        g->crouching = false;
        g->eye_height = g->profile.eye_height_stand;
    }

    float speed = (g->base.speed > 0.1f) ? g->base.speed : g->profile.move_speed;

    if (g->base.state == AI_ALERT || g->base.state == AI_COVER) {
        float tx = can_see ? target->x : g->base.last_known_x;
        float tz = can_see ? target->z : g->base.last_known_z;
        float ty = (can_see && target->alive)
            ? (target->y + (target->eye_height > 0.1f ? target->eye_height * 0.75f : 1.2f))
            : (g->y + g->eye_height);

        float dx = tx - gx;
        float dz = tz - gz;
        float dist = sqrtf(dx * dx + dz * dz);

        float desired_yaw = atan2f(dx, dz);
        g->yaw = move_toward_angle(g->yaw, desired_yaw, g->profile.turn_rate_rad * dt);

        float horiz = sqrtf(dx * dx + dz * dz);
        float desired_pitch = atan2f(ty - eye_y, horiz > 0.001f ? horiz : 0.001f);
        g->pitch = clampf(desired_pitch, -0.8f, 0.8f);

        if (g->base.state == AI_COVER) {
            float strafe = sinf(time_sec * 2.2f + gx) * g->profile.peek_lateral_offset;
            float perp_x = -dz / (dist > 0.01f ? dist : 1.0f);
            float perp_z =  dx / (dist > 0.01f ? dist : 1.0f);
            g->base.x += perp_x * strafe * 0.35f * dt;
            g->base.z += perp_z * strafe * 0.35f * dt;
        } else if (dist > 16.0f) {
            float step = speed * 0.60f * dt;
            g->base.x += (dx / dist) * step;
            g->base.z += (dz / dist) * step;
        }

        if (can_see && g->base.fire_cooldown <= 0.0f) {
            float interval = (g->base.state == AI_COVER)
                ? g->profile.fire_interval_peek
                : g->profile.fire_interval_alert;
            if (interval < 0.25f) interval = 0.65f;

            g->base.fire_cooldown = interval;
            if (fired) *fired = true;

            float base_dmg = (g->base.state == AI_COVER)
                ? g->profile.damage_peek
                : g->profile.damage_alert;
            float falloff = clampf(1.0f - (dist / (g->profile.view_range * 1.15f)), 0.35f, 1.0f);
            if (damage_out) *damage_out = base_dmg * falloff;

            if (aim_end_x) *aim_end_x = tx;
            if (aim_end_y) *aim_end_y = ty;
            if (aim_end_z) *aim_end_z = tz;
        }
    } else {
        /* Patrulje frem og tilbage langs X omkring startposition */
        if (g->base.patrol_dir == 0) g->base.patrol_dir = 1;
        float min_x = g->base.start_x - 6.0f;
        float max_x = g->base.start_x + 6.0f;
        if (fabsf(g->base.patrol_min_x) > 0.01f || fabsf(g->base.patrol_max_x) > 0.01f) {
            min_x = g->base.patrol_min_x;
            max_x = g->base.patrol_max_x;
        }

        g->base.x += g->base.patrol_dir * speed * 0.45f * dt;
        if (g->base.x >= max_x) { g->base.x = max_x; g->base.patrol_dir = -1; }
        if (g->base.x <= min_x) { g->base.x = min_x; g->base.patrol_dir =  1; }

        float desired_yaw = (g->base.patrol_dir > 0) ? (M_PI * 0.5f) : (-M_PI * 0.5f);
        g->yaw = move_toward_angle(g->yaw, desired_yaw, g->profile.turn_rate_rad * dt);
    }
}
