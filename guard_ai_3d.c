#include "guard_ai_3d.h"
#include <math.h>

static float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float norm_angle(float a) {
    const float pi = 3.14159265f;
    const float two_pi = 6.2831853f;
    while (a > pi) a -= two_pi;
    while (a < -pi) a += two_pi;
    return a;
}

static float segment_aabb3d_hit_t(
    float x1, float y1, float z1,
    float x2, float y2, float z2,
    const GuardAABB3D *b
) {
    float t0 = 0.0f;
    float t1 = 1.0f;
    float dx = x2 - x1;
    float dy = y2 - y1;
    float dz = z2 - z1;

    float p[6] = { -dx, dx, -dy, dy, -dz, dz };
    float q[6] = {
        x1 - b->min_x, b->max_x - x1,
        y1 - b->min_y, b->max_y - y1,
        z1 - b->min_z, b->max_z - z1
    };

    for (int i = 0; i < 6; i++) {
        if (fabsf(p[i]) < 1e-6f) {
            if (q[i] < 0.0f) return -1.0f;
        } else {
            float t = q[i] / p[i];
            if (p[i] < 0.0f) {
                if (t > t1) return -1.0f;
                if (t > t0) t0 = t;
            } else {
                if (t < t0) return -1.0f;
                if (t < t1) t1 = t;
            }
        }
    }
    return (t0 <= t1) ? t0 : -1.0f;
}

Guard3DProfile guard_3d_profile_classic(void) {
    Guard3DProfile p;
    p.fov_half_yaw_rad = 62.0f * (3.14159265f / 180.0f);
    p.fov_half_pitch_rad = 42.0f * (3.14159265f / 180.0f);
    p.view_range = 56.0f;
    p.sense_radius = 8.0f;
    p.hearing_radius = 45.0f;

    p.move_speed = 6.5f;
    p.turn_rate_rad = 9.0f;
    p.eye_height_stand = 1.65f;
    p.eye_height_crouch = 1.05f;

    p.max_hp = 100;
    p.cover_hit_threshold = 2;
    p.peek_lateral_offset = 1.6f;
    p.fire_interval_alert = 0.85f;
    p.fire_interval_peek = 0.72f;
    p.damage_alert = 12.0f;
    p.damage_peek = 15.0f;
    return p;
}

void guard_ai_3d_init(
    GuardAI3D *g,
    Guard3DProfile profile,
    float x, float y, float z,
    float patrol_start_x, float patrol_end_x, float patrol_z
) {
    if (!g) return;
    guard_ai_reset(&g->base, x, z, patrol_start_x, patrol_end_x, patrol_z);
    g->profile = profile;
    g->base.max_hp = profile.max_hp;
    g->base.hp = profile.max_hp;
    g->base.speed = profile.move_speed;

    g->y = y;
    g->yaw = (g->base.patrol_dir >= 0) ? 1.5707963f : -1.5707963f;
    g->pitch = 0.0f;
    g->eye_height = profile.eye_height_stand;
    g->crouching = false;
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
    guard_ai_take_damage(&g->base, dmg, src_x, src_z);

    if (g->base.state == AI_DEAD) return;
    g->crouching = (g->base.state == AI_COVER && !g->base.is_peeking);
    g->eye_height = g->crouching ? g->profile.eye_height_crouch : g->profile.eye_height_stand;
}

bool guard_ai_3d_can_see(
    const GuardAI3D *g,
    const GuardTarget3D *target,
    const GuardAABB3D *boxes,
    int box_count
) {
    if (!g || !target || !target->alive || g->base.state == AI_DEAD) return false;

    float gx = g->base.x;
    float gy = g->y + g->eye_height;
    float gz = g->base.z;

    float ty = target->y + (target->eye_height > 0.0f ? target->eye_height : 1.5f);
    float dx = target->x - gx;
    float dy = ty - gy;
    float dz = target->z - gz;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);

    if (dist > g->profile.view_range) return false;

    for (int i = 0; i < box_count; i++) {
        float t = segment_aabb3d_hit_t(gx, gy, gz, target->x, ty, target->z, &boxes[i]);
        if (t >= 0.0f && t < 1.0f) {
            return false;
        }
    }

    if (dist <= g->profile.sense_radius) return true;

    float horiz = sqrtf(dx * dx + dz * dz);
    float yaw_to_t = atan2f(dx, dz);
    float pitch_to_t = atan2f(dy, horiz > 1e-5f ? horiz : 1e-5f);

    float dyaw = fabsf(norm_angle(yaw_to_t - g->yaw));
    float dpitch = fabsf(norm_angle(pitch_to_t - g->pitch));

    return (dyaw <= g->profile.fov_half_yaw_rad) && (dpitch <= g->profile.fov_half_pitch_rad);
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
    if (!g) return;
    if (fired) *fired = false;
    if (damage_out) *damage_out = 0.0f;
    if (g->base.state == AI_DEAD) return;

    if (g->base.ammo <= 0) {
        g->base.ammo = g->base.max_ammo > 0 ? g->base.max_ammo : 30;
    }

    GuardTargetInfo t2d = {0};
    bool has_los = false;
    if (target && target->alive) {
        t2d.x = target->x;
        t2d.y = target->y;
        t2d.z = target->z;
        t2d.crouching = target->crouching;
        t2d.alive = target->alive;
        has_los = guard_ai_3d_can_see(g, target, boxes, box_count);
    }

    float prev_x = g->base.x;
    float prev_z = g->base.z;

    /* Følg testens 2D-kerne tæt: kun når 3D-LOS er sand, ser basen spilleren */
    const GuardTargetInfo *t2d_arg = (has_los && target && target->alive) ? &t2d : NULL;
    bool base_fired = false;
    float base_dmg = 0.0f;
    guard_ai_update(&g->base, dt, time_sec, t2d_arg, NULL, 0, &base_fired, &base_dmg);

    /* Hold cover/peek inden for vagtens patrulje-strækning */
    float min_x = g->base.patrol_start_x;
    float max_x = g->base.patrol_end_x;
    if (min_x > max_x) {
        float tmp = min_x;
        min_x = max_x;
        max_x = tmp;
    }
    g->base.x = clampf(g->base.x, min_x, max_x);

    if (g->base.state == AI_COVER) {
        g->crouching = !g->base.is_peeking;
    } else {
        g->crouching = false;
    }

    float target_eye = g->crouching ? g->profile.eye_height_crouch : g->profile.eye_height_stand;
    g->eye_height += (target_eye - g->eye_height) * clampf(dt * 8.0f, 0.0f, 1.0f);

    if (target && target->alive && (g->base.state == AI_ALERT || g->base.is_peeking)) {
        float dx = target->x - g->base.x;
        float dy = (target->y + (target->eye_height > 0.0f ? target->eye_height : 1.5f)) - (g->y + g->eye_height);
        float dz = target->z - g->base.z;
        float horiz = sqrtf(dx * dx + dz * dz);
        float target_yaw = atan2f(dx, dz);
        float target_pitch = atan2f(dy, horiz > 1e-5f ? horiz : 1e-5f);

        float max_turn = g->profile.turn_rate_rad * dt;
        g->yaw = norm_angle(g->yaw + clampf(norm_angle(target_yaw - g->yaw), -max_turn, max_turn));
        g->pitch = norm_angle(g->pitch + clampf(norm_angle(target_pitch - g->pitch), -max_turn, max_turn));
    } else if (g->base.state == AI_INVESTIGATE) {
        float dx = g->base.target_x - g->base.x;
        float dz = g->base.target_z - g->base.z;
        float target_yaw = (fabsf(dx) > 0.05f || fabsf(dz) > 0.05f)
                             ? atan2f(dx, dz)
                             : g->yaw;
        float max_turn = g->profile.turn_rate_rad * dt;
        g->yaw = norm_angle(g->yaw + clampf(norm_angle(target_yaw - g->yaw), -max_turn, max_turn));
        g->pitch += (0.0f - g->pitch) * clampf(dt * 4.0f, 0.0f, 1.0f);
    } else {
        float move_dx = g->base.x - prev_x;
        float move_dz = g->base.z - prev_z;
        float base_yaw = (fabsf(move_dx) > 0.001f || fabsf(move_dz) > 0.001f)
                           ? atan2f(move_dx, move_dz)
                           : ((g->base.patrol_dir >= 0) ? 1.5707963f : -1.5707963f);
        float sweep = (g->base.state == AI_PATROL) ? sinf(time_sec * 1.8f) * 0.35f : 0.0f;
        float max_turn = g->profile.turn_rate_rad * dt;
        g->yaw = norm_angle(g->yaw + clampf(norm_angle((base_yaw + sweep) - g->yaw), -max_turn, max_turn));
        g->pitch += (0.0f - g->pitch) * clampf(dt * 4.0f, 0.0f, 1.0f);
    }

    if (base_fired && has_los) {
        if (fired) *fired = true;
        if (damage_out) *damage_out = (base_dmg > 0.0f) ? base_dmg : g->profile.damage_alert;
    }

    float ox = g->base.x;
    float oy = g->y + g->eye_height;
    float oz = g->base.z;

    float dir_x = cosf(g->pitch) * sinf(g->yaw);
    float dir_y = sinf(g->pitch);
    float dir_z = cosf(g->pitch) * cosf(g->yaw);

    float best_t = g->profile.view_range;
    for (int i = 0; i < box_count; i++) {
        float t = segment_aabb3d_hit_t(
            ox, oy, oz,
            ox + dir_x * best_t,
            oy + dir_y * best_t,
            oz + dir_z * best_t,
            &boxes[i]
        );
        if (t >= 0.0f && t * best_t < best_t) {
            best_t = t * best_t;
        }
    }

    if (aim_end_x) *aim_end_x = ox + dir_x * best_t;
    if (aim_end_y) *aim_end_y = oy + dir_y * best_t;
    if (aim_end_z) *aim_end_z = oz + dir_z * best_t;
}
