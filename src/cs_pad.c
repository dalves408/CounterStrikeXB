/*
 * cs_pad.c -- the player's controller on its way to the game: each action on the button the player wants (F1, Buttons),
 * gyro aiming, the on-screen controls' looking around, and crouch as a toggle.
 *
 * The buttons are exchanged only while a match is played and no menu is open: the menus say A and B and mean them.
 *
 * Looking around by gyro or finger: with Mouse aim on, the view angles turn by exactly that much (cs_mouse.c), which
 * keeps Xbox Live closed as a mouse does. Without it they are the right stick, held as far over as the movement is
 * fast, so the game turns the view as it does for any controller, on Xbox Live too.
 */
#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <xinput.h>
#include "cs_gyro.h"
#include "cs_mouse.h"
#include "cs_overlay.h"
#include "cs_pad.h"
#include "cs_settings.h"

/* the toolkit's input/sdl3_pads.h, whose header brings the Xbox's own types */
extern int  (*xbox_pad_touch)(XINPUT_GAMEPAD *g, int there);
extern int  (*xbox_pad_motion_wanted)(void);
extern void (*xbox_pad_motion)(const float gyro[3], const float accel[3], float dt);
extern volatile int xbox_rumble_off;

int (*cs_pad_screen)(void *g, int there);

#define FULL_STICK 213.0f               /* degrees a second that are the stick all the way over */
#define LOOK_MS    50                   /* the movement of this long makes the stick's place */
static struct { DWORD t; float x, y; } s_mv[64];
static volatile LONG s_mvn, s_lock;

static void lock(void) { while (InterlockedExchange(&s_lock, 1)) Sleep(0); }
static void unlock(void) { InterlockedExchange(&s_lock, 0); }
static int playing(void) { return cs_mouse_in_play() && !cs_mouse_in_menu() && !cs_overlay_active(); }

void cs_pad_look(float right, float down)
{
    LONG k;
    if (!playing()) return;
    if (cs_mouse_exact()) { cs_mouse_turn(right, down); return; }
    lock();
    k = s_mvn++ & 63;
    s_mv[k].t = GetTickCount(); s_mv[k].x = right; s_mv[k].y = down;
    unlock();
}

static SHORT stick(float v)             /* past the game's dead zone from the first movement on */
{
    if (fabsf(v) < 0.02f) return 0;
    v = v > 0 ? 0.24f + v * 0.76f : -0.24f + v * 0.76f;
    return (SHORT)((v > 1 ? 1 : v < -1 ? -1 : v) * 32767);
}
static void look_stick(XINPUT_GAMEPAD *g)
{
    DWORD now = GetTickCount();
    float x = 0, y = 0;
    int i;
    lock();
    for (i = 0; i < 64; i++) if (s_mv[i].t && now - s_mv[i].t < LOOK_MS) { x += s_mv[i].x; y += s_mv[i].y; }
    unlock();
    if (x == 0 && y == 0) return;
    x /= FULL_STICK * LOOK_MS / 1000.0f; y /= FULL_STICK * LOOK_MS / 1000.0f;
    if (abs(g->sThumbRX) < 8000 && abs(g->sThumbRY) < 8000) { g->sThumbRX = stick(x); g->sThumbRY = stick(-y); }
}

static const WORD BIT[CS_PAD_ACTIONS] = { XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
    XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB,
    XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START };
enum { B_LT = 6, B_RT = 7 };
/* The button the game has for each action, in the order of the pad options (cs_options.json, pad[0..11]). */
static const int GAME[CS_PAD_ACTIONS] = { 0, B_LT, 8, 9, 10, 11, B_RT, 1, 2, 3, 4, 5 };

static void exchange(XINPUT_GAMEPAD *g)
{
    BYTE held[CS_PAD_ACTIONS], lt = 0, rt = 0;
    WORD b = 0;
    int i, same = 1;
    for (i = 0; i < CS_PAD_ACTIONS; i++) same &= g_cs_settings.pad[i] == GAME[i];
    if (same) return;
    for (i = 0; i < CS_PAD_ACTIONS; i++)
        held[i] = i == B_LT ? g->bLeftTrigger : i == B_RT ? g->bRightTrigger : g->wButtons & BIT[i] ? 255 : 0;
    /* BACK and START together open the settings (cs_overlay.c), whatever they do */
    if (held[10] && held[11]) return;
    for (i = 0; i < CS_PAD_ACTIONS; i++) {
        int from = g_cs_settings.pad[i], to = GAME[i];
        BYTE v = held[from % CS_PAD_ACTIONS];
        if (to == B_LT) lt = v;
        else if (to == B_RT) rt = v;
        else if (v > 60) b |= BIT[to];
    }
    g->wButtons = (WORD)((g->wButtons & 0x000F) | b);
    g->bLeftTrigger = lt; g->bRightTrigger = rt;
}

/* The toolkit's hook on the first controller, for every read of it. */
static int merge(XINPUT_GAMEPAD *g, int there)
{
    int on = 0;
    float dx, dy;
    if (there && playing()) exchange(g);
    if (cs_pad_screen) on = cs_pad_screen(g, there);
    if (cs_gyro_wanted() && cs_gyro_take(playing(), 0, &dx, &dy)) cs_pad_look(dx, -dy);
    if ((there || on) && !cs_mouse_exact()) look_stick(g);
    return on;
}

static void motion(const float gyro[3], const float accel[3], float dt)
{
    cs_gyro_accel(accel[0], accel[1], accel[2]);
    cs_gyro_sample(gyro[0], gyro[1], gyro[2], dt);
}

void cs_pad_filter(unsigned char analog[8])
{
    static int down, stand = 1;
    int now = analog[B_LT] > 60;
    if (!g_cs_settings.crouch_toggle || !playing()) { stand = 1; down = now; return; }
    if (now && !down) stand = !stand;
    if (analog[0] > 60) stand = 1;                                  /* a jump stands up */
    down = now;
    analog[B_LT] = stand ? 0 : 255;
}

void cs_pad_apply(void)
{
    xbox_rumble_off = !g_cs_settings.vibration;
    cs_gyro_apply(g_cs_settings.gyro, g_cs_settings.gyro_sens, g_cs_settings.gyro_inv_x, g_cs_settings.gyro_inv_y);
}

void cs_pad_init(void)
{
    cs_pad_apply();
    xbox_pad_motion_wanted = cs_gyro_wanted;
    xbox_pad_motion = motion;
    xbox_pad_touch = merge;
}
