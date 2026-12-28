#ifndef GUARD_AI_3D_H
#define GUARD_AI_3D_H

#include <stdbool.h>
#include "guard_ai.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float min_x, min_y, min_z;
    float max_x, max_y, max_z;
} GuardAABB3D;

typedef struct {
    float x, y, z;
    float eye_height;
    bool crouching;
    bool alive;
} GuardTarget3D;

typedef struct {
    float fov_half_yaw_rad;
    float fov_half_pitch_rad;
    float view_range;
    float sense_radius;
    float hearing_radius;

    float move_speed;
    float turn_rate_rad;
    float eye_height_stand;
    float eye_height_crouch;

    int max_hp;
    int cover_hit_threshold;
    float peek_lateral_offset;
    float fire_interval_alert;
    float fire_interval_peek;
    float damage_alert;
    float damage_peek;
} Guard3DProfile;

typedef struct {
    GuardAI base;
    Guard3DProfile profile;

    float y;
    float yaw;
    float pitch;
    float eye_height;
    bool crouching;
} GuardAI3D;

Guard3DProfile guard_3d_profile_classic(void);

void guard_ai_3d_init(
    GuardAI3D *g,
    Guard3DProfile profile,
    float x, float y, float z,
    float patrol_start_x, float patrol_end_x, float patrol_z
);

void guard_ai_3d_apply_hit(
    GuardAI3D *g,
    int base_damage,
    bool headshot,
    float src_x, float src_y, float src_z
);

bool guard_ai_3d_can_see(
    const GuardAI3D *g,
    const GuardTarget3D *target,
    const GuardAABB3D *boxes,
    int box_count
);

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
);

#ifdef __cplusplus
}
#endif

#endif /* GUARD_AI_3D_H */
