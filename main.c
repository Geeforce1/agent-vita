#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <vitaGL.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "guard_ai.h"
#include "guard_ai_3d.h"
#include "menu.h"

#define SCREEN_W 960
#define SCREEN_H 544
#define DEG2RAD(x) ((x) * 0.017453292519943295f)

#define HARBOR_MIN_X -36.0f
#define HARBOR_MAX_X  30.0f
#define HARBOR_MIN_Z -136.0f
#define HARBOR_MAX_Z  98.0f

#define HARBOR_WATER_Y -0.45f
#define HARBOR_QUAY_X  -10.0f

#define NUM_WALLS 29
#define NUM_PLATFORMS 6
#define NUM_GUARDS 10
#define MAX_VERTS 32768
#define PLAYER_RADIUS 0.65f
#define GATE_INTERACT_DIST 5.5f
#define GATE_AUTOCLOSE_DIST 11.0f

#define AUDIO_SAMPLE_RATE 48000
#define AUDIO_GRAIN 1024

typedef struct {
    float x, z;
    float sx, sy, sz;
    float r, g, b;
    bool solid;
} WallBox;

typedef struct {
    float x, z;
    float sx, sz;
    float top_y;
    float r, g, b;
} PlatformBox;

typedef struct {
    GuardAI3D ai;
    float walk_phase;
    float hit_flash;
    float fall_angle;
    float last_aim_end[3];
    bool has_tracer;
    float tracer_timer;
} Guard;

typedef struct {
    float x, y, z;
    float vel_y;
    float eye_height;
    float yaw;
    float pitch;
    float health;
    float max_health;
    float muzzle_flash;
    float recoil;
    float bob_phase;
    float action_flash;
    float hitmarker_timer;
    float move_spread;
    bool grounded;
    bool crouching;
    bool zoomed;
    bool dead;
    int score;
    int hits;
    int shots;
} Player;

typedef struct {
    const char *name;
    float base_x, y, z;
    float slide_offset;
    float slide_max;
    float width;
    float height;
    float thickness;
    float trigger_radius;
    bool is_open;
    bool was_open;
} SlidingGate;

typedef struct {
    int audio_port;
    SceUID thread_id;
    volatile int running;

    volatile float shot_env;
    volatile float punch_env;
    volatile float hit_env;
    volatile float headshot_env;
    volatile float jump_env;
    volatile float crouch_env;
    volatile float land_env;
    volatile float door_env;
    volatile float door_freq;

    unsigned int noise_seed;
    float punch_phase;
    float punch_freq;
    float noise_lp;
    float hit_phase;
    float headshot_phase;
    float jump_phase;
    float jump_freq;
    float crouch_phase;
    float crouch_freq;
    float land_phase;
    float land_freq;
    float land_lp;
    float door_phase;
    float door_lp;
} AudioEngine;

static MenuState menu_state;
static float current_fov = 68.0f;
static float fire_cooldown = 0.0f;

static WallBox walls[NUM_WALLS];
static PlatformBox platforms[NUM_PLATFORMS];
static Guard guards[NUM_GUARDS];
static GuardAABB3D guard_boxes[NUM_WALLS + 2];
static int guard_box_count = 0;
static Player player;
static SlidingGate gates[2];
static float world_time = 0.0f;
static AudioEngine audio_engine;

static GLuint guard_tex = 0;

static float vert_buf[MAX_VERTS * 3];
static float color_buf[MAX_VERTS * 3];
static float uv_buf[MAX_VERTS * 2];
static int vert_count = 0;

static void init_harbor_level(void);
static void push_rect_2d(float x0, float y0, float x1, float y1, float r, float g, float b);
static void mesh_reset(void);
static void mesh_flush(void);

static void audio_play_ui(float freq, float env) {
    (void)freq;
    (void)env;
}

static void draw_glyph_5x7(float x, float y, char ch, float scale, float r, float g, float b) {
    unsigned char c = (unsigned char)ch;
    if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');

    uint8_t rows[7] = {0};
    switch (c) {
        case 'A': rows[0]=0x0E; rows[1]=0x11; rows[2]=0x11; rows[3]=0x1F; rows[4]=0x11; rows[5]=0x11; rows[6]=0x11; break;
        case 'B': rows[0]=0x1E; rows[1]=0x11; rows[2]=0x11; rows[3]=0x1E; rows[4]=0x11; rows[5]=0x11; rows[6]=0x1E; break;
        case 'C': rows[0]=0x0E; rows[1]=0x11; rows[2]=0x10; rows[3]=0x10; rows[4]=0x10; rows[5]=0x11; rows[6]=0x0E; break;
        case 'D': rows[0]=0x1C; rows[1]=0x12; rows[2]=0x11; rows[3]=0x11; rows[4]=0x11; rows[5]=0x12; rows[6]=0x1C; break;
        case 'E': rows[0]=0x1F; rows[1]=0x10; rows[2]=0x10; rows[3]=0x1E; rows[4]=0x10; rows[5]=0x10; rows[6]=0x1F; break;
        case 'F': rows[0]=0x1F; rows[1]=0x10; rows[2]=0x10; rows[3]=0x1E; rows[4]=0x10; rows[5]=0x10; rows[6]=0x10; break;
        case 'G': rows[0]=0x0E; rows[1]=0x11; rows[2]=0x10; rows[3]=0x17; rows[4]=0x11; rows[5]=0x11; rows[6]=0x0F; break;
        case 'H': rows[0]=0x11; rows[1]=0x11; rows[2]=0x11; rows[3]=0x1F; rows[4]=0x11; rows[5]=0x11; rows[6]=0x11; break;
        case 'I': rows[0]=0x1F; rows[1]=0x04; rows[2]=0x04; rows[3]=0x04; rows[4]=0x04; rows[5]=0x04; rows[6]=0x1F; break;
        case 'J': rows[0]=0x07; rows[1]=0x02; rows[2]=0x02; rows[3]=0x02; rows[4]=0x12; rows[5]=0x12; rows[6]=0x0C; break;
        case 'K': rows[0]=0x11; rows[1]=0x12; rows[2]=0x14; rows[3]=0x18; rows[4]=0x14; rows[5]=0x12; rows[6]=0x11; break;
        case 'L': rows[0]=0x10; rows[1]=0x10; rows[2]=0x10; rows[3]=0x10; rows[4]=0x10; rows[5]=0x10; rows[6]=0x1F; break;
        case 'M': rows[0]=0x11; rows[1]=0x1B; rows[2]=0x15; rows[3]=0x15; rows[4]=0x11; rows[5]=0x11; rows[6]=0x11; break;
        case 'N': rows[0]=0x11; rows[1]=0x19; rows[2]=0x15; rows[3]=0x13; rows[4]=0x11; rows[5]=0x11; rows[6]=0x11; break;
        case 'O': rows[0]=0x0E; rows[1]=0x11; rows[2]=0x11; rows[3]=0x11; rows[4]=0x11; rows[5]=0x11; rows[6]=0x0E; break;
        case 'P': rows[0]=0x1E; rows[1]=0x11; rows[2]=0x11; rows[3]=0x1E; rows[4]=0x10; rows[5]=0x10; rows[6]=0x10; break;
        case 'Q': rows[0]=0x0E; rows[1]=0x11; rows[2]=0x11; rows[3]=0x11; rows[4]=0x15; rows[5]=0x12; rows[6]=0x0D; break;
        case 'R': rows[0]=0x1E; rows[1]=0x11; rows[2]=0x11; rows[3]=0x1E; rows[4]=0x14; rows[5]=0x12; rows[6]=0x11; break;
        case 'S': rows[0]=0x0F; rows[1]=0x10; rows[2]=0x10; rows[3]=0x0E; rows[4]=0x01; rows[5]=0x01; rows[6]=0x1E; break;
        case 'T': rows[0]=0x1F; rows[1]=0x04; rows[2]=0x04; rows[3]=0x04; rows[4]=0x04; rows[5]=0x04; rows[6]=0x04; break;
        case 'U': rows[0]=0x11; rows[1]=0x11; rows[2]=0x11; rows[3]=0x11; rows[4]=0x11; rows[5]=0x11; rows[6]=0x0E; break;
        case 'V': rows[0]=0x11; rows[1]=0x11; rows[2]=0x11; rows[3]=0x11; rows[4]=0x11; rows[5]=0x0A; rows[6]=0x04; break;
        case 'W': rows[0]=0x11; rows[1]=0x11; rows[2]=0x11; rows[3]=0x15; rows[4]=0x15; rows[5]=0x1B; rows[6]=0x11; break;
        case 'X': rows[0]=0x11; rows[1]=0x11; rows[2]=0x0A; rows[3]=0x04; rows[4]=0x0A; rows[5]=0x11; rows[6]=0x11; break;
        case 'Y': rows[0]=0x11; rows[1]=0x11; rows[2]=0x0A; rows[3]=0x04; rows[4]=0x04; rows[5]=0x04; rows[6]=0x04; break;
        case 'Z': rows[0]=0x1F; rows[1]=0x01; rows[2]=0x02; rows[3]=0x04; rows[4]=0x08; rows[5]=0x10; rows[6]=0x1F; break;
        case '0': rows[0]=0x0E; rows[1]=0x13; rows[2]=0x15; rows[3]=0x15; rows[4]=0x19; rows[5]=0x11; rows[6]=0x0E; break;
        case '1': rows[0]=0x04; rows[1]=0x0C; rows[2]=0x04; rows[3]=0x04; rows[4]=0x04; rows[5]=0x04; rows[6]=0x1F; break;
        case '2': rows[0]=0x0E; rows[1]=0x11; rows[2]=0x01; rows[3]=0x06; rows[4]=0x08; rows[5]=0x10; rows[6]=0x1F; break;
        case '3': rows[0]=0x1F; rows[1]=0x02; rows[2]=0x04; rows[3]=0x06; rows[4]=0x01; rows[5]=0x11; rows[6]=0x0E; break;
        case '4': rows[0]=0x02; rows[1]=0x06; rows[2]=0x0A; rows[3]=0x12; rows[4]=0x1F; rows[5]=0x02; rows[6]=0x02; break;
        case '5': rows[0]=0x1F; rows[1]=0x10; rows[2]=0x1E; rows[3]=0x01; rows[4]=0x01; rows[5]=0x11; rows[6]=0x0E; break;
        case '6': rows[0]=0x06; rows[1]=0x08; rows[2]=0x10; rows[3]=0x1E; rows[4]=0x11; rows[5]=0x11; rows[6]=0x0E; break;
        case '7': rows[0]=0x1F; rows[1]=0x01; rows[2]=0x02; rows[3]=0x04; rows[4]=0x08; rows[5]=0x08; rows[6]=0x08; break;
        case '8': rows[0]=0x0E; rows[1]=0x11; rows[2]=0x11; rows[3]=0x0E; rows[4]=0x11; rows[5]=0x11; rows[6]=0x0E; break;
        case '9': rows[0]=0x0E; rows[1]=0x11; rows[2]=0x11; rows[3]=0x0F; rows[4]=0x01; rows[5]=0x02; rows[6]=0x0C; break;
        case ':': rows[0]=0x00; rows[1]=0x04; rows[2]=0x04; rows[3]=0x00; rows[4]=0x04; rows[5]=0x04; rows[6]=0x00; break;
        case '-': rows[0]=0x00; rows[1]=0x00; rows[2]=0x00; rows[3]=0x1F; rows[4]=0x00; rows[5]=0x00; rows[6]=0x00; break;
        case '.': rows[0]=0x00; rows[1]=0x00; rows[2]=0x00; rows[3]=0x00; rows[4]=0x00; rows[5]=0x06; rows[6]=0x06; break;
        case '/': rows[0]=0x01; rows[1]=0x02; rows[2]=0x02; rows[3]=0x04; rows[4]=0x08; rows[5]=0x08; rows[6]=0x10; break;
        case '(': rows[0]=0x02; rows[1]=0x04; rows[2]=0x08; rows[3]=0x08; rows[4]=0x08; rows[5]=0x04; rows[6]=0x02; break;
        case ')': rows[0]=0x08; rows[1]=0x04; rows[2]=0x02; rows[3]=0x02; rows[4]=0x02; rows[5]=0x04; rows[6]=0x08; break;
        case '&': rows[0]=0x0C; rows[1]=0x12; rows[2]=0x14; rows[3]=0x08; rows[4]=0x15; rows[5]=0x12; rows[6]=0x0D; break;
        case ' ':
        default:
            return;
    }

    for (int row = 0; row < 7; row++) {
        uint8_t bits = rows[row];
        for (int col = 0; col < 5; col++) {
            if (bits & (1u << (4 - col))) {
                float x0 = x + col * scale;
                float y0 = y + row * scale;
                push_rect_2d(x0, y0, x0 + scale, y0 + scale, r, g, b);
            }
        }
    }
}

static void menu_cb_draw_text(float x, float y, const char *text, float r, float g, float b) {
    if (!text) return;
    const float scale = 2.0f;
    float cx = x;
    float cy = y;

    for (const char *p = text; *p; p++) {
        if (*p == '\n') {
            cx = x;
            cy += 9.0f * scale;
            continue;
        }
        draw_glyph_5x7(cx, cy, *p, scale, r, g, b);
        cx += 6.0f * scale;
    }
}

static void menu_cb_play_ui(float freq, float env) {
    audio_play_ui(freq, env);
}

static void menu_cb_on_deploy(void) {
    init_harbor_level();
    fire_cooldown = 0.0f;
    current_fov = 68.0f;
}

static MenuCallbacks menu_callbacks = {
    .push_rect_2d = push_rect_2d,
    .mesh_reset = mesh_reset,
    .mesh_flush = mesh_flush,
    .draw_text = menu_cb_draw_text,
    .play_ui_sound = menu_cb_play_ui,
    .on_deploy = menu_cb_on_deploy,
};

__attribute__((weak)) int sceShaccCgExtEnableExtensions(void) {
    return 0;
}

__attribute__((weak)) int sceShaccCgExtDisableExtensions(void) {
    return 0;
}

int _newlib_heap_size_user = 64 * 1024 * 1024;
unsigned int sceLibcHeapSize = 8 * 1024 * 1024;

static float fast_noise(unsigned int *seed) {
    *seed = (*seed) * 1664525u + 1013904223u;
    return (((*seed) >> 8) & 0xFFFF) / 32768.0f - 1.0f;
}

static int audio_thread_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;

    int16_t buf[AUDIO_GRAIN * 2];

    while (audio_engine.running) {
        if (audio_engine.audio_port < 0) {
            sceKernelDelayThread(10000);
            continue;
        }

        float shot_env = audio_engine.shot_env;
        float punch_env = audio_engine.punch_env;
        float punch_freq = audio_engine.punch_freq;
        float noise_lp = audio_engine.noise_lp;
        float hit_env = audio_engine.hit_env;
        float headshot_env = audio_engine.headshot_env;
        float jump_env = audio_engine.jump_env;
        float jump_freq = audio_engine.jump_freq;
        float crouch_env = audio_engine.crouch_env;
        float crouch_freq = audio_engine.crouch_freq;
        float land_env = audio_engine.land_env;
        float land_freq = audio_engine.land_freq;
        float land_lp = audio_engine.land_lp;
        float door_env = audio_engine.door_env;
        float door_freq = audio_engine.door_freq;
        float door_lp = audio_engine.door_lp;

        for (int i = 0; i < AUDIO_GRAIN; i++) {
            float sample = 0.0f;

            if (punch_env > 0.0005f) {
                sample += sinf(audio_engine.punch_phase) * punch_env * 0.85f;
                audio_engine.punch_phase += (2.0f * 3.14159265f * punch_freq) / AUDIO_SAMPLE_RATE;
                if (audio_engine.punch_phase > 6.2831853f) audio_engine.punch_phase -= 6.2831853f;
                punch_freq = 42.0f + (punch_freq - 42.0f) * 0.9965f;
                punch_env *= 0.9988f;
            }

            if (shot_env > 0.0005f) {
                float raw_noise = fast_noise(&audio_engine.noise_seed);
                noise_lp += (raw_noise - noise_lp) * 0.28f;
                sample += noise_lp * shot_env * 0.95f;
                shot_env *= 0.99962f;
            }

            if (jump_env > 0.0005f) {
                sample += sinf(audio_engine.jump_phase) * jump_env * 0.22f;
                audio_engine.jump_phase += (2.0f * 3.14159265f * jump_freq) / AUDIO_SAMPLE_RATE;
                if (audio_engine.jump_phase > 6.2831853f) audio_engine.jump_phase -= 6.2831853f;
                jump_freq += 2.2f;
                jump_env *= 0.9985f;
            }

            if (crouch_env > 0.0005f) {
                sample += sinf(audio_engine.crouch_phase) * crouch_env * 0.16f;
                audio_engine.crouch_phase += (2.0f * 3.14159265f * crouch_freq) / AUDIO_SAMPLE_RATE;
                if (audio_engine.crouch_phase > 6.2831853f) audio_engine.crouch_phase -= 6.2831853f;
                crouch_env *= 0.9982f;
            }

            if (land_env > 0.0005f) {
                float raw_noise = fast_noise(&audio_engine.noise_seed);
                land_lp += (raw_noise - land_lp) * 0.08f;
                float thud = sinf(audio_engine.land_phase) * 0.85f + land_lp * 0.35f;
                sample += thud * land_env * 0.55f;
                audio_engine.land_phase += (2.0f * 3.14159265f * land_freq) / AUDIO_SAMPLE_RATE;
                if (audio_engine.land_phase > 6.2831853f) audio_engine.land_phase -= 6.2831853f;
                land_freq = 36.0f + (land_freq - 36.0f) * 0.994f;
                land_env *= 0.9978f;
            }

            if (door_env > 0.0005f) {
                float raw_noise = fast_noise(&audio_engine.noise_seed);
                door_lp += (raw_noise - door_lp) * 0.12f;
                float rumble = sinf(audio_engine.door_phase) * 0.65f + door_lp * 0.55f;
                sample += rumble * door_env * 0.48f;
                audio_engine.door_phase += (2.0f * 3.14159265f * door_freq) / AUDIO_SAMPLE_RATE;
                if (audio_engine.door_phase > 6.2831853f) audio_engine.door_phase -= 6.2831853f;
                door_freq = 58.0f + (door_freq - 58.0f) * 0.9975f;
                door_env *= 0.99945f;
            }

            if (hit_env > 0.0005f) {
                sample += sinf(audio_engine.hit_phase) * hit_env * 0.35f;
                audio_engine.hit_phase += (2.0f * 3.14159265f * 1350.0f) / AUDIO_SAMPLE_RATE;
                if (audio_engine.hit_phase > 6.2831853f) audio_engine.hit_phase -= 6.2831853f;
                hit_env *= 0.9986f;
            }

            if (headshot_env > 0.0005f) {
                sample += sinf(audio_engine.headshot_phase) * headshot_env * 0.42f;
                audio_engine.headshot_phase += (2.0f * 3.14159265f * 2250.0f) / AUDIO_SAMPLE_RATE;
                if (audio_engine.headshot_phase > 6.2831853f) audio_engine.headshot_phase -= 6.2831853f;
                headshot_env *= 0.9982f;
            }

            sample = tanhf(sample * 1.45f);
            int16_t s = (int16_t)(sample * 18000.0f);
            buf[i * 2 + 0] = s;
            buf[i * 2 + 1] = s;
        }

        audio_engine.shot_env = shot_env;
        audio_engine.punch_env = punch_env;
        audio_engine.punch_freq = punch_freq;
        audio_engine.noise_lp = noise_lp;
        audio_engine.hit_env = hit_env;
        audio_engine.headshot_env = headshot_env;
        audio_engine.jump_env = jump_env;
        audio_engine.jump_freq = jump_freq;
        audio_engine.crouch_env = crouch_env;
        audio_engine.land_env = land_env;
        audio_engine.land_freq = land_freq;
        audio_engine.land_lp = land_lp;
        audio_engine.door_env = door_env;
        audio_engine.door_freq = door_freq;
        audio_engine.door_lp = door_lp;

        sceAudioOutOutput(audio_engine.audio_port, buf);
    }

    return sceKernelExitDeleteThread(0);
}

static void audio_init(void) {
    memset(&audio_engine, 0, sizeof(audio_engine));
    audio_engine.noise_seed = 0x5A17C0DEu;
    audio_engine.punch_freq = 195.0f;
    audio_engine.jump_freq = 170.0f;
    audio_engine.crouch_freq = 140.0f;
    audio_engine.land_freq = 115.0f;
    audio_engine.door_freq = 92.0f;

    audio_engine.audio_port = sceAudioOutOpenPort(
        SCE_AUDIO_OUT_PORT_TYPE_BGM,
        AUDIO_GRAIN,
        AUDIO_SAMPLE_RATE,
        SCE_AUDIO_OUT_MODE_STEREO
    );
    if (audio_engine.audio_port < 0) return;

    int vols[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB};
    sceAudioOutSetVolume(
        audio_engine.audio_port,
        SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH,
        vols
    );

    audio_engine.running = 1;
    audio_engine.thread_id = sceKernelCreateThread(
        "agent_audio_thread",
        audio_thread_entry,
        0x10000100,
        0x4000,
        0,
        0,
        NULL
    );

    if (audio_engine.thread_id >= 0) {
        sceKernelStartThread(audio_engine.thread_id, 0, NULL);
    } else {
        audio_engine.running = 0;
        sceAudioOutReleasePort(audio_engine.audio_port);
        audio_engine.audio_port = -1;
    }
}

static void audio_shutdown(void) {
    audio_engine.running = 0;
    if (audio_engine.thread_id >= 0) {
        sceKernelWaitThreadEnd(audio_engine.thread_id, NULL, NULL);
        sceKernelDeleteThread(audio_engine.thread_id);
        audio_engine.thread_id = -1;
    }
    if (audio_engine.audio_port >= 0) {
        sceAudioOutReleasePort(audio_engine.audio_port);
        audio_engine.audio_port = -1;
    }
}

static void audio_play_shot(void) {
    audio_engine.shot_env = 1.0f;
    audio_engine.punch_env = 1.0f;
    audio_engine.punch_freq = 195.0f;
    audio_engine.punch_phase = 0.0f;
}

static void audio_play_hit(bool headshot) {
    if (headshot) {
        audio_engine.headshot_env = 1.0f;
        audio_engine.headshot_phase = 0.0f;
    } else {
        audio_engine.hit_env = 1.0f;
        audio_engine.hit_phase = 0.0f;
    }
}

static void audio_play_jump(void) {
    audio_engine.jump_freq = 170.0f;
    audio_engine.jump_phase = 0.0f;
    audio_engine.jump_env = 0.85f;
}

static void audio_play_crouch(bool crouching) {
    audio_engine.crouch_freq = crouching ? 120.0f : 210.0f;
    audio_engine.crouch_phase = 0.0f;
    audio_engine.crouch_env = 0.85f;
}

static void audio_play_land(float impact_scale) {
    if (impact_scale < 0.25f) impact_scale = 0.25f;
    if (impact_scale > 1.0f) impact_scale = 1.0f;
    audio_engine.land_freq = 115.0f;
    audio_engine.land_phase = 0.0f;
    audio_engine.land_env = impact_scale;
}

static void audio_play_door(bool opening) {
    audio_engine.door_freq = opening ? 110.0f : 72.0f;
    audio_engine.door_phase = 0.0f;
    audio_engine.door_env = 0.90f;
}

static void init_procedural_textures(void) {
    const int W = 128, H = 128;
    uint8_t *tex = (uint8_t *)malloc((size_t)W * H * 3);
    if (!tex) return;

    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            int idx = (y * W + x) * 3;
            int weave = ((x + y) & 3) ? 14 : -10;
            int camo = ((x / 16) * 7 + (y / 12) * 13) % 31;
            int stripe = (y % 32 == 0) ? -22 : 0;
            int v = 215 + weave + camo + stripe;
            if (v < 90) v = 90;
            if (v > 255) v = 255;
            tex[idx + 0] = (uint8_t)v;
            tex[idx + 1] = (uint8_t)(v * 0.96f);
            tex[idx + 2] = (uint8_t)(v * 0.92f);
        }
    }

    glGenTextures(1, &guard_tex);
    glBindTexture(GL_TEXTURE_2D, guard_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, W, H, 0, GL_RGB, GL_UNSIGNED_BYTE, tex);
    free(tex);
}

static void mesh_reset(void) {
    vert_count = 0;
}

static void push_vertex(float x, float y, float z, float r, float g, float b, float u, float v) {
    if (vert_count >= MAX_VERTS) return;
    int i3 = vert_count * 3;
    int i2 = vert_count * 2;
    vert_buf[i3 + 0] = x;
    vert_buf[i3 + 1] = y;
    vert_buf[i3 + 2] = z;
    color_buf[i3 + 0] = r;
    color_buf[i3 + 1] = g;
    color_buf[i3 + 2] = b;
    uv_buf[i2 + 0] = u;
    uv_buf[i2 + 1] = v;
    vert_count++;
}

static void push_quad_3d(float x0, float y0, float z0,
                         float x1, float y1, float z1,
                         float x2, float y2, float z2,
                         float x3, float y3, float z3,
                         float r, float g, float b) {
    push_vertex(x0, y0, z0, r, g, b, 0.0f, 0.0f);
    push_vertex(x1, y1, z1, r, g, b, 1.0f, 0.0f);
    push_vertex(x2, y2, z2, r, g, b, 1.0f, 1.0f);

    push_vertex(x0, y0, z0, r, g, b, 0.0f, 0.0f);
    push_vertex(x2, y2, z2, r, g, b, 1.0f, 1.0f);
    push_vertex(x3, y3, z3, r, g, b, 0.0f, 1.0f);
}

static void push_box(float cx, float cy, float cz, float sx, float sy, float sz,
                     float r, float g, float b) {
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    push_quad_3d(cx - hx, cy - hy, cz + hz, cx + hx, cy - hy, cz + hz,
                 cx + hx, cy + hy, cz + hz, cx - hx, cy + hy, cz + hz, r, g, b);
    push_quad_3d(cx + hx, cy - hy, cz - hz, cx - hx, cy - hy, cz - hz,
                 cx - hx, cy + hy, cz - hz, cx + hx, cy + hy, cz - hz, r * 0.85f, g * 0.85f, b * 0.85f);
    push_quad_3d(cx - hx, cy - hy, cz - hz, cx - hx, cy - hy, cz + hz,
                 cx - hx, cy + hy, cz + hz, cx - hx, cy + hy, cz - hz, r * 0.90f, g * 0.90f, b * 0.90f);
    push_quad_3d(cx + hx, cy - hy, cz + hz, cx + hx, cy - hy, cz - hz,
                 cx + hx, cy + hy, cz - hz, cx + hx, cy + hy, cz + hz, r * 0.90f, g * 0.90f, b * 0.90f);
    push_quad_3d(cx - hx, cy + hy, cz + hz, cx + hx, cy + hy, cz + hz,
                 cx + hx, cy + hy, cz - hz, cx - hx, cy + hy, cz - hz, r * 1.08f, g * 1.08f, b * 1.08f);
    push_quad_3d(cx - hx, cy - hy, cz - hz, cx + hx, cy - hy, cz - hz,
                 cx + hx, cy - hy, cz + hz, cx - hx, cy - hy, cz + hz, r * 0.70f, g * 0.70f, b * 0.70f);
}

static void push_box_yaw(float cx, float cy, float cz, float sx, float sy, float sz,
                         float yaw_rad, float r, float g, float b) {
    float c = cosf(yaw_rad);
    float s = sinf(yaw_rad);
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;

    float local_corners[8][3] = {
        {-hx, -hy,  hz}, { hx, -hy,  hz}, { hx,  hy,  hz}, {-hx,  hy,  hz},
        {-hx, -hy, -hz}, { hx, -hy, -hz}, { hx,  hy, -hz}, {-hx,  hy, -hz},
    };
    float w[8][3];
    for (int i = 0; i < 8; i++) {
        float lx = local_corners[i][0];
        float ly = local_corners[i][1];
        float lz = local_corners[i][2];
        w[i][0] = cx + lx * c + lz * s;
        w[i][1] = cy + ly;
        w[i][2] = cz - lx * s + lz * c;
    }

    int faces[6][4] = {
        {0, 1, 2, 3},
        {5, 4, 7, 6},
        {4, 0, 3, 7},
        {1, 5, 6, 2},
        {3, 2, 6, 7},
        {4, 5, 1, 0},
    };
    float shades[6] = {1.0f, 0.85f, 0.90f, 0.90f, 1.08f, 0.70f};
    for (int f = 0; f < 6; f++) {
        float sh = shades[f];
        int *idx = faces[f];
        push_quad_3d(w[idx[0]][0], w[idx[0]][1], w[idx[0]][2],
                     w[idx[1]][0], w[idx[1]][1], w[idx[1]][2],
                     w[idx[2]][0], w[idx[2]][1], w[idx[2]][2],
                     w[idx[3]][0], w[idx[3]][1], w[idx[3]][2],
                     r * sh, g * sh, b * sh);
    }
}

static void mesh_flush_textured(bool textured) {
    if (vert_count <= 0) return;
    if (textured && guard_tex != 0) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, guard_tex);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(2, GL_FLOAT, 0, uv_buf);
    }
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, vert_buf);
    glColorPointer(3, GL_FLOAT, 0, color_buf);
    glDrawArrays(GL_TRIANGLES, 0, vert_count);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    if (textured && guard_tex != 0) {
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisable(GL_TEXTURE_2D);
    }
    mesh_reset();
}

static void mesh_flush(void) {
    mesh_flush_textured(false);
}

static float deadzone(int v) {
    float f = (v - 128) / 128.0f;
    if (fabsf(f) < 0.16f) return 0.0f;
    return f;
}

static void push_out_box(float wx, float wz, float sx, float sz) {
    float hx = sx * 0.5f;
    float hz = sz * 0.5f;
    float closest_x = wx + fmaxf(-hx, fminf(hx, player.x - wx));
    float closest_z = wz + fmaxf(-hz, fminf(hz, player.z - wz));

    float dx = player.x - closest_x;
    float dz = player.z - closest_z;
    float dist2 = dx * dx + dz * dz;

    if (dist2 < PLAYER_RADIUS * PLAYER_RADIUS) {
        float dist = sqrtf(dist2);
        if (dist > 0.0001f) {
            float push = (PLAYER_RADIUS - dist) / dist;
            player.x += dx * push;
            player.z += dz * push;
        } else {
            player.z += PLAYER_RADIUS;
        }
    }
}

static float get_platform_height_at(float x, float z) {
    float best = 0.0f;
    for (int i = 0; i < NUM_PLATFORMS; i++) {
        const PlatformBox *p = &platforms[i];
        float hx = p->sx * 0.5f + PLAYER_RADIUS * 0.35f;
        float hz = p->sz * 0.5f + PLAYER_RADIUS * 0.35f;
        if (fabsf(x - p->x) <= hx && fabsf(z - p->z) <= hz) {
            if (p->top_y > best) best = p->top_y;
        }
    }
    return best;
}

static float get_ground_height_at(float x, float z) {
    float base_y = 0.0f;
    float plat_y = get_platform_height_at(x, z);
    if (plat_y > base_y) base_y = plat_y;
    return base_y;
}

static bool is_gate_blocking(const SlidingGate *gate) {
    return gate->slide_offset < gate->slide_max * 0.55f;
}

static void resolve_wall_collisions(void) {
    float feet_y = player.y - player.eye_height;

    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < NUM_WALLS; i++) {
            const WallBox *w = &walls[i];
            if (!w->solid) continue;
            push_out_box(w->x, w->z, w->sx, w->sz);
        }

        for (int i = 0; i < NUM_PLATFORMS; i++) {
            const PlatformBox *p = &platforms[i];
            if (feet_y < p->top_y - 0.35f) {
                push_out_box(p->x, p->z, p->sx, p->sz);
            }
        }

        for (int g = 0; g < 2; g++) {
            const SlidingGate *gate = &gates[g];
            if (is_gate_blocking(gate)) {
                float gz = gate->z - gate->slide_offset;
                push_out_box(gate->base_x, gz, gate->width, gate->thickness);
            }
        }

        for (int i = 0; i < NUM_GUARDS; i++) {
            const Guard *gd = &guards[i];
            if (gd->ai.base.state == AI_DEAD) continue;
            float dx = player.x - gd->ai.base.x;
            float dz = player.z - gd->ai.base.z;
            float min_r = PLAYER_RADIUS + 0.72f;
            float d2 = dx * dx + dz * dz;
            if (d2 < min_r * min_r) {
                float d = sqrtf(d2);
                if (d > 1e-4f) {
                    float push = min_r - d;
                    player.x += (dx / d) * push;
                    player.z += (dz / d) * push;
                } else {
                    player.z += min_r;
                }
            }
        }
    }
}

static void rebuild_guard_boxes(void) {
    guard_box_count = 0;
    for (int i = 0; i < NUM_WALLS; i++) {
        const WallBox *w = &walls[i];
        if (!w->solid) continue;
        GuardAABB3D b;
        b.min_x = w->x - w->sx * 0.5f;
        b.max_x = w->x + w->sx * 0.5f;
        b.min_y = 0.0f;
        b.max_y = w->sy;
        b.min_z = w->z - w->sz * 0.5f;
        b.max_z = w->z + w->sz * 0.5f;
        guard_boxes[guard_box_count++] = b;
    }

    for (int g = 0; g < 2; g++) {
        const SlidingGate *gate = &gates[g];
        if (is_gate_blocking(gate)) {
            float gz = gate->z - gate->slide_offset;
            GuardAABB3D b;
            b.min_x = gate->base_x - gate->width * 0.5f;
            b.max_x = gate->base_x + gate->width * 0.5f;
            b.min_y = 0.0f;
            b.max_y = gate->height;
            b.min_z = gz - gate->thickness * 0.5f;
            b.max_z = gz + gate->thickness * 0.5f;
            guard_boxes[guard_box_count++] = b;
        }
    }
}

static void activate_nearby_gate(void) {
    for (int g = 0; g < 2; g++) {
        SlidingGate *gate = &gates[g];
        float dx = player.x - gate->base_x;
        float dz = player.z - gate->z;
        float dist = sqrtf(dx * dx + dz * dz);

        if (dist <= gate->trigger_radius) {
            gate->is_open = !gate->is_open;
            if (gate->is_open != gate->was_open) {
                audio_play_door(gate->is_open);
                gate->was_open = gate->is_open;
            }
            player.action_flash = 0.25f;
            break;
        }
    }
}

static void update_gates(float dt) {
    for (int g = 0; g < 2; g++) {
        SlidingGate *gate = &gates[g];
        float dx = player.x - gate->base_x;
        float dz = player.z - gate->z;
        float dist = sqrtf(dx * dx + dz * dz);

        if (gate->is_open && dist > GATE_AUTOCLOSE_DIST) {
            gate->is_open = false;
            if (gate->is_open != gate->was_open) {
                audio_play_door(false);
                gate->was_open = false;
            }
        }

        float target = gate->is_open ? gate->slide_max : 0.0f;
        float speed = 9.0f;
        if (gate->slide_offset < target) {
            gate->slide_offset += speed * dt;
            if (gate->slide_offset > target) gate->slide_offset = target;
        } else if (gate->slide_offset > target) {
            gate->slide_offset -= speed * dt;
            if (gate->slide_offset < target) gate->slide_offset = target;
        }
    }
}

static void guard_fire_fx(Guard *gd, float aim_x, float aim_y, float aim_z, float dmg_out) {
    gd->last_aim_end[0] = aim_x;
    gd->last_aim_end[1] = aim_y;
    gd->last_aim_end[2] = aim_z;
    gd->has_tracer = true;
    gd->tracer_timer = 0.16f;

    if (dmg_out > 0.0f && !player.dead) {
        player.health = fmaxf(0.0f, player.health - dmg_out);
        if (player.health <= 0.0f) {
            player.dead = true;
        }
    }
}

static void update_guards(float dt) {
    world_time += dt;
    rebuild_guard_boxes();

    GuardTarget3D target;
    target.x = player.x;
    target.y = player.y - player.eye_height;
    target.z = player.z;
    target.eye_height = player.eye_height;
    target.crouching = player.crouching;
    target.alive = (player.health > 0.0f && !player.dead);

    for (int i = 0; i < NUM_GUARDS; i++) {
        Guard *gd = &guards[i];
        GuardAI3D *ai = &gd->ai;

        if (gd->hit_flash > 0.0f) gd->hit_flash = fmaxf(0.0f, gd->hit_flash - dt);
        if (gd->tracer_timer > 0.0f) {
            gd->tracer_timer -= dt;
            if (gd->tracer_timer <= 0.0f) {
                gd->tracer_timer = 0.0f;
                gd->has_tracer = false;
            }
        }

        if (ai->base.state == AI_DEAD) {
            if (gd->fall_angle < 1.35f) {
                gd->fall_angle = fminf(1.35f, gd->fall_angle + dt * 4.5f);
            }
            continue;
        }

        float prev_x = ai->base.x;
        float prev_z = ai->base.z;

        bool fired = false;
        float dmg_out = 0.0f;
        float aim_x = ai->base.x;
        float aim_y = ai->y + ai->eye_height;
        float aim_z = ai->base.z;

        guard_ai_3d_update(
            ai, dt, world_time,
            &target, guard_boxes, guard_box_count,
            &fired, &dmg_out, &aim_x, &aim_y, &aim_z
        );

        if (ai->base.x < HARBOR_QUAY_X + 1.2f) ai->base.x = HARBOR_QUAY_X + 1.2f;
        if (ai->base.x > HARBOR_MAX_X - 1.2f) ai->base.x = HARBOR_MAX_X - 1.2f;
        if (ai->base.z < HARBOR_MIN_Z + 1.2f) ai->base.z = HARBOR_MIN_Z + 1.2f;
        if (ai->base.z > HARBOR_MAX_Z - 1.2f) ai->base.z = HARBOR_MAX_Z - 1.2f;

        ai->y = get_ground_height_at(ai->base.x, ai->base.z);

        float moved = sqrtf((ai->base.x - prev_x) * (ai->base.x - prev_x) +
                            (ai->base.z - prev_z) * (ai->base.z - prev_z));
        if (moved > 0.001f) {
            gd->walk_phase += dt * (ai->base.state == AI_COVER ? 10.5f : 7.8f);
        }

        if (fired) {
            guard_fire_fx(gd, aim_x, aim_y, aim_z, dmg_out);
        }
    }

    for (int i = 0; i < NUM_GUARDS; i++) {
        if (guards[i].ai.base.state == AI_DEAD) continue;
        for (int j = i + 1; j < NUM_GUARDS; j++) {
            if (guards[j].ai.base.state == AI_DEAD) continue;
            float dx = guards[j].ai.base.x - guards[i].ai.base.x;
            float dz = guards[j].ai.base.z - guards[i].ai.base.z;
            float min_d = 1.55f;
            float d2 = dx * dx + dz * dz;
            if (d2 < min_d * min_d) {
                float d = sqrtf(d2);
                if (d > 1e-4f) {
                    float push = (min_d - d) * 0.5f;
                    guards[i].ai.base.x -= (dx / d) * push;
                    guards[i].ai.base.z -= (dz / d) * push;
                    guards[j].ai.base.x += (dx / d) * push;
                    guards[j].ai.base.z += (dz / d) * push;
                }
            }
        }
    }
}

static void init_harbor_level(void) {
    world_time = 0.0f;
    memset(&player, 0, sizeof(player));
    player.x = -2.0f;
    player.eye_height = 2.0f;
    player.y = player.eye_height;
    player.z = 95.0f;
    player.max_health = 100.0f;
    player.health = 100.0f;
    player.grounded = true;
    player.dead = false;

    gates[0].name = "WAREHOUSE_1_GATE";
    gates[0].base_x = 7.5f;
    gates[0].y = 2.6f;
    gates[0].z = -9.0f;
    gates[0].slide_offset = 0.0f;
    gates[0].slide_max = 12.0f;
    gates[0].width = 1.45f;
    gates[0].height = 5.2f;
    gates[0].thickness = 14.0f;
    gates[0].trigger_radius = GATE_INTERACT_DIST;
    gates[0].is_open = false;
    gates[0].was_open = false;

    gates[1].name = "WAREHOUSE_2_GATE";
    gates[1].base_x = 7.5f;
    gates[1].y = 2.6f;
    gates[1].z = -69.5f;
    gates[1].slide_offset = 0.0f;
    gates[1].slide_max = 12.5f;
    gates[1].width = 1.45f;
    gates[1].height = 5.2f;
    gates[1].thickness = 15.0f;
    gates[1].trigger_radius = GATE_INTERACT_DIST;
    gates[1].is_open = false;
    gates[1].was_open = false;

    WallBox wall_defs[NUM_WALLS] = {
        {-14.2f,   72.0f,  4.2f,  3.4f, 22.0f, 0.22f, 0.25f, 0.29f, false},
        {-14.2f,   14.0f,  4.6f,  3.8f, 26.0f, 0.30f, 0.22f, 0.19f, false},
        {-14.2f,  -48.0f,  4.4f,  3.6f, 24.0f, 0.19f, 0.27f, 0.32f, false},
        { -7.5f,   82.0f,  3.0f,  2.6f,  8.5f, 0.56f, 0.24f, 0.19f, true},
        {  1.5f,   64.0f,  3.0f,  2.6f,  9.5f, 0.22f, 0.42f, 0.54f, true},
        { -5.5f,   50.0f,  4.2f,  2.5f,  4.6f, 0.38f, 0.34f, 0.28f, true},
        {  2.2f,   38.0f,  3.2f,  2.6f,  8.0f, 0.48f, 0.42f, 0.22f, true},
        { -8.0f,   30.0f,  2.8f,  2.2f,  3.2f, 0.35f, 0.37f, 0.39f, true},
        { -9.0f,   20.0f,  2.8f, 16.5f,  2.8f, 0.68f, 0.58f, 0.20f, true},
        { -1.0f,   20.0f, 16.0f,  1.3f,  2.2f, 0.62f, 0.52f, 0.18f, true},
        {  7.5f,    1.0f,  1.4f,  7.2f,  6.0f, 0.36f, 0.33f, 0.30f, true},
        {  7.5f,  -19.0f,  1.4f,  7.2f,  6.0f, 0.36f, 0.33f, 0.30f, true},
        { 26.0f,  -10.0f,  1.4f,  7.2f, 28.0f, 0.36f, 0.33f, 0.30f, true},
        { 16.75f,   4.0f, 19.9f,  7.2f,  1.4f, 0.34f, 0.31f, 0.28f, true},
        { 16.75f, -24.0f, 19.9f,  7.2f,  1.4f, 0.34f, 0.31f, 0.28f, true},
        { 14.0f,   -5.0f,  4.2f,  2.4f,  4.2f, 0.45f, 0.37f, 0.27f, true},
        { 21.0f,  -16.0f,  3.4f,  2.2f,  6.4f, 0.42f, 0.35f, 0.25f, true},
        { -6.5f,  -36.0f,  3.2f,  2.5f,  8.5f, 0.26f, 0.34f, 0.40f, true},
        {  1.5f,  -44.0f,  4.4f,  2.4f,  4.2f, 0.40f, 0.36f, 0.30f, true},
        {  7.5f,  -58.0f,  1.4f,  7.6f,  8.0f, 0.31f, 0.34f, 0.37f, true},
        {  7.5f,  -81.0f,  1.4f,  7.6f,  8.0f, 0.31f, 0.34f, 0.37f, true},
        { 27.5f,  -70.0f,  1.4f,  7.6f, 30.0f, 0.31f, 0.34f, 0.37f, true},
        { 17.5f,  -55.0f, 21.4f,  7.6f,  1.4f, 0.29f, 0.32f, 0.35f, true},
        { 17.5f,  -85.0f, 21.4f,  7.6f,  1.4f, 0.29f, 0.32f, 0.35f, true},
        { 15.5f,  -65.0f,  2.2f,  7.6f,  2.2f, 0.38f, 0.41f, 0.44f, true},
        { 15.5f,  -75.0f,  2.2f,  7.6f,  2.2f, 0.38f, 0.41f, 0.44f, true},
        { 22.5f,  -71.0f,  3.8f,  2.5f,  8.0f, 0.54f, 0.27f, 0.22f, true},
        { -7.0f, -104.0f,  4.8f,  2.8f, 11.0f, 0.54f, 0.27f, 0.22f, true},
        { -5.5f, -128.0f,  8.0f, 12.5f,  8.0f, 0.78f, 0.79f, 0.80f, true},
    };
    memcpy(walls, wall_defs, sizeof(wall_defs));

    PlatformBox plat_defs[NUM_PLATFORMS] = {
        { -4.8f,   56.0f, 4.4f, 4.0f, 1.15f, 0.52f, 0.34f, 0.20f},
        {  2.5f,   27.0f, 4.2f, 3.8f, 1.25f, 0.26f, 0.46f, 0.56f},
        { 12.5f,  -12.0f, 4.6f, 4.2f, 1.15f, 0.50f, 0.41f, 0.22f},
        { 19.5f,   -2.0f, 4.2f, 3.8f, 1.35f, 0.54f, 0.45f, 0.24f},
        { -2.5f,  -32.0f, 4.8f, 4.2f, 1.20f, 0.44f, 0.39f, 0.26f},
        { 14.5f,  -70.0f, 4.4f, 4.0f, 1.25f, 0.48f, 0.36f, 0.24f},
    };
    memcpy(platforms, plat_defs, sizeof(plat_defs));

    struct { float x, z, min_x, max_x, speed; } guard_defs[NUM_GUARDS] = {
        {  -2.0f,   86.0f,  -8.0f,  4.0f, 3.2f},
        {  -6.0f,   60.0f, -12.0f,  0.0f, 3.2f},
        {   2.0f,   46.0f,  -4.0f,  8.0f, 3.2f},
        {  -3.0f,   12.0f,  -9.0f,  3.0f, 3.2f},
        {  22.2f,   -7.9f,  16.2f, 28.2f, 3.2f},
        {  20.4f,  -19.6f,  14.4f, 26.4f, 3.2f},
        {  -5.5f,  -48.0f, -11.5f,  0.5f, 3.2f},
        {  14.0f,  -64.0f,   8.0f, 20.0f, 3.2f},
        {  22.0f,  -76.0f,  16.0f, 28.0f, 3.2f},
        {  24.3f, -120.0f,  18.3f, 29.0f, 3.2f},
    };

    Guard3DProfile profile = guard_3d_profile_classic();
    for (int i = 0; i < NUM_GUARDS; i++) {
        Guard *gd = &guards[i];
        float gy = get_ground_height_at(guard_defs[i].x, guard_defs[i].z);
        guard_ai_3d_init(
            &gd->ai, profile,
            guard_defs[i].x, gy, guard_defs[i].z,
            guard_defs[i].min_x, guard_defs[i].max_x, guard_defs[i].z
        );
        gd->ai.base.speed = guard_defs[i].speed;
        gd->ai.base.patrol_dir = (i % 2 == 0) ? 1 : -1;
        gd->walk_phase = i * 1.1f;
        gd->hit_flash = 0.0f;
        gd->fall_angle = 0.0f;
        gd->has_tracer = false;
        gd->tracer_timer = 0.0f;
    }
}

static void setup_harbor_atmosphere(void) {
    glClearColor(0.14f, 0.24f, 0.32f, 1.0f);

    GLfloat fog_color[4] = {0.14f, 0.24f, 0.32f, 1.0f};
    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogfv(GL_FOG_COLOR, fog_color);
    glFogf(GL_FOG_START, 30.0f);
    glFogf(GL_FOG_END, 220.0f);
}

static void draw_harbor_world(void) {
    mesh_reset();

    float span_z = HARBOR_MAX_Z - HARBOR_MIN_Z;
    float mid_z  = (HARBOR_MAX_Z + HARBOR_MIN_Z) * 0.5f;
    float quay_w = HARBOR_MAX_X - HARBOR_QUAY_X;
    float quay_cx = (HARBOR_QUAY_X + HARBOR_MAX_X) * 0.5f;

    push_box(0.0f, HARBOR_WATER_Y - 0.18f, mid_z, 540.0f, 0.36f, 540.0f, 0.05f, 0.21f, 0.31f);

    push_box(quay_cx, -1.75f, mid_z, quay_w, 3.5f, span_z, 0.20f, 0.23f, 0.26f);
    push_box(quay_cx,  0.02f, mid_z, quay_w - 0.6f, 0.06f, span_z, 0.16f, 0.18f, 0.21f);
    push_box(HARBOR_QUAY_X, 0.08f, mid_z, 0.45f, 0.14f, span_z, 0.85f, 0.64f, 0.14f);

    for (int i = 0; i < NUM_WALLS; i++) {
        const WallBox *w = &walls[i];
        bool is_ship = (!w->solid && w->x < HARBOR_QUAY_X);
        float base_y = is_ship ? (HARBOR_WATER_Y + w->sy * 0.38f) : (w->sy * 0.5f);
        push_box(w->x, base_y, w->z, w->sx, w->sy, w->sz, w->r, w->g, w->b);

        if (is_ship) {
            push_box(w->x, HARBOR_WATER_Y + w->sy * 0.82f, w->z, w->sx * 0.55f, 1.2f, w->sz * 0.32f, 0.86f, 0.88f, 0.90f);
        } else if (w->solid && w->sy >= 5.0f) {
            push_box(w->x, 0.35f, w->z, w->sx + 0.14f, 0.7f, w->sz + 0.14f, 0.13f, 0.15f, 0.18f);
            push_box(w->x, w->sy + 0.18f, w->z, w->sx + 0.32f, 0.36f, w->sz + 0.32f, 0.18f, 0.20f, 0.24f);
        }
        if (vert_count > MAX_VERTS - 512) mesh_flush();
    }

    for (int i = 0; i < NUM_PLATFORMS; i++) {
        const PlatformBox *p = &platforms[i];
        push_box(p->x, p->top_y * 0.5f, p->z, p->sx, p->top_y, p->sz, p->r, p->g, p->b);
        push_box(p->x, p->top_y + 0.02f, p->z, p->sx - 0.35f, 0.04f, p->sz - 0.35f,
                 p->r * 1.22f, p->g * 1.22f, p->b * 1.22f);
    }

    for (int g = 0; g < 2; g++) {
        const SlidingGate *gate = &gates[g];
        float gz = gate->z - gate->slide_offset;

        push_box(gate->base_x, gate->height + 0.35f, gate->z, gate->width + 0.5f, 0.7f, gate->thickness + 0.8f, 0.92f, 0.66f, 0.12f);

        if (gate->is_open) {
            push_box(gate->base_x, gate->y, gz, gate->width, gate->height, gate->thickness, 0.12f, 0.78f, 0.86f);
        } else {
            push_box(gate->base_x, gate->y, gz, gate->width, gate->height, gate->thickness, 0.78f, 0.34f, 0.12f);
        }
        push_box(gate->base_x, 0.55f, gz, gate->width + 0.18f, 0.45f, gate->thickness + 0.12f, 0.96f, 0.76f, 0.14f);
    }

    mesh_flush();
}

static void draw_guards(void) {
    mesh_reset();

    for (int i = 0; i < NUM_GUARDS; i++) {
        const Guard *gd = &guards[i];
        const GuardAI3D *ai = &gd->ai;
        GuardAIState st = ai->base.state;

        float gx = ai->base.x;
        float gz = ai->base.z;
        float yaw = ai->yaw;
        float c = cosf(yaw);
        float s = sinf(yaw);

        float fall = gd->fall_angle;
        float cf = cosf(fall);
        float sf = sinf(fall);

        float swing = (st == AI_DEAD) ? 0.0f : sinf(gd->walk_phase) * 0.42f;
        float crouch_drop = (st == AI_DEAD) ? -0.35f : (ai->crouching ? -0.45f : 0.0f);
        float base_y = ai->y + crouch_drop;

        float flash = (gd->hit_flash > 0.0f) ? 1.0f : 0.0f;

        float base_r = 0.24f, base_g = 0.31f, base_b = 0.37f;
        switch (i % 3) {
            case 0: base_r = 0.24f; base_g = 0.31f; base_b = 0.37f; break;
            case 1: base_r = 0.34f; base_g = 0.28f; base_b = 0.23f; break;
            case 2: base_r = 0.25f; base_g = 0.34f; base_b = 0.28f; break;
        }
        if (st == AI_ALERT) { base_r = 0.56f; base_g = 0.24f; base_b = 0.18f; }
        else if (st == AI_COVER) { base_r = 0.60f; base_g = 0.46f; base_b = 0.16f; }
        if (flash) { base_r = 1.0f; base_g = 0.92f; base_b = 0.55f; }

        for (int side = -1; side <= 1; side += 2) {
            float lx = side * 0.23f;
            float lz = (side < 0) ? swing : -swing;
            float ly = 0.50f;
            float rot_y = ly * cf - lz * sf;
            float rot_z = ly * sf + lz * cf;
            float wx = gx + lx * c + rot_z * s;
            float wz = gz - lx * s + rot_z * c;
            push_box_yaw(wx, base_y + rot_y, wz, 0.25f, 1.00f, 0.27f, yaw,
                         base_r * 0.55f, base_g * 0.55f, base_b * 0.55f);
        }

        float torso_y = 1.48f * cf;
        float torso_z = 1.48f * sf;
        push_box_yaw(gx + torso_z * s, base_y + torso_y, gz + torso_z * c,
                     0.76f, 0.94f, 0.44f, yaw, base_r, base_g, base_b);

        float vest_y = 1.50f * cf;
        float vest_z = (1.48f * sf) + (0.04f * cf);
        push_box_yaw(gx + vest_z * s, base_y + vest_y, gz + vest_z * c,
                     0.84f, 0.72f, 0.50f, yaw, 0.11f, 0.13f, 0.16f);

        float head_y = 2.24f * cf;
        float head_z = 2.24f * sf;
        push_box_yaw(gx + head_z * s, base_y + head_y, gz + head_z * c,
                     0.42f, 0.42f, 0.42f, yaw, 0.86f, 0.69f, 0.56f);

        float helm_y = (2.24f + 0.16f) * cf;
        float helm_z = (2.24f * sf) - (0.16f * sf);
        push_box_yaw(gx + helm_z * s, base_y + helm_y, gz + helm_z * c,
                     0.52f, 0.28f, 0.52f, yaw, base_r * 0.82f, base_g * 0.82f, base_b * 0.82f);

        float vis_y = (2.24f + 0.03f) * cf;
        float vis_z = (2.24f * sf) + (0.24f * cf);
        push_box_yaw(gx + vis_z * s, base_y + vis_y, gz + vis_z * c,
                     0.46f, 0.15f, 0.08f, yaw, 0.12f, 0.76f, 0.96f);

        if (gd->has_tracer && st != AI_DEAD) {
            float ox = gx + 0.35f * s;
            float oy = ai->y + ai->eye_height;
            float oz = gz + 0.35f * c;
            float tx_e = gd->last_aim_end[0];
            float ty_e = gd->last_aim_end[1];
            float tz_e = gd->last_aim_end[2];
            float dx = tx_e - ox, dy = ty_e - oy, dz = tz_e - oz;
            float len = sqrtf(dx * dx + dy * dy + dz * dz);
            if (len > 0.5f) {
                float beam_yaw = atan2f(dx, dz);
                push_box_yaw((ox + tx_e) * 0.5f, (oy + ty_e) * 0.5f, (oz + tz_e) * 0.5f,
                             0.12f, 0.12f, len, beam_yaw, 1.0f, 0.48f, 0.12f);
            }
        }

        if (vert_count > MAX_VERTS - 512) mesh_flush_textured(true);
    }

    mesh_flush_textured(true);
}

static bool ray_hits_sphere(float ox, float oy, float oz,
                            float dx, float dy, float dz,
                            float cx, float cy, float cz, float radius,
                            float *out_t) {
    float oc_x = cx - ox;
    float oc_y = cy - oy;
    float oc_z = cz - oz;
    float proj = oc_x * dx + oc_y * dy + oc_z * dz;
    if (proj < 0.0f || proj > *out_t) return false;

    float px = ox + dx * proj;
    float py = oy + dy * proj;
    float pz = oz + dz * proj;
    float ex = px - cx;
    float ey = py - cy;
    float ez = pz - cz;
    float dist2 = ex * ex + ey * ey + ez * ez;
    if (dist2 <= radius * radius) {
        *out_t = proj;
        return true;
    }
    return false;
}

static void fire_weapon(void) {
    if (player.dead) return;

    player.shots++;
    player.muzzle_flash = 0.08f;
    player.recoil = 1.0f;
    audio_play_shot();

    for (int i = 0; i < NUM_GUARDS; i++) {
        Guard *gd = &guards[i];
        if (gd->ai.base.state != AI_DEAD) {
            float hear_radius = gd->ai.profile.hearing_radius;
            if (hear_radius <= 0.0f) hear_radius = 34.0f;
            guard_ai_hear_shot(&gd->ai.base, player.x, player.z, hear_radius);
        }
    }

    float yaw_r = DEG2RAD(player.yaw);
    float pitch_r = DEG2RAD(player.pitch);
    float dir_x = -sinf(yaw_r) * cosf(pitch_r);
    float dir_y = sinf(pitch_r);
    float dir_z = -cosf(yaw_r) * cosf(pitch_r);

    float best_t = 220.0f;
    int best_guard = -1;
    bool best_headshot = false;

    for (int i = 0; i < NUM_GUARDS; i++) {
        Guard *gd = &guards[i];
        if (gd->ai.base.state == AI_DEAD) continue;

        float gx = gd->ai.base.x;
        float gy = gd->ai.y;
        float gz = gd->ai.base.z;

        float t_head = best_t;
        if (ray_hits_sphere(player.x, player.y, player.z, dir_x, dir_y, dir_z,
                            gx, gy + 2.24f, gz, 0.44f, &t_head)) {
            best_t = t_head;
            best_guard = i;
            best_headshot = true;
            continue;
        }

        float t_body = best_t;
        if (ray_hits_sphere(player.x, player.y, player.z, dir_x, dir_y, dir_z,
                            gx, gy + 1.45f, gz, 0.68f, &t_body)) {
            best_t = t_body;
            best_guard = i;
            best_headshot = false;
        }
    }

    if (best_guard >= 0) {
        Guard *gd = &guards[best_guard];
        guard_ai_3d_apply_hit(&gd->ai, 50, best_headshot, player.x, player.y, player.z);
        gd->hit_flash = 0.16f;

        if (gd->ai.base.state == AI_DEAD) {
            player.score += best_headshot ? 200 : 100;
            player.hits++;
        } else {
            player.score += best_headshot ? 100 : 50;
        }
        player.hitmarker_timer = 0.22f;
        audio_play_hit(best_headshot);
    }
}

static void push_rect_2d(float x0, float y0, float x1, float y1, float r, float g, float b) {
    push_vertex(x0, y0, 0.0f, r, g, b, 0.0f, 0.0f);
    push_vertex(x1, y0, 0.0f, r, g, b, 1.0f, 0.0f);
    push_vertex(x1, y1, 0.0f, r, g, b, 1.0f, 1.0f);

    push_vertex(x0, y0, 0.0f, r, g, b, 0.0f, 0.0f);
    push_vertex(x1, y1, 0.0f, r, g, b, 1.0f, 1.0f);
    push_vertex(x0, y1, 0.0f, r, g, b, 0.0f, 1.0f);
}

static void draw_viewmodel(void) {
    if (player.dead) return;

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    float aspect = (float)SCREEN_W / (float)SCREEN_H;
    float fov = DEG2RAD(60.0f);
    float top = tanf(fov * 0.5f) * 0.08f;
    float right = top * aspect;
    glFrustum(-right, right, -top, top, 0.08f, 10.0f);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    float bob_x = cosf(player.bob_phase * 0.5f) * 0.014f * player.move_spread;
    float bob_y = fabsf(sinf(player.bob_phase)) * 0.012f * player.move_spread;
    glTranslatef((player.zoomed ? 0.04f : 0.20f) + bob_x,
                 (player.zoomed ? -0.145f : -0.21f) - bob_y + player.recoil * 0.024f,
                 -0.44f + player.recoil * 0.065f);
    glRotatef(player.recoil * 14.0f, 1.0f, 0.0f, 0.0f);

    mesh_reset();
    push_box(0.0f, -0.055f, 0.085f, 0.048f, 0.11f, 0.062f, 0.18f, 0.19f, 0.22f);
    push_box(0.0f, -0.005f, -0.02f, 0.054f, 0.032f, 0.24f, 0.24f, 0.26f, 0.29f);
    push_box(0.0f, 0.024f, -0.025f, 0.058f, 0.038f, 0.26f, 0.34f, 0.36f, 0.40f);
    if (player.muzzle_flash > 0.0f) {
        push_box(0.0f, 0.024f, -0.235f, 0.075f, 0.075f, 0.045f, 1.0f, 0.82f, 0.28f);
    }
    mesh_flush();
}

static void draw_hud(void) {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, SCREEN_W, SCREEN_H, 0, -1, 1);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);

    float cx = SCREEN_W * 0.5f;
    float cy = SCREEN_H * 0.5f;
    mesh_reset();

    if (!player.dead) {
        float gap = 6.0f + (player.zoomed ? 0.0f : player.move_spread * 7.0f);
        float len = gap + 8.0f;
        push_rect_2d(cx - len, cy - 1.0f, cx - gap, cy + 1.0f, 0.95f, 0.96f, 0.98f);
        push_rect_2d(cx + gap,  cy - 1.0f, cx + len, cy + 1.0f, 0.95f, 0.96f, 0.98f);
        push_rect_2d(cx - 1.0f, cy - len, cx + 1.0f, cy - gap, 0.95f, 0.96f, 0.98f);
        push_rect_2d(cx - 1.0f, cy + gap,  cx + 1.0f, cy + len, 0.95f, 0.96f, 0.98f);

        if (player.hitmarker_timer > 0.0f) {
            push_rect_2d(cx - 12.0f, cy - 12.0f, cx - 5.0f, cy - 5.0f, 1.0f, 0.28f, 0.22f);
            push_rect_2d(cx + 5.0f, cy - 12.0f, cx + 12.0f, cy - 5.0f, 1.0f, 0.28f, 0.22f);
            push_rect_2d(cx - 12.0f, cy + 5.0f, cx - 5.0f, cy + 12.0f, 1.0f, 0.28f, 0.22f);
            push_rect_2d(cx + 5.0f, cy + 5.0f, cx + 12.0f, cy + 12.0f, 1.0f, 0.28f, 0.22f);
        }
    }

    float hp_frac = player.health / (player.max_health > 0.0f ? player.max_health : 100.0f);
    push_rect_2d(20, 14, 190, 22, 0.08f, 0.11f, 0.14f);
    push_rect_2d(20, 14, 20 + hp_frac * 170.0f, 22, player.dead ? 0.85f : 0.20f, player.dead ? 0.18f : 0.86f, player.dead ? 0.18f : 0.48f);

    for (int g = 0; g < 2; g++) {
        float dx = player.x - gates[g].base_x;
        float dz = player.z - gates[g].z;
        float dist = sqrtf(dx * dx + dz * dz);
        if (dist <= gates[g].trigger_radius) {
            push_rect_2d(SCREEN_W - 110 + g * 46, 14, SCREEN_W - 70 + g * 46, 22, 0.98f, 0.80f, 0.22f);
        } else if (gates[g].is_open) {
            push_rect_2d(SCREEN_W - 110 + g * 46, 14, SCREEN_W - 70 + g * 46, 22, 0.22f, 0.90f, 0.95f);
        }
    }

    if (player.dead) {
        push_rect_2d(0, 0, SCREEN_W, SCREEN_H, 0.35f, 0.04f, 0.04f);
        push_rect_2d(cx - 160, cy - 30, cx + 160, cy + 30, 0.10f, 0.10f, 0.12f);
        push_rect_2d(cx - 120, cy - 8,  cx + 120, cy + 8,  0.95f, 0.25f, 0.22f);
    }

    mesh_flush();
    glEnable(GL_DEPTH_TEST);
}

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
    vglInitExtended(0, SCREEN_W, SCREEN_H, 0x200000, SCE_GXM_MULTISAMPLE_NONE);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    setup_harbor_atmosphere();
    init_procedural_textures();

    init_harbor_level();
    audio_init();
    menu_init(&menu_state);

    SceCtrlData pad, prev_pad;
    memset(&prev_pad, 0, sizeof(prev_pad));

    while (1) {
        sceCtrlPeekBufferPositive(0, &pad, 1);

        const float dt = 1.0f / 60.0f;
        if (fire_cooldown > 0.0f) fire_cooldown -= dt;
        if (player.muzzle_flash > 0.0f) player.muzzle_flash -= dt;
        if (player.action_flash > 0.0f) player.action_flash -= dt;
        if (player.hitmarker_timer > 0.0f) player.hitmarker_timer -= dt;
        if (player.recoil > 0.0f) {
            player.recoil -= dt * 5.2f;
            if (player.recoil < 0.0f) player.recoil = 0.0f;
        }

        if (menu_state.screen != MENU_SCREEN_PLAYING) {
            world_time += dt;
            update_gates(dt);
            menu_update(&menu_state, &pad, &prev_pad, dt, &menu_callbacks);

            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            glMatrixMode(GL_PROJECTION);
            glLoadIdentity();
            float aspect = (float)SCREEN_W / (float)SCREEN_H;
            float fov_rad = DEG2RAD(62.0f);
            float top = tanf(fov_rad * 0.5f) * 0.12f;
            float right = top * aspect;
            glFrustum(-right, right, -top, top, 0.12f, 380.0f);

            float cam_angle = world_time * 0.16f;
            float cam_x = 4.0f + sinf(cam_angle) * 18.0f;
            float cam_y = 13.5f + sinf(world_time * 0.45f) * 1.4f;
            float cam_z = 38.0f + cosf(cam_angle) * 34.0f;
            float look_yaw = atan2f(-sinf(cam_angle) * 0.5f, -cosf(cam_angle) * 0.5f) * 57.29578f;

            glMatrixMode(GL_MODELVIEW);
            glLoadIdentity();
            glRotatef(14.0f, 1.0f, 0.0f, 0.0f);
            glRotatef(-look_yaw, 0.0f, 1.0f, 0.0f);
            glTranslatef(-cam_x, -cam_y, -cam_z);

            draw_harbor_world();
            draw_guards();

            glMatrixMode(GL_PROJECTION);
            glLoadIdentity();
            glOrtho(0, SCREEN_W, SCREEN_H, 0, -1, 1);
            glMatrixMode(GL_MODELVIEW);
            glLoadIdentity();
            glDisable(GL_DEPTH_TEST);
            menu_draw_overlay(&menu_state, SCREEN_W, SCREEN_H, NUM_GUARDS, world_time, &menu_callbacks);
            glEnable(GL_DEPTH_TEST);

            vglSwapBuffers(GL_FALSE);
            prev_pad = pad;
            continue;
        }

        if ((pad.buttons & SCE_CTRL_START) && !(prev_pad.buttons & SCE_CTRL_START)) {
            init_harbor_level();
            fire_cooldown = 0.0f;
            current_fov = 68.0f;
        }

        if (!player.dead) {
            if ((pad.buttons & SCE_CTRL_TRIANGLE) && !(prev_pad.buttons & SCE_CTRL_TRIANGLE)) {
                player.crouching = !player.crouching;
                audio_play_crouch(player.crouching);
            }
            if ((pad.buttons & SCE_CTRL_CIRCLE) && !(prev_pad.buttons & SCE_CTRL_CIRCLE)) {
                activate_nearby_gate();
            }
            if ((pad.buttons & SCE_CTRL_CROSS) && !(prev_pad.buttons & SCE_CTRL_CROSS) && player.grounded) {
                player.vel_y = 9.4f;
                player.grounded = false;
                player.crouching = false;
                audio_play_jump();
            }

            player.zoomed = (pad.buttons & SCE_CTRL_LTRIGGER) != 0;
            float target_fov = player.zoomed ? 34.0f : 68.0f;
            current_fov += (target_fov - current_fov) * 0.25f;

            float lx = deadzone(pad.lx);
            float ly = deadzone(pad.ly);
            float rx = deadzone(pad.rx);
            float ry = deadzone(pad.ry);

            float look_scale = player.zoomed ? 0.55f : 1.0f;
            player.yaw   -= rx * 135.0f * look_scale * dt;
            player.pitch -= ry * 85.0f * look_scale * dt;
            if (player.pitch > 55.0f)  player.pitch = 55.0f;
            if (player.pitch < -55.0f) player.pitch = -55.0f;

            float yaw_r = DEG2RAD(player.yaw);
            float fwd_x = -sinf(yaw_r);
            float fwd_z = -cosf(yaw_r);
            float right_x = cosf(yaw_r);
            float right_z = -sinf(yaw_r);

            float move_speed = player.crouching ? 9.5f : 17.5f;
            float move_mag = sqrtf(lx * lx + ly * ly);
            if (move_mag > 1.0f) move_mag = 1.0f;
            float target_spread = player.grounded ? move_mag : (move_mag + 0.6f);
            player.move_spread += (target_spread - player.move_spread) * 0.20f;
            if (move_mag > 0.05f && player.grounded) {
                player.bob_phase += dt * (player.crouching ? 7.5f : 11.5f) * move_mag;
            }

            player.x += (fwd_x * (-ly) + right_x * lx) * move_speed * dt;
            player.z += (fwd_z * (-ly) + right_z * lx) * move_speed * dt;

            resolve_wall_collisions();

            if (player.x < HARBOR_MIN_X + PLAYER_RADIUS) player.x = HARBOR_MIN_X + PLAYER_RADIUS;
            if (player.x > HARBOR_MAX_X - PLAYER_RADIUS) player.x = HARBOR_MAX_X - PLAYER_RADIUS;
            if (player.z < HARBOR_MIN_Z + PLAYER_RADIUS) player.z = HARBOR_MIN_Z + PLAYER_RADIUS;
            if (player.z > HARBOR_MAX_Z - PLAYER_RADIUS) player.z = HARBOR_MAX_Z - PLAYER_RADIUS;

            float ground_y = get_ground_height_at(player.x, player.z);
            float target_eye = ground_y + (player.crouching ? 1.05f : 2.0f);

            float pre_land_vel_y = player.vel_y;
            player.vel_y -= 24.0f * dt;
            player.y += player.vel_y * dt;
            if (player.y <= target_eye) {
                if (!player.grounded && pre_land_vel_y < -4.0f) {
                    audio_play_land(fabsf(pre_land_vel_y) / 14.0f);
                }
                player.y = target_eye;
                player.vel_y = 0.0f;
                player.grounded = true;
            }
            player.eye_height = player.y - ground_y;

            if ((pad.buttons & SCE_CTRL_RTRIGGER) && fire_cooldown <= 0.0f) {
                fire_weapon();
                fire_cooldown = 0.16f;
            }
        } else {
            player.zoomed = false;
            current_fov += (68.0f - current_fov) * 0.25f;
            float ground_y = get_ground_height_at(player.x, player.z);
            float dead_eye = ground_y + 0.55f;
            if (player.y > dead_eye) {
                player.y = fmaxf(dead_eye, player.y - 3.5f * dt);
            }
        }

        update_gates(dt);
        update_guards(dt);

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        float aspect = (float)SCREEN_W / (float)SCREEN_H;
        float fov_rad = DEG2RAD(current_fov);
        float top = tanf(fov_rad * 0.5f) * 0.12f;
        float right = top * aspect;
        glFrustum(-right, right, -top, top, 0.12f, 380.0f);

        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        float bob_offset = (!player.dead && player.grounded) ? (sinf(player.bob_phase) * 0.055f * player.move_spread) : 0.0f;
        glRotatef(-player.pitch, 1.0f, 0.0f, 0.0f);
        glRotatef(-player.yaw, 0.0f, 1.0f, 0.0f);
        glTranslatef(-player.x, -(player.y + bob_offset), -player.z);

        draw_harbor_world();
        draw_guards();
        draw_viewmodel();
        draw_hud();

        vglSwapBuffers(GL_FALSE);
        prev_pad = pad;
    }

    audio_shutdown();
    return 0;
}
