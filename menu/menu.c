#include "menu.h"
#include <math.h>
#include <string.h>

static float menu_deadzone(int v) {
    float f = (v - 128) / 128.0f;
    if (fabsf(f) < 0.16f) return 0.0f;
    return f;
}

static void push_frame_2d(
    const MenuCallbacks *cb,
    float x0, float y0, float x1, float y1,
    float thickness, float r, float g, float b
) {
    cb->push_rect_2d(x0, y0, x1, y0 + thickness, r, g, b);
    cb->push_rect_2d(x0, y1 - thickness, x1, y1, r, g, b);
    cb->push_rect_2d(x0, y0, x0 + thickness, y1, r, g, b);
    cb->push_rect_2d(x1 - thickness, y0, x1, y1, r, g, b);
}

void menu_init(MenuState *state) {
    if (!state) return;
    memset(state, 0, sizeof(*state));
    state->screen = MENU_SCREEN_TITLE;
    state->difficulty = MENU_DIFF_AGENT;
    state->selected_index = 0;
    state->nav_cooldown = 0.0f;
}

float menu_damage_scale(MenuDifficulty diff) {
    switch (diff) {
        case MENU_DIFF_OPERATIVE: return 0.55f;
        case MENU_DIFF_00_AGENT:  return 1.65f;
        default:                  return 1.00f;
    }
}

float menu_rate_scale(MenuDifficulty diff) {
    switch (diff) {
        case MENU_DIFF_OPERATIVE: return 1.30f;
        case MENU_DIFF_00_AGENT:  return 0.72f;
        default:                  return 1.00f;
    }
}

void menu_update(
    MenuState *state,
    const SceCtrlData *pad,
    const SceCtrlData *prev_pad,
    float dt,
    const MenuCallbacks *cb
) {
    if (!state || !pad || !prev_pad || state->screen == MENU_SCREEN_PLAYING) return;

    if (state->nav_cooldown > 0.0f) {
        state->nav_cooldown -= dt;
        if (state->nav_cooldown < 0.0f) state->nav_cooldown = 0.0f;
    }

    bool up_pressed = ((pad->buttons & SCE_CTRL_UP) && !(prev_pad->buttons & SCE_CTRL_UP));
    bool dn_pressed = ((pad->buttons & SCE_CTRL_DOWN) && !(prev_pad->buttons & SCE_CTRL_DOWN));
    float ly = menu_deadzone(pad->ly);

    if (state->screen == MENU_SCREEN_TITLE) {
        if (up_pressed || (ly < -0.55f && state->nav_cooldown <= 0.0f)) {
            state->selected_index = (state->selected_index + 2) % 3;
            state->nav_cooldown = 0.20f;
            if (cb && cb->play_ui_sound) cb->play_ui_sound(660.0f, 0.55f);
        }
        if (dn_pressed || (ly > 0.55f && state->nav_cooldown <= 0.0f)) {
            state->selected_index = (state->selected_index + 1) % 3;
            state->nav_cooldown = 0.20f;
            if (cb && cb->play_ui_sound) cb->play_ui_sound(660.0f, 0.55f);
        }

        if ((pad->buttons & SCE_CTRL_START) && !(prev_pad->buttons & SCE_CTRL_START)) {
            state->screen = MENU_SCREEN_PLAYING;
            if (cb && cb->play_ui_sound) cb->play_ui_sound(1040.0f, 0.85f);
            if (cb && cb->on_deploy) cb->on_deploy();
            return;
        }

        if ((pad->buttons & SCE_CTRL_CROSS) && !(prev_pad->buttons & SCE_CTRL_CROSS)) {
            if (state->selected_index == 0) {
                state->screen = MENU_SCREEN_PLAYING;
                if (cb && cb->play_ui_sound) cb->play_ui_sound(1040.0f, 0.85f);
                if (cb && cb->on_deploy) cb->on_deploy();
            } else if (state->selected_index == 1) {
                state->difficulty = (MenuDifficulty)((state->difficulty + 1) % 3);
                if (cb && cb->play_ui_sound) cb->play_ui_sound(880.0f, 0.70f);
            } else if (state->selected_index == 2) {
                state->screen = MENU_SCREEN_CONTROLS;
                if (cb && cb->play_ui_sound) cb->play_ui_sound(740.0f, 0.65f);
            }
        }
    } else if (state->screen == MENU_SCREEN_CONTROLS) {
        if (((pad->buttons & SCE_CTRL_CIRCLE) && !(prev_pad->buttons & SCE_CTRL_CIRCLE)) ||
            ((pad->buttons & SCE_CTRL_START) && !(prev_pad->buttons & SCE_CTRL_START))) {
            state->screen = MENU_SCREEN_TITLE;
            if (cb && cb->play_ui_sound) cb->play_ui_sound(520.0f, 0.60f);
        }
    }
}

void menu_draw_overlay(
    const MenuState *state,
    int screen_w,
    int screen_h,
    int guard_count,
    float world_time,
    const MenuCallbacks *cb
) {
    if (!state || !cb || !cb->push_rect_2d || !cb->mesh_reset || !cb->mesh_flush) return;
    if (state->screen == MENU_SCREEN_PLAYING) return;

    float sw = (float)screen_w;
    float sh = (float)screen_h;

    cb->mesh_reset();

    cb->push_rect_2d(0.0f, 0.0f, sw, sh, 0.03f, 0.07f, 0.12f);
    cb->push_rect_2d(0.0f, 0.0f, sw, 44.0f, 0.05f, 0.10f, 0.17f);
    cb->push_rect_2d(0.0f, sh - 42.0f, sw, sh, 0.05f, 0.10f, 0.17f);

    float scan_y = fmodf(world_time * 130.0f, sh);
    cb->push_rect_2d(0.0f, scan_y, sw, scan_y + 2.0f, 0.14f, 0.65f, 0.88f);

    float px0 = 84.0f, py0 = 66.0f, px1 = sw - 84.0f, py1 = sh - 62.0f;
    cb->push_rect_2d(px0, py0, px1, py1, 0.06f, 0.13f, 0.21f);
    push_frame_2d(cb, px0, py0, px1, py1, 3.0f, 0.86f, 0.68f, 0.22f);
    push_frame_2d(cb, px0 + 8.0f, py0 + 8.0f, px1 - 8.0f, py1 - 8.0f, 1.5f, 0.20f, 0.62f, 0.82f);

    cb->push_rect_2d(px0 + 26.0f, py0 + 24.0f, px0 + 230.0f, py0 + 42.0f, 0.92f, 0.72f, 0.22f);
    cb->push_rect_2d(px0 + 26.0f, py0 + 50.0f, px0 + 540.0f, py0 + 86.0f, 0.94f, 0.96f, 0.98f);
    cb->push_rect_2d(px0 + 26.0f, py0 + 94.0f, px1 - 26.0f, py0 + 98.0f, 0.86f, 0.68f, 0.22f);

    int shown_guards = guard_count > 16 ? 16 : guard_count;
    for (int i = 0; i < shown_guards; i++) {
        float bx = px1 - 250.0f + i * 20.0f;
        cb->push_rect_2d(bx, py0 + 30.0f, bx + 14.0f, py0 + 42.0f, 0.88f, 0.28f, 0.22f);
    }

    if (state->screen == MENU_SCREEN_TITLE) {
        const float item_x0 = px0 + 36.0f;
        const float item_x1 = px0 + 430.0f;
        const float item_y0[3] = {py0 + 132.0f, py0 + 194.0f, py0 + 256.0f};
        const float item_h = 46.0f;

        for (int i = 0; i < 3; i++) {
            bool sel = (state->selected_index == i);
            float y0 = item_y0[i];
            float y1 = y0 + item_h;

            if (sel) {
                float pulse = 0.85f + 0.15f * sinf(world_time * 8.0f);
                cb->push_rect_2d(item_x0, y0, item_x1, y1, 0.16f * pulse, 0.48f * pulse, 0.68f * pulse);
                push_frame_2d(cb, item_x0, y0, item_x1, y1, 2.5f, 0.98f, 0.80f, 0.26f);
                cb->push_rect_2d(item_x0 - 16.0f, y0 + 11.0f, item_x0 - 4.0f, y1 - 11.0f, 0.98f, 0.80f, 0.26f);
            } else {
                cb->push_rect_2d(item_x0, y0, item_x1, y1, 0.09f, 0.18f, 0.28f);
                push_frame_2d(cb, item_x0, y0, item_x1, y1, 1.5f, 0.22f, 0.42f, 0.56f);
            }

            cb->push_rect_2d(item_x0 + 18.0f, y0 + 16.0f, item_x0 + 150.0f, y0 + 30.0f,
                             sel ? 1.0f : 0.72f, sel ? 0.95f : 0.80f, sel ? 0.65f : 0.88f);

            if (i == 1) {
                int bars = (state->difficulty == MENU_DIFF_OPERATIVE) ? 1
                         : (state->difficulty == MENU_DIFF_AGENT ? 2 : 3);
                for (int b = 0; b < 3; b++) {
                    float bx = item_x1 - 92.0f + b * 26.0f;
                    bool on = (b < bars);
                    float cr = (state->difficulty == MENU_DIFF_00_AGENT) ? 0.95f : 0.22f;
                    float cg = (state->difficulty == MENU_DIFF_00_AGENT) ? 0.30f : 0.86f;
                    float cb_col = (state->difficulty == MENU_DIFF_00_AGENT) ? 0.24f : 0.55f;
                    cb->push_rect_2d(bx, y0 + 11.0f, bx + 19.0f, y1 - 11.0f,
                                     on ? cr : 0.12f, on ? cg : 0.20f, on ? cb_col : 0.28f);
                }
            }
        }

        float bx0 = px0 + 462.0f, by0 = py0 + 132.0f, bx1 = px1 - 26.0f, by1 = py1 - 28.0f;
        cb->push_rect_2d(bx0, by0, bx1, by1, 0.05f, 0.11f, 0.18f);
        push_frame_2d(cb, bx0, by0, bx1, by1, 2.0f, 0.22f, 0.56f, 0.74f);
        cb->push_rect_2d(bx0 + 18.0f, by0 + 18.0f, bx0 + 190.0f, by0 + 34.0f, 0.92f, 0.72f, 0.22f);

        for (int r = 0; r < 5; r++) {
            float ry = by0 + 54.0f + r * 26.0f;
            float rw = (r == 4) ? 160.0f : 265.0f;
            cb->push_rect_2d(bx0 + 18.0f, ry, bx0 + 18.0f + rw, ry + 10.0f, 0.35f, 0.62f, 0.78f);
        }

        cb->push_rect_2d(px0 + 36.0f, py1 - 48.0f, px0 + 66.0f, py1 - 24.0f, 0.24f, 0.66f, 0.95f);
        cb->push_rect_2d(px0 + 76.0f, py1 - 39.0f, px0 + 210.0f, py1 - 33.0f, 0.92f, 0.72f, 0.22f);
    } else {
        const float cx0 = px0 + 34.0f;
        const float cy_rows[6] = {
            py0 + 124.0f, py0 + 162.0f, py0 + 200.0f,
            py0 + 238.0f, py0 + 276.0f, py0 + 314.0f
        };
        const float row_colors[6][3] = {
            {0.22f, 0.86f, 0.52f},
            {0.24f, 0.66f, 0.95f},
            {0.96f, 0.32f, 0.28f},
            {0.95f, 0.76f, 0.22f},
            {0.20f, 0.84f, 0.88f},
            {0.88f, 0.54f, 0.96f},
        };

        for (int i = 0; i < 6; i++) {
            float y = cy_rows[i];
            cb->push_rect_2d(cx0, y, cx0 + 140.0f, y + 26.0f, row_colors[i][0], row_colors[i][1], row_colors[i][2]);
            cb->push_rect_2d(cx0 + 160.0f, y + 6.0f, cx0 + 540.0f, y + 20.0f, 0.78f, 0.86f, 0.94f);
        }

        cb->push_rect_2d(px0 + 34.0f, py1 - 48.0f, px0 + 220.0f, py1 - 24.0f, 0.95f, 0.76f, 0.22f);
    }

    cb->mesh_flush();
}
