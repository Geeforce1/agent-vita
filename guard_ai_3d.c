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

static float deterministic_spread(float time_sec, float seed_x, float salt) {
    float v = sinf(time_sec * 17.3f + seed_x * 3.7f + salt * 11.1f) * 43758.5453f;
    float frac = v - floorf(v);
    return (frac * 2.0f - 1.0f);
}

static void step_toward(float *x, float *z, float tx, float tz, float step) {
    float dx = tx - *x;
    float dz = tz - *z;
    float d = sqrtf(dx * dx + dz * dz);
    if (d > 0.25f) {
        float use = (step < d) ? step : d;
        *x += (dx / d) * use;
        *z += (dz / d) * use;
    }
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

static void pick_cover_point(
    const GuardAI3D *g,
    const GuardTarget3D *target,
    const GuardAABB3D *boxes,
    int box_count,
    float *out_x,
    float *out_z
) {
    float gx = g->base.x;
    float gz = g->base.z;
    float best_score = 1e9f;
    float best_x = gx;
    float best_z = gz;

    for (int i = 0; i < box_count; i++) {
        const GuardAABB3D *b = &boxes[i];
        float cx = (b->min_x + b->max_x) * 0.5f;
        float cz = (b->min_z + b->max_z) * 0.5f;

        float away_x = cx - target->x;
        float away_z = cz - target->z;
        float len = sqrtf(away_x * away_x + away_z * away_z);
        if (len < 0.01f) continue;
        away_x /= len;
        away_z /= len;

        float hx = (b->max_x - b->min_x) * 0.5f + 1.45f;
        float hz = (b->max_z - b->min_z) * 0.5f + 1.45f;
        float cand_x = cx + away_x * hx;
        float cand_z = cz + away_z * hz;

        float d_guard = hypotf(cand_x - gx, cand_z - gz);
        if (d_guard > 32.0f) continue;

        float d_player = hypotf(cand_x - target->x, cand_z - target->z);
        float score = d_guard * 1.15f - d_player * 0.20f;
        if (score < best_score) {
            best_score = score;
            best_x = cand_x;
            best_z = cand_z;
        }
    }

    if (best_score < 1e8f) {
        *out_x = best_x;
        *out_z = best_z;
    } else {
        float dx = gx - target->x;
        float dz = gz - target->z;
        float d = hypotf(dx, dz);
        if (d < 0.01f) d = 1.0f;
        float side = (g->base.patrol_dir >= 0) ? 1.0f : -1.0f;
        *out_x = gx + (-dz / d) * side * 5.0f + (dx / d) * 2.5f;
        *out_z = gz + ( dx / d) * side * 5.0f + (dz / d) * 2.5f;
    }
}

Guard3DProfile guard_3d_profile_classic(void) {
    Guard3DProfile p;
    memset(&p, 0, sizeof(p));
    p.fov_half_yaw_rad = 1.05f;
    p.fov_half_pitch_rad = 0.65f;
    p.view_range = 58.0f;
    p.sense_radius = 11.0f;
    p.hearing_radius = 34.0f;

    p.move_speed = 3.1f;
    p.turn_rate_rad = 4.5f;
    p.eye_height_stand = 1.85f;
    p.eye_height_crouch = 1.20f;

    p.max_hp = 100;
    p.cover_hit_threshold = 1;
    p.peek_lateral_offset = 1.4f;
    p.fire_interval_alert = 1.05f;
    p.fire_interval_peek = 0.85f;
    p.damage_alert = 3.0f;
    p.damage_peek = 4.0f;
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

    guard_ai_reset(&g->base, x, z, patrol_start_x, patrol_end_x, patrol_z);
    g->base.max_hp = profile.max_hp;
    g->base.hp = profile.max_hp;
    g->base.speed = profile.move_speed;
    g->base.patrol_dir = 1;

    g->y = y;
    g->yaw = 0.0f;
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

    if (g->base.state == AI_DEAD || g->base.hp <= 0) {
        g->base.hp = 0;
        g->base.state = AI_DEAD;
        return;
    }

    g->base.alert_timer = fmaxf(g->base.alert_timer, 10.0f);
    g->base.target_x = src_x;
    g->base.target_z = src_z;

    if (g->base.hits >= g->profile.cover_hit_threshold) {
        g->base.state = AI_COVER;
        g->base.cover_timer = 2.8f;
        g->base.peek_timer = 0.0f;
        g->base.is_peeking = false;
        g->base.has_cover = false;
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

    if (dist > g->profile.sense_radius && g->base.alert_timer <= 0.0f) {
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
    if (g->base.investigate_timer > 0.0f) g->base.investigate_timer -= dt;

    bool can_see = guard_ai_3d_can_see(g, target, boxes, box_count);

    if (can_see && target && target->alive) {
        g->base.target_x = target->x;
        g->base.target_z = target->z;
        g->base.alert_timer = 8.0f;
        if (g->base.state != AI_COVER) {
            g->base.state = AI_ALERT;
        }
    } else if (g->base.alert_timer > 0.0f) {
        if (g->base.state == AI_PATROL) {
            g->base.state = AI_INVESTIGATE;
        }
    } else {
        g->base.state = AI_PATROL;
        g->base.has_cover = false;
        g->base.is_peeking = false;
        g->crouching = false;
        g->eye_height = g->profile.eye_height_stand;
    }

    float speed = (g->base.speed > 0.1f) ? g->base.speed : g->profile.move_speed;

    if (g->base.state == AI_COVER) {
        if (!g->base.has_cover && target && target->alive) {
            pick_cover_point(g, target, boxes, box_count, &g->base.cover_x, &g->base.cover_z);
            g->base.has_cover = true;
        }

        g->base.cover_timer -= dt;
        if (g->base.cover_timer <= 0.0f) {
            g->base.is_peeking = !g->base.is_peeking;
            g->base.cover_timer = g->base.is_peeking ? 1.6f : 2.4f;
            if (!g->base.is_peeking && target && target->alive) {
                pick_cover_point(g, target, boxes, box_count, &g->base.cover_x, &g->base.cover_z);
            }
        }

        g->crouching = !g->base.is_peeking;
        g->eye_height = g->crouching ? g->profile.eye_height_crouch : g->profile.eye_height_stand;

        if (!g->base.is_peeking) {
            step_toward(&g->base.x, &g->base.z, g->base.cover_x, g->base.cover_z, speed * 1.20f * dt);
        } else {
            float strafe = sinf(time_sec * 3.0f + gx) * g->profile.peek_lateral_offset;
            float dx_p = (target ? target->x : g->base.target_x) - g->base.x;
            float dz_p = (target ? target->z : g->base.target_z) - g->base.z;
            float dp = hypotf(dx_p, dz_p);
            if (dp > 0.01f) {
                g->base.x += (-dz_p / dp) * strafe * 0.45f * dt;
                g->base.z += ( dx_p / dp) * strafe * 0.45f * dt;
            }
        }

        float tx = (target && target->alive) ? target->x : g->base.target_x;
        float tz = (target && target->alive) ? target->z : g->base.target_z;
        float ty = (target && target->alive)
            ? (target->y + (target->eye_height > 0.1f ? target->eye_height * 0.75f : 1.2f))
            : (g->y + g->eye_height);
        float dx = tx - g->base.x;
        float dz = tz - g->base.z;
        float dist = hypotf(dx, dz);

        g->yaw = move_toward_angle(g->yaw, atan2f(dx, dz), g->profile.turn_rate_rad * dt);
        g->pitch = clampf(atan2f(ty - (g->y + g->eye_height), dist > 0.001f ? dist : 0.001f), -0.8f, 0.8f);

        if (can_see && g->base.fire_cooldown <= 0.0f) {
            g->base.fire_cooldown = (g->profile.fire_interval_peek > 0.2f) ? g->profile.fire_interval_peek : 0.85f;
            if (fired) *fired = true;

            float spread_r = 1.6f + dist * 0.09f;
            float end_x = tx + deterministic_spread(time_sec, gx, 1.0f) * spread_r;
            float end_y = ty + deterministic_spread(time_sec, gz, 2.0f) * (spread_r * 0.45f);
            float end_z = tz + deterministic_spread(time_sec, gx + gz, 3.0f) * spread_r;

            float hit_r = 1.35f + dist * 0.03f;
            float miss_d = hypotf(end_x - tx, end_z - tz);
            float acc_scale = clampf(1.0f - (miss_d / (hit_r * 2.2f)), 0.0f, 1.0f);
            float falloff = clampf(1.0f - (dist / (g->profile.view_range * 1.15f)), 0.25f, 1.0f);

            if (damage_out) {
                *damage_out = g->profile.damage_peek * (g->base.is_peeking ? 1.0f : 0.60f) * falloff * acc_scale;
            }
            if (aim_end_x) *aim_end_x = end_x;
            if (aim_end_y) *aim_end_y = end_y;
            if (aim_end_z) *aim_end_z = end_z;
        }
    } else if (g->base.state == AI_ALERT) {
        float tx = can_see ? target->x : g->base.target_x;
        float tz = can_see ? target->z : g->base.target_z;
        float ty = (can_see && target->alive)
            ? (target->y + (target->eye_height > 0.1f ? target->eye_height * 0.75f : 1.2f))
            : (g->y + g->eye_height);

        float dx = tx - gx;
        float dz = tz - gz;
        float dist = hypotf(dx, dz);

        g->yaw = move_toward_angle(g->yaw, atan2f(dx, dz), g->profile.turn_rate_rad * dt);
        g->pitch = clampf(atan2f(ty - eye_y, dist > 0.001f ? dist : 0.001f), -0.8f, 0.8f);

        if (dist > 18.0f) {
            step_toward(&g->base.x, &g->base.z, tx, tz, speed * 0.85f * dt);
        } else if (dist < 7.0f) {
            step_toward(&g->base.x, &g->base.z, gx - dx, gz - dz, speed * 0.55f * dt);
        }

        if (can_see && g->base.fire_cooldown <= 0.0f) {
            g->base.fire_cooldown = (g->profile.fire_interval_alert > 0.2f) ? g->profile.fire_interval_alert : 1.05f;
            if (fired) *fired = true;

            float spread_r = 2.2f + dist * 0.12f;
            float end_x = tx + deterministic_spread(time_sec, gx, 4.0f) * spread_r;
            float end_y = ty + deterministic_spread(time_sec, gz, 5.0f) * (spread_r * 0.5f);
            float end_z = tz + deterministic_spread(time_sec, gx - gz, 6.0f) * spread_r;

            float hit_r = 1.25f + dist * 0.025f;
            float miss_d = hypotf(end_x - tx, end_z - tz);
            float acc_scale = clampf(1.0f - (miss_d / (hit_r * 2.4f)), 0.0f, 1.0f);
            float falloff = clampf(1.0f - (dist / (g->profile.view_range * 1.15f)), 0.25f, 1.0f);

            if (damage_out) {
                *damage_out = g->profile.damage_alert * falloff * acc_scale;
            }
            if (aim_end_x) *aim_end_x = end_x;
            if (aim_end_y) *aim_end_y = end_y;
            if (aim_end_z) *aim_end_z = end_z;
        }
    } else if (g->base.state == AI_INVESTIGATE) {
        float dx = g->base.target_x - gx;
        float dz = g->base.target_z - gz;
        float dist = hypotf(dx, dz);
        g->yaw = move_toward_angle(g->yaw, atan2f(dx, dz), g->profile.turn_rate_rad * dt);
        if (dist > 3.0f) {
            step_toward(&g->base.x, &g->base.z, g->base.target_x, g->base.target_z, speed * 0.85f * dt);
        }
    } else {
        if (g->base.patrol_dir == 0) g->base.patrol_dir = 1;
        float min_x = g->base.patrol_start_x;
        float max_x = g->base.patrol_end_x;
        if (min_x > max_x) { float tmp = min_x; min_x = max_x; max_x = tmp; }
        if (max_x - min_x < 1.0f) { min_x = gx - 6.0f; max_x = gx + 6.0f; }

        g->base.x += g->base.patrol_dir * speed * 0.5f * dt;
        if (g->base.x >= max_x) { g->base.x = max_x; g->base.patrol_dir = -1; }
        if (g->base.x <= min_x) { g->base.x = min_x; g->base.patrol_dir =  1; }

        float desired_yaw = (g->base.patrol_dir > 0) ? (M_PI * 0.5f) : (-M_PI * 0.5f);
        g->yaw = move_toward_angle(g->yaw, desired_yaw, g->profile.turn_rate_rad * dt);
    }
}
