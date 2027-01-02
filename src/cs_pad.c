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
#include "cs_prompt.h"
#include "cs_settings.h"

/* the toolkit's input/sdl3_pads.h, whose header brings the Xbox's own types */
extern int  (*xbox_pad_touch)(XINPUT_GAMEPAD *g, int there);
extern int  (*xbox_pad_in_front)(void);
extern int  (*xbox_pad_motion_wanted)(void);
extern void (*xbox_pad_motion)(const float gyro[3], const float accel[3], float dt);
extern volatile int xbox_rumble_off;

int (*cs_pad_screen)(void *g, int there);

/* How the game turns the view (its look update at 0019E1F0): sideways 100 degrees a second times the stick's place
 * SQUARED, up and down 60. A stick at its edge for a quarter of a second turns 1.5 times as fast, growing to 3.5 times a
 * second later; the Fast look button makes sideways 3.5 times at once. A scope slows all of it. So: what was asked for is
 * kept as degrees still to turn, and the stick goes where the game turns them in the next moment. */
#define RATE_X     100.0f
#define RATE_Y     60.0f
#define FAST       3.5f
#define SETTLE     0.045f               /* seconds in which what is left is turned */
#define KEEP       0.30f                /* at most this many seconds of turning are kept for later; */
#define KEEP_Y     0.50f                /* more up and down, which the game turns slowly */
#define FAST_HOLD  300                  /* ms the Fast look button stays down after a finger's last movement */
static volatile LONG s_lock;
static float s_ox, s_oy;                /* degrees still to turn */
static DWORD s_finger_at;
static LARGE_INTEGER s_was;
static float s_edge;                    /* seconds the stick has been at its edge */

static void lock(void) { while (InterlockedExchange(&s_lock, 1)) Sleep(0); }
static void unlock(void) { InterlockedExchange(&s_lock, 0); }
static int playing(void) { return cs_mouse_in_play() && !cs_mouse_in_menu() && !cs_overlay_active(); }

static void turn(float right, float down, int finger)
{
    if (!playing()) return;
    if (cs_mouse_exact()) { cs_mouse_turn(right, down); return; }
    lock();
    s_ox += right; s_oy += down;
    if (finger) { s_finger_at = GetTickCount(); if (!s_finger_at) s_finger_at = 1; }
    unlock();
}
void cs_pad_look(float right, float down) { turn(right, down, 1); }

static SHORT stick(float v)             /* past the game's dead zone from the first movement on */
{
    if (fabsf(v) < 0.02f) return 0;
    v = v > 0 ? 0.24f + v * 0.76f : -0.24f + v * 0.76f;
    return (SHORT)((v > 1 ? 1 : v < -1 ? -1 : v) * 32767);
}
static float place(float left, float rate)      /* the stick's place that turns what is left in SETTLE seconds */
{
    float v = sqrtf(fabsf(left) / SETTLE / rate);
    if (v > 1) v = 1;
    return left < 0 ? -v : v;
}
static float keep(float v, float most) { return v > most ? most : v < -most ? -most : v; }
static void look_stick(XINPUT_GAMEPAD *g)
{
    LARGE_INTEGER now, f;
    float dt, x, y, rx, ry, boost = 1;
    int fast;
    QueryPerformanceCounter(&now); QueryPerformanceFrequency(&f);
    dt = (float)((double)(now.QuadPart - s_was.QuadPart) / (double)f.QuadPart);
    s_was = now;
    if (dt > 0.05f) dt = 0.05f;
    lock();
    if (!playing() || abs(g->sThumbRX) >= 8000 || abs(g->sThumbRY) >= 8000) s_ox = s_oy = 0;
    fast = s_finger_at && GetTickCount() - s_finger_at < FAST_HOLD;
    if (s_edge > 0.25f) { boost = 1.5f + 2.0f * (s_edge - 0.25f); if (boost > FAST) boost = FAST; }
    rx = RATE_X * (fast ? FAST : boost); ry = RATE_Y * boost;
    s_ox = keep(s_ox, rx * KEEP); s_oy = keep(s_oy, ry * KEEP_Y);
    x = place(s_ox, rx); y = place(s_oy, ry);
    s_ox -= rx * x * fabsf(x) * dt; s_oy -= ry * y * fabsf(y) * dt;
    s_edge = x * x + y * y > 0.95f ? s_edge + dt : 0;
    unlock();
    if (fast) g->wButtons |= XINPUT_GAMEPAD_RIGHT_THUMB;
    if (stick(x) || stick(y)) { g->sThumbRX = stick(x); g->sThumbRY = stick(-y); }
}

static const WORD BIT[CS_PAD_ACTIONS] = { XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
    XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB,
    XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START };
enum { B_LT = 6, B_RT = 7 };
/* The button the game has for each action, in the order of the pad options (cs_options.json, pad[0..11]). */
static const int GAME[CS_PAD_ACTIONS] = { 0, B_LT, 8, 9, 10, 11, B_RT, 1, 2, 3, 4, 5 };

void cs_pad_map(int *button)
{
    int i;
    for (i = 0; i < CS_PAD_ACTIONS; i++) button[GAME[i]] = g_cs_settings.pad[i] % CS_PAD_ACTIONS;
}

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

static int in_use(const XINPUT_GAMEPAD *g)
{
    return g->wButtons || g->bLeftTrigger > 60 || g->bRightTrigger > 60 || abs(g->sThumbLX) > 12000 || abs(g->sThumbLY) > 12000 || abs(g->sThumbRX) > 12000 || abs(g->sThumbRY) > 12000;
}

/* The toolkit's hook on the first controller, for every read of it. */
static int merge(XINPUT_GAMEPAD *g, int there)
{
    int on = 0, held = there && in_use(g);
    float dx, dy;
    if (there && playing()) exchange(g);
    if (cs_pad_screen) {
        XINPUT_GAMEPAD was = *g;
        on = cs_pad_screen(g, there);
        cs_prompt_input(held, there, on && memcmp(&was, g, sizeof was) != 0);
    } else cs_prompt_input(held, there, 0);
    if (cs_gyro_wanted() && cs_gyro_take(playing(), 0, &dx, &dy)) turn(dx, -dy, 0);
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

/* A controller plays only while the game is the program in front (RecompLauncher's own menu uses it too), unless
 * settings.ini says [input] background_controllers=1. */
static int pad_in_front(void)
{
    static volatile LONG always = -1;
    if (always < 0) {
        char p[MAX_PATH];
        const char *e = getenv("CS_PAD_BACKGROUND");            /* tests */
        always = e ? atoi(e) != 0 : cs_settings_path("settings.ini", p, sizeof p, 0) && GetPrivateProfileIntA("input", "background_controllers", 0, p) == 1;
    }
    if (always) return 1;
#ifdef _WIN32
    {
        static HWND frame;
        static int asked;
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        if (!fg) return 0;
        if (!asked) {                                           /* the window this copy draws into is another process's (cs_frame.c) */
            char v[32];
            if (GetEnvironmentVariableA("CS_FRAME_HWND", v, sizeof v)) frame = (HWND)(UINT_PTR)_strtoui64(v, NULL, 0);
            asked = 1;
        }
        if (fg == frame) return 1;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }
#else
    {
        extern int port_window_in_front(void);
        return port_window_in_front();
    }
#endif
}

void cs_pad_init(void)
{
    cs_pad_apply();
    xbox_pad_in_front = pad_in_front;
    xbox_pad_motion_wanted = cs_gyro_wanted;
    xbox_pad_motion = motion;
    xbox_pad_touch = merge;
}
