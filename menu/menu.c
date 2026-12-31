#include "menu.h"
#include <math.h>
#include <stdio.h>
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

static void draw_txt(
    const MenuCallbacks *cb,
    float x, float y,
    const char *text,
    float r, float g, float b
) {
    if (cb && cb->draw_text && text) {
        cb->draw_text(x, y, text, r, g, b);
    }
}

static const char *diff_label(MenuDifficulty diff) {
    switch (diff) {
        case MENU_DIFF_OPERATIVE: return "OPERATIVE";
        case MENU_DIFF_00_AGENT:  return "00 AGENT";
        default:                  return "AGENT";
    }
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

    /* Top/bund-bjælker og scanline — drone-kameraet i midten forbliver synligt */
    cb->push_rect_2d(0.0f, 0.0f, sw, 40.0f, 0.05f, 0.10f, 0.17f);
    cb->push_rect_2d(0.0f, sh - 38.0f, sw, sh, 0.05f, 0.10f, 0.17f);

    float scan_y = fmodf(world_time * 130.0f, sh);
    cb->push_rect_2d(0.0f, scan_y, sw, scan_y + 2.0f, 0.14f, 0.65f, 0.88f);

    float px0 = 72.0f, py0 = 56.0f, px1 = sw - 72.0f, py1 = sh - 52.0f;
    push_frame_2d(cb, px0, py0, px1, py1, 3.0f, 0.86f, 0.68f, 0.22f);
    push_frame_2d(cb, px0 + 8.0f, py0 + 8.0f, px1 - 8.0f, py1 - 8.0f, 1.5f, 0.20f, 0.62f, 0.82f);

    cb->push_rect_2d(px0 + 24.0f, py0 + 86.0f, px1 - 24.0f, py0 + 90.0f, 0.86f, 0.68f, 0.22f);

    int shown_guards = guard_count > 16 ? 16 : guard_count;
    for (int i = 0; i < shown_guards; i++) {
        float bx = px1 - 26.0f - (shown_guards - i) * 18.0f;
        cb->push_rect_2d(bx, py0 + 26.0f, bx + 12.0f, py0 + 38.0f, 0.88f, 0.28f, 0.22f);
    }

    if (state->screen == MENU_SCREEN_TITLE) {
        const float item_x0 = px0 + 32.0f;
        const float item_x1 = px0 + 455.0f;
        const float item_y0[3] = {py0 + 120.0f, py0 + 182.0f, py0 + 244.0f};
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
                push_frame_2d(cb, item_x0, y0, item_x1, y1, 1.5f, 0.22f, 0.42f, 0.56f);
            }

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

        float bx0 = px0 + 480.0f, by0 = py0 + 120.0f, bx1 = px1 - 24.0f, by1 = py1 - 24.0f;
        push_frame_2d(cb, bx0, by0, bx1, by1, 2.0f, 0.22f, 0.56f, 0.74f);
    } else {
        const float cx0 = px0 + 32.0f;
        const float cy_rows[6] = {
            py0 + 116.0f, py0 + 154.0f, py0 + 192.0f,
            py0 + 230.0f, py0 + 268.0f, py0 + 306.0f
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
            push_frame_2d(cb, cx0, y, cx0 + 150.0f, y + 26.0f, 1.5f, row_colors[i][0], row_colors[i][1], row_colors[i][2]);
        }
    }

    cb->mesh_flush();

    /* Tekstlag ovenpå rammerne */
    char guard_buf[32];
    snprintf(guard_buf, sizeof(guard_buf), "HOSTILES: %d", guard_count);

    draw_txt(cb, px0 + 24.0f, py0 + 20.0f, "MI6 BRIEFING", 0.92f, 0.72f, 0.22f);
    draw_txt(cb, px0 + 24.0f, py0 + 48.0f, "AGENT VITA - DAM SECTOR", 0.96f, 0.97f, 0.99f);
    draw_txt(cb, px1 - 165.0f, py0 + 48.0f, guard_buf, 0.96f, 0.45f, 0.36f);

    if (state->screen == MENU_SCREEN_TITLE) {
        const char *labels[3] = {"DEPLOY MISSION", "DIFFICULTY", "CONTROLS"};
        const float item_x0 = px0 + 32.0f;
        const float item_y0[3] = {py0 + 120.0f, py0 + 182.0f, py0 + 244.0f};

        for (int i = 0; i < 3; i++) {
            bool sel = (state->selected_index == i);
            draw_txt(
                cb,
                item_x0 + 16.0f,
                item_y0[i] + 14.0f,
                labels[i],
                sel ? 1.0f : 0.72f,
                sel ? 0.90f : 0.80f,
                sel ? 0.40f : 0.88f
            );
        }

        char diff_buf[64];
        snprintf(diff_buf, sizeof(diff_buf), "%s  (x%.2f DMG)", diff_label(state->difficulty), menu_damage_scale(state->difficulty));
        draw_txt(cb, px0 + 225.0f, py0 + 196.0f, diff_buf, 0.75f, 0.95f, 0.82f);

        float bx0 = px0 + 480.0f, by0 = py0 + 120.0f;
        draw_txt(cb, bx0 + 16.0f, by0 + 16.0f, "INTEL", 0.92f, 0.72f, 0.22f);
        draw_txt(cb, bx0 + 16.0f, by0 + 48.0f, "INFILTRATE HARBOR", 0.82f, 0.90f, 0.96f);
        draw_txt(cb, bx0 + 16.0f, by0 + 74.0f, "USE COVER & SOUND", 0.82f, 0.90f, 0.96f);
        draw_txt(cb, bx0 + 16.0f, by0 + 100.0f, "CLEAR ALL GUARDS", 0.82f, 0.90f, 0.96f);

        draw_txt(cb, px0 + 32.0f, py1 - 38.0f, "CROSS: SELECT   START: DEPLOY", 0.92f, 0.72f, 0.22f);
    } else {
        const char *keys[6] = {"L/R STICK", "CROSS", "SQUARE", "R TRIGGER", "TRIANGLE", "CIRCLE"};
        const char *desc[6] = {
            "MOVE & AIM",
            "INTERACT / USE",
            "RELOAD WEAPON",
            "FIRE WEAPON",
            "SWITCH WEAPON",
            "BACK TO MENU"
        };
        const float cx0 = px0 + 32.0f;
        const float cy_rows[6] = {
            py0 + 116.0f, py0 + 154.0f, py0 + 192.0f,
            py0 + 230.0f, py0 + 268.0f, py0 + 306.0f
        };

        for (int i = 0; i < 6; i++) {
            draw_txt(cb, cx0 + 12.0f, cy_rows[i] + 6.0f, keys[i], 0.98f, 0.88f, 0.45f);
            draw_txt(cb, cx0 + 172.0f, cy_rows[i] + 6.0f, desc[i], 0.86f, 0.92f, 0.98f);
        }

        draw_txt(cb, px0 + 32.0f, py1 - 38.0f, "CIRCLE / START: RETURN", 0.92f, 0.72f, 0.22f);
    }
}
