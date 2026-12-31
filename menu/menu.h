#ifndef AGENT_VITA_MENU_H
#define AGENT_VITA_MENU_H

#include <psp2/ctrl.h>
#include <stdbool.h>

typedef enum {
    MENU_SCREEN_TITLE = 0,
    MENU_SCREEN_CONTROLS,
    MENU_SCREEN_PLAYING
} MenuScreen;

typedef enum {
    MENU_DIFF_OPERATIVE = 0,
    MENU_DIFF_AGENT,
    MENU_DIFF_00_AGENT
} MenuDifficulty;

typedef struct {
    void (*push_rect_2d)(float x0, float y0, float x1, float y1, float r, float g, float b);
    void (*mesh_reset)(void);
    void (*mesh_flush)(void);
    void (*draw_text)(float x, float y, const char *text, float r, float g, float b);
    void (*play_ui_sound)(float freq, float env);
    void (*on_deploy)(void);
} MenuCallbacks;

typedef struct {
    MenuScreen screen;
    MenuDifficulty difficulty;
    int selected_index;
    float nav_cooldown;
} MenuState;

void menu_init(MenuState *state);
void menu_update(
    MenuState *state,
    const SceCtrlData *pad,
    const SceCtrlData *prev_pad,
    float dt,
    const MenuCallbacks *cb
);
void menu_draw_overlay(
    const MenuState *state,
    int screen_w,
    int screen_h,
    int guard_count,
    float world_time,
    const MenuCallbacks *cb
);
float menu_damage_scale(MenuDifficulty diff);
float menu_rate_scale(MenuDifficulty diff);

#endif
