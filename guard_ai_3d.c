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

static unsigned int ai_rng_state = 0x9E3779B9u;
static float ai_rand_sym(void) {
    ai_rng_state = ai_rng_state * 1664525u + 1013904223u;
    return (((ai_rng_state >> 8) & 0xFFFFu) / 32768.0f) - 1.0f;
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

static void resolve_3d_boxes(float *x, float *z, float radius, const GuardAABB3D *boxes, int box_count) {
    if (!boxes || box_count <= 0) return;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < box_count; i++) {
            const GuardAABB3D *b = &boxes[i];
            float cx = clampf(*x, b->min_x, b->max_x);
            float cz = clampf(*z, b->min_z, b->max_z);
            float dx = *x - cx;
            float dz = *z - cz;
            float d2 = dx * dx + dz * dz;
            if (d2 < radius * radius) {
                float d = sqrtf(d2);
                if (d > 1e-4f) {
                    float push = radius - d;
                    *x += (dx / d) * push;
                    *z += (dz / d) * push;
                } else {
                    *z += radius;
                }
            }
        }
    }
}

static void move_with_slide(GuardAI3D *g, float mx, float mz, const GuardAABB3D *boxes, int box_count) {
    g->base.x += mx;
    resolve_3d_boxes(&g->base.x, &g->base.z, 0.78f, boxes, box_count);

    g->base.z += mz;
    resolve_3d_boxes(&g->base.x, &g->base.z, 0.78f, boxes, box_count);
}

Guard3DProfile guard_3d_profile_classic(void) {
    Guard3DProfile p;
    p.fov_half_yaw_rad = 72.0f * (3.14159265f / 180.0f);
    p.fov_half_pitch_rad = 48.0f * (3.14159265f / 180.0f);
    p.view_range = 85.0f;
    p.sense_radius = 12.0f;
    p.hearing_radius = 95.0f;

    p.move_speed = 6.2f;
    p.turn_rate_rad = 9.0f;
    p.eye_height_stand = 1.65f;
    p.eye_height_crouch = 1.05f;

    p.max_hp = 100;
    p.cover_hit_threshold = 1;
    p.peek_lateral_offset = 1.8f;
    p.fire_interval_alert = 0.62f;
    p.fire_interval_peek = 0.50f;
    p.damage_alert = 6.5f;
    p.damage_peek = 8.5f;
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

    float dx = g->base.x - src_x;
    float dz = g->base.z - src_z;
    float len = sqrtf(dx * dx + dz * dz);
    float side_sign = (g->base.hits % 2 == 0) ? 1.0f : -1.0f;
    if (len > 0.01f) {
        g->base.cover_x = g->base.x + (-dz / len) * side_sign * 3.0f + (dx / len) * 1.6f;
        g->base.cover_z = g->base.z + (dx / len) * side_sign * 3.0f + (dz / len) * 1.6f;
    } else {
        g->base.cover_x = g->base.x + side_sign * 3.0f;
        g->base.cover_z = g->base.z;
    }
    g->base.has_cover = true;
    g->base.state = AI_COVER;
    g->base.cover_timer = 1.6f;
    g->base.alert_timer = 16.0f;
    g->base.is_peeking = false;
    g->crouching = true;
    g->eye_height = g->profile.eye_height_crouch;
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
    if (g->base.alert_timer > 0.0f) return true;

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
    float saved_cover_timer = g->base.cover_timer;

    const GuardTargetInfo *t2d_arg = (has_los && target && target->alive) ? &t2d : NULL;
    bool base_fired = false;
    float base_dmg = 0.0f;
    guard_ai_update(&g->base, dt, time_sec, t2d_arg, NULL, 0, &base_fired, &base_dmg);

    /* Undgå dobbelt nedtælling af cover_timer hvis guard_ai_update allerede rørte den */
    if (g->base.state == AI_COVER && saved_cover_timer > 0.0f && g->base.cover_timer < saved_cover_timer) {
        g->base.cover_timer = saved_cover_timer - dt;
    }

    if (has_los && target && target->alive) {
        g->base.target_x = target->x;
        g->base.target_z = target->z;
        g->base.alert_timer = 14.0f;
        if (g->base.state == AI_PATROL || g->base.state == AI_IDLE || g->base.state == AI_INVESTIGATE) {
            g->base.state = AI_ALERT;
        }
    } else if (g->base.alert_timer > 0.0f && g->base.state == AI_PATROL) {
        g->base.state = AI_INVESTIGATE;
    }

    if (target && target->alive && g->base.state == AI_ALERT) {
        float dx = target->x - g->base.x;
        float dz = target->z - g->base.z;
        float dist = sqrtf(dx * dx + dz * dz);
        float preferred_dist = has_los ? 11.5f : 3.0f;
        if (dist > preferred_dist) {
            float chase_speed = g->profile.move_speed * (has_los ? 0.72f : 0.92f);
            move_with_slide(g, (dx / dist) * chase_speed * dt, (dz / dist) * chase_speed * dt, boxes, box_count);
        } else if (has_los && dist > 0.2f) {
            float strafe_dir = (sinf(time_sec * 1.4f + g->base.patrol_z) >= 0.0f) ? 1.0f : -1.0f;
            move_with_slide(g,
                (-dz / dist) * strafe_dir * g->profile.move_speed * 0.35f * dt,
                ( dx / dist) * strafe_dir * g->profile.move_speed * 0.35f * dt,
                boxes, box_count);
        }
    } else if (g->base.state == AI_INVESTIGATE) {
        float dx = g->base.target_x - g->base.x;
        float dz = g->base.target_z - g->base.z;
        float dist = sqrtf(dx * dx + dz * dz);
        if (dist > 1.2f) {
            move_with_slide(g, (dx / dist) * g->profile.move_speed * 0.78f * dt,
                            (dz / dist) * g->profile.move_speed * 0.78f * dt, boxes, box_count);
        }
    } else if (g->base.state == AI_COVER) {
        float dx = g->base.cover_x - g->base.x;
        float dz = g->base.cover_z - g->base.z;
        float dist = sqrtf(dx * dx + dz * dz);
        if (dist > 0.5f && !g->base.is_peeking) {
            move_with_slide(g, (dx / dist) * g->profile.move_speed * 0.95f * dt,
                            (dz / dist) * g->profile.move_speed * 0.95f * dt, boxes, box_count);
        }
        g->base.cover_timer -= dt;
        if (g->base.cover_timer <= 0.6f) {
            g->base.is_peeking = true;
        }
        if (g->base.cover_timer <= 0.0f) {
            g->base.state = AI_ALERT;
            g->base.alert_timer = 12.0f;
            g->base.is_peeking = false;
        }
    }

    resolve_3d_boxes(&g->base.x, &g->base.z, 0.78f, boxes, box_count);

    g->crouching = (g->base.state == AI_COVER && !g->base.is_peeking);
    float target_eye = g->crouching ? g->profile.eye_height_crouch : g->profile.eye_height_stand;
    g->eye_height += (target_eye - g->eye_height) * clampf(dt * 8.0f, 0.0f, 1.0f);

    float ox = g->base.x;
    float oy = g->y + g->eye_height;
    float oz = g->base.z;

    float aim_tx = ox;
    float aim_ty = oy;
    float aim_tz = oz;

    if (target && target->alive && (g->base.state == AI_ALERT || g->base.is_peeking)) {
        float dx = target->x - g->base.x;
        float dy = (target->y + (target->eye_height > 0.0f ? target->eye_height : 1.5f)) - oy;
        float dz = target->z - g->base.z;
        float horiz = sqrtf(dx * dx + dz * dz);
        float target_yaw = atan2f(dx, dz);
        float target_pitch = atan2f(dy, horiz > 1e-5f ? horiz : 1e-5f);

        float max_turn = g->profile.turn_rate_rad * dt;
        g->yaw = norm_angle(g->yaw + clampf(norm_angle(target_yaw - g->yaw), -max_turn, max_turn));
        g->pitch = norm_angle(g->pitch + clampf(norm_angle(target_pitch - g->pitch), -max_turn, max_turn));

        float dist = sqrtf(dx * dx + dy * dy + dz * dz);
        float spread = 0.45f + dist * 0.055f;
        aim_tx = target->x + ai_rand_sym() * spread;
        aim_ty = (target->y + (target->eye_height > 0.0f ? target->eye_height : 1.5f)) + ai_rand_sym() * (spread * 0.55f);
        aim_tz = target->z + ai_rand_sym() * spread;
    } else if (g->base.state == AI_INVESTIGATE) {
        float dx = g->base.target_x - g->base.x;
        float dz = g->base.target_z - g->base.z;
        float target_yaw = (fabsf(dx) > 0.05f || fabsf(dz) > 0.05f) ? atan2f(dx, dz) : g->yaw;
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

    bool can_shoot = has_los && (g->base.state == AI_ALERT || g->base.is_peeking);
    bool should_fire = base_fired;
    if (!should_fire && can_shoot && g->base.fire_cooldown <= 0.0f && g->base.ammo > 0) {
        g->base.ammo -= 1;
        g->base.fire_cooldown = g->base.is_peeking ? g->profile.fire_interval_peek : g->profile.fire_interval_alert;
        should_fire = true;
        base_dmg = g->base.is_peeking ? g->profile.damage_peek : g->profile.damage_alert;
    }

    if (should_fire && can_shoot) {
        if (fired) *fired = true;
        if (damage_out) *damage_out = (base_dmg > 0.0f) ? base_dmg : g->profile.damage_alert;
        if (aim_end_x) *aim_end_x = aim_tx;
        if (aim_end_y) *aim_end_y = aim_ty;
        if (aim_end_z) *aim_end_z = aim_tz;
        return;
    }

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
