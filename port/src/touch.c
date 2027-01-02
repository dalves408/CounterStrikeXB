/* touch.c - the controls on a touch screen. In a match: a stick under the left thumb (it comes to where the thumb
 * lands), the right side of the screen turns the view, and buttons with what they do on them. FIRE turns the view too
 * while it is held and dragged, and DUCK stays down until it is tapped again. In the menus: the stick, the d-pad and the
 * pad's own buttons. What they press is part of the first controller (cs_pad.c, which also turns the view).
 *
 * The player's own layout (F1, Touch, Edit the layout) is in touch_layout.txt in the player's folder: each control of
 * each of the two layouts, the corner it belongs to, how far from it in button sizes, and its size. Controls can be
 * taken away and put back; some (the d-pad's radio messages, fast look) are away at first.
 *
 * The gear at the top opens the settings. With a controller there the controls start hidden: the first touch brings the
 * gear alone for a few seconds, one more touch beside it the rest, and a press on the controller hides them again. Turned
 * off (F1, Touch controls), a touch still brings the gear. CS_TOUCH=1 shows them always, 0 never. (From the Auto Modellista and MvC2 ports.) */
#include <windows.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "xinput.h"
#include "touch.h"
#include "cs_gyro.h"
#include "cs_mouse.h"
#include "cs_pad.h"
#include "cs_settings.h"
#include "cs_ui.h"
#include "cs_lang.h"

enum { STICK, KNOB, FIRE, JUMP, CROUCH, ALT, RELOAD, SWAP, NADE, BUY, DROP, UP, DOWN, LEFT, RIGHT, BA, BB, BX, BY, TL, TR, SCORE, START, MENU, TALK, FAST, N };
enum { LT = 0x10000, RT = 0x20000 };
static const char *const FILE_NAME[N] = { "stick", "", "fire", "jump", "duck", "alt", "use", "gun", "nade", "buy", "drop", "up", "down", "left", "right",
    "a", "b", "x", "y", "l", "r", "back", "start", "f1", "talk", "fast" };
static const struct { const char *name; unsigned press; unsigned color; } K[N] = {
    [STICK] = { "", 0, 0xEBEEFA }, [KNOB] = { "", 0, 0xEBEEFA },
    [FIRE] = { "FIRE", RT, 0xF08080 }, [JUMP] = { "JUMP", XINPUT_GAMEPAD_A, 0xEBEEFA }, [CROUCH] = { "DUCK", LT, 0xEBEEFA },
    [ALT] = { "ALT", XINPUT_GAMEPAD_B, 0xEBEEFA }, [RELOAD] = { "USE", XINPUT_GAMEPAD_X, 0xEBEEFA }, [SWAP] = { "GUN", XINPUT_GAMEPAD_Y, 0xEBEEFA },
    [NADE] = { "NADE", XINPUT_GAMEPAD_LEFT_SHOULDER, 0xEBEEFA }, [DROP] = { "DROP", XINPUT_GAMEPAD_RIGHT_SHOULDER, 0xEBEEFA },   /* black, white */
    [BUY] = { "BUY", XINPUT_GAMEPAD_LEFT_THUMB, 0xF4D860 },
    [UP] = { "^", XINPUT_GAMEPAD_DPAD_UP, 0xEBEEFA }, [DOWN] = { "v", XINPUT_GAMEPAD_DPAD_DOWN, 0xEBEEFA },
    [LEFT] = { "<", XINPUT_GAMEPAD_DPAD_LEFT, 0xEBEEFA }, [RIGHT] = { ">", XINPUT_GAMEPAD_DPAD_RIGHT, 0xEBEEFA },
    [BA] = { "A", XINPUT_GAMEPAD_A, 0x7CD67C }, [BB] = { "B", XINPUT_GAMEPAD_B, 0xF08080 }, [BX] = { "X", XINPUT_GAMEPAD_X, 0x86B4F8 }, [BY] = { "Y", XINPUT_GAMEPAD_Y, 0xF4D860 },
    [TL] = { "L", LT, 0xEBEEFA }, [TR] = { "R", RT, 0xEBEEFA },
    [SCORE] = { "BACK", XINPUT_GAMEPAD_BACK, 0xEBEEFA }, [START] = { "START", XINPUT_GAMEPAD_START, 0xEBEEFA }, [MENU] = { "", 0, 0xE2C62A },
    [TALK] = { "TALK", 0, 0x7CD67C }, [FAST] = { "FAST", XINPUT_GAMEPAD_RIGHT_THUMB, 0xEBEEFA },
};
/* Clear of the game's own: the radar at the top left, the money and ammunition at the bottom.
 * where each is: from which side (-1 left, 0 the middle, 1 right) and edge (-1 top, 1 bottom), in button sizes; the radius */
typedef struct { signed char sx, sy; float x, y, r; unsigned char play, menus; } Place;     /* play, menus: there at first (2: only in a match's own menus) */
static const Place P[N] = {
    [STICK] = { -1, 1, 1.75f, 1.75f, 1.25f, 1, 1 }, [KNOB] = { -1, 1, 1.75f, 1.75f, 0.55f, 1, 1 },
    [FIRE] = { 1, 1, 2.20f, 2.90f, 0.80f, 1, 0 }, [JUMP] = { 1, 1, 0.85f, 1.85f, 0.55f, 1, 0 }, [CROUCH] = { 1, 1, 0.80f, 0.65f, 0.48f, 1, 0 },
    [RELOAD] = { 1, 1, 2.35f, 0.65f, 0.48f, 1, 0 }, [ALT] = { 1, 1, 0.80f, 3.20f, 0.50f, 1, 0 }, [SWAP] = { 1, 1, 1.75f, 4.35f, 0.48f, 1, 0 },
    [NADE] = { 1, 1, 3.15f, 4.15f, 0.42f, 1, 0 }, [BUY] = { -1, -1, 0.80f, 3.70f, 0.45f, 1, 0 }, [DROP] = { -1, -1, 1.90f, 3.70f, 0.42f, 1, 0 },
    [UP] = { -1, 1, 1.75f, 4.55f, 0.36f, 0, 1 }, [DOWN] = { -1, 1, 1.75f, 3.35f, 0.36f, 0, 1 }, [LEFT] = { -1, 1, 1.15f, 3.95f, 0.36f, 0, 1 }, [RIGHT] = { -1, 1, 2.35f, 3.95f, 0.36f, 0, 1 },
    [BA] = { 1, 1, 1.75f, 0.75f, 0.55f, 0, 1 }, [BB] = { 1, 1, 0.75f, 1.75f, 0.55f, 0, 1 }, [BX] = { 1, 1, 2.75f, 1.75f, 0.55f, 0, 1 }, [BY] = { 1, 1, 1.75f, 2.75f, 0.55f, 0, 1 },
    [TL] = { -1, 1, 0.75f, 5.35f, 0.42f, 0, 2 }, [TR] = { 1, 1, 0.75f, 3.35f, 0.42f, 0, 2 },      /* the buy menu's ammunition */
    [SCORE] = { 0, -1, -1.0f, 0.50f, 0.38f, 1, 1 }, [START] = { 0, -1, 0.0f, 0.50f, 0.38f, 1, 1 }, [MENU] = { 0, -1, 1.0f, 0.50f, 0.38f, 1, 1 },
    [TALK] = { -1, -1, 0.80f, 2.60f, 0.45f, 1, 0 }, [FAST] = { 1, 1, 3.30f, 2.90f, 0.42f, 0, 0 },
};

extern void xbox_mic_talk(void);        /* the toolkit's usb_xblc.c */
extern HWND xbox_fb_window(void);

typedef struct { uint64_t id; int on, k, fire; float x, y; } Finger;  /* k: the control it is on, or LOOK */
#define LOOK N
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static Finger s_f[10];
static float s_x[N], s_y[N], s_r[N], s_u;
/* The layouts: 0 playing, 1 menus. */
typedef struct { signed char sx, sy; unsigned char on; float x, y; int size; } Spot;
static Spot s_lay[2][N];
static int s_there; static Uint64 s_gear_at;    /* a controller is there; when a touch brought the gear alone, 0 away */
static int s_edit, s_elay, s_echo = -1, s_eadd, s_scale;  /* editing: which layout, the chosen control, the list of those taken away */
static uint64_t s_efinger; static float s_egx, s_egy; static int s_emoving;
static Spot s_before[2][N];
static unsigned s_ever = 1;
static int s_w, s_h, s_play = -2, s_show = -1, s_used, s_crouch, s_force = -1;
static float s_kx, s_ky, s_bx, s_by;            /* the stick -1..1; where it is now (the thumb's place) */
static unsigned s_down;
static Uint64 s_until[N];                       /* a quick tap is held this long, or the game may not see it */
static Uint64 s_touch_at, s_pad_at, s_tap_at; static float s_tap_x, s_tap_y;
/* 1 in a match, 0 in the main menus, -1 in a match's own menu */
static int playing(void) { return !cs_mouse_in_play() ? 0 : cs_mouse_in_menu() ? -1 : 1; }

/* ---- the layouts ---- */
static void layout_default(int m)
{
    int i;
    for (i = 0; i < N; i++) {
        Spot *p = &s_lay[m][i];
        p->sx = P[i].sx; p->sy = P[i].sy; p->x = P[i].x; p->y = P[i].y; p->size = 100;
        p->on = m ? P[i].menus : P[i].play;
    }
}
static int layout_path(char *p, unsigned n) { return cs_settings_path("touch_layout.txt", p, n, 1); }
static void layout_load(void)
{
    char p[1100], l[160], m[16], k[16];
    float x, y; int sx, sy, size, on, i;
    FILE *f;
    layout_default(0); layout_default(1);
    if (!layout_path(p, sizeof p) || !(f = fopen(p, "r"))) return;
    while (fgets(l, sizeof l, f)) {
        if (sscanf(l, "%15s %15s %d %d %f %f %d %d", m, k, &sx, &sy, &x, &y, &size, &on) != 8) continue;
        for (i = 0; i < N; i++) if (i != KNOB && !strcmp(k, FILE_NAME[i])) {
            Spot *q = &s_lay[!strcmp(m, "menus")][i];
            if (sx < -1 || sx > 1 || sy < -1 || sy > 1 || !(fabsf(x) < 40) || !(fabsf(y) < 40)) break;
            q->sx = (signed char)sx; q->sy = (signed char)sy; q->x = x; q->y = y; q->size = size < 50 ? 50 : size > 250 ? 250 : size; q->on = (unsigned char)(on < 0 || on > 2 ? 0 : on);
        }
    }
    fclose(f);
}
static void layout_save(void)
{
    char p[1100];
    int m, i;
    FILE *f;
    if (!layout_path(p, sizeof p) || !(f = fopen(p, "w"))) return;
    fprintf(f, "# Written by F1, Touch, Edit the layout. Layout, control, side, edge, distance across and down in button sizes, size in percent, shown.\n");
    for (m = 0; m < 2; m++) for (i = 0; i < N; i++) if (i != KNOB) {
        const Spot *q = &s_lay[m][i];
        fprintf(f, "%s %s %d %d %.3f %.3f %d %d\n", m ? "menus" : "play", FILE_NAME[i], q->sx, q->sy, q->x, q->y, q->size, q->on);
    }
    fclose(f);
}

static int layout_now(void) { return s_edit ? s_elay : s_play <= 0; }
static void spots(void)                         /* where the layout's controls are on this screen */
{
    int i, m = layout_now();
    for (i = 0; i < N; i++) {
        const Spot *p = &s_lay[m][i == KNOB ? STICK : i];
        float r = P[i].r * s_u * (float)p->size / 100.0f, u = s_u;
        s_x[i] = p->sx < 0 ? p->x * u : p->sx ? s_w - p->x * u : s_w * 0.5f + p->x * u;
        s_y[i] = p->sy < 0 ? p->y * u : p->sy ? s_h - p->y * u : s_h * 0.5f + p->y * u;
        s_r[i] = r;
        if (s_x[i] < r) s_x[i] = r;
        if (s_x[i] > s_w - r) s_x[i] = s_w - r;
        if (s_y[i] < r) s_y[i] = r;
        if (s_y[i] > s_h - r) s_y[i] = s_h - r;
    }
    s_bx = s_x[STICK]; s_by = s_y[STICK];
}
static void place(int w, int h)                 /* under the lock */
{
    int play = s_edit ? s_play : playing(), scale = g_cs_settings.touch_size;
    float d, u;
    if (w == s_w && h == s_h && play == s_play && scale == s_scale) return;
    if (play != s_play) { memset(s_f, 0, sizeof s_f); s_kx = s_ky = 0; s_down = 0; s_crouch = 0; }
    s_w = w; s_h = h; s_play = play; s_scale = scale;
    d = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    u = 66 * (d > 0 ? d : 1);                   /* about 10 mm, unless the screen is small or huge */
    if (u > h * 0.165f) u = h * 0.165f;
    if (u < h * 0.105f) u = h * 0.105f;
    s_u = u * (float)(scale ? scale : 100) / 100.0f;
    spots();
}
static int there(int i)
{
    int on = s_lay[layout_now()][i == KNOB ? STICK : i].on;
    if (s_edit) return on != 0;
    if (i == TALK && g_cs_settings.voice != 2) return 0;
    return on == 2 ? s_play < 0 : on;
}

/* The button under a finger: the nearest whose circle, a fifth larger than drawn, it is in. */
static int under(float x, float y)
{
    int i, best = -1;
    float b = 1.2f;
    for (i = FIRE; i < N; i++) {
        float q = hypotf(x - s_x[i], y - s_y[i]) / s_r[i];
        if (there(i) && q < b) { b = q; best = i; }
    }
    return best;
}

/* The gear is the only thing there, for now. */
#define GEAR_TIME 5000000000ull
static int gear_alone(void) { return !s_edit && s_gear_at && (s_show <= 0 || g_cs_settings.touch == 2) && SDL_GetTicksNS() - s_gear_at < GEAR_TIME; }

static void again(void)                         /* what the fingers hold */
{
    int i;
    s_down = 0; s_kx = s_ky = 0;
    for (i = 0; i < 10; i++) {
        Finger *f = &s_f[i];
        if (f->on && f->fire) s_down |= 1u << FIRE;
        if (!f->on || f->k == LOOK) continue;
        if (f->k == STICK) {
            float reach = s_r[STICK] * 0.75f, x = (f->x - s_bx) / reach, y = (f->y - s_by) / reach, l = hypotf(x, y);
            if (l > 1) { x /= l; y /= l; }
            s_kx = x; s_ky = y;
        } else s_down |= 1u << f->k;
    }
    if (s_crouch) s_down |= 1u << CROUCH;
}

static void look(float dx, float dy)            /* in screen widths: one is half way round */
{
    float k = 178.0f * (float)g_cs_settings.touch_look / 100.0f;
    if (s_play > 0) cs_pad_look(dx * k, dy * k);
}

/* ---- editing the layout ---- */
enum { E_PLAY, E_MENUS, E_LESS, E_MORE, E_AWAY, E_ADD, E_RESET, E_CANCEL, E_DONE, E_N };
#define PANEL_W 560
#define PANEL_H 148
static RECT s_eb[E_N], s_ec[N];                 /* the panel's buttons, and the controls to put back, in its own 560x148 */
static float s_px, s_py, s_pk;                  /* the panel on the screen, and its scale */
static uint64_t s_pfinger; static float s_pgx, s_pgy; static int s_pmoving;

static void panel_place(void)
{
    if (s_pk > 0) return;
    s_pk = (float)s_h / 640.0f;
    if (PANEL_W * s_pk > s_w * 0.7f) s_pk = s_w * 0.7f / PANEL_W;
    s_px = (s_w - PANEL_W * s_pk) / 2; s_py = s_h * 0.30f;
}
void port_touch_edit(int on)
{
    pthread_mutex_lock(&s_mx);
    if (on && !s_edit) { memcpy(s_before, s_lay, sizeof s_lay); s_elay = s_play <= 0; s_echo = -1; s_eadd = 0; s_pk = 0; }
    s_edit = on; s_emoving = s_pmoving = 0; s_ever++;
    if (on) s_show = s_used = 1;
    memset(s_f, 0, sizeof s_f); s_down = 0; s_crouch = 0; s_kx = s_ky = 0;
    if (s_w) spots();
    pthread_mutex_unlock(&s_mx);
}
int port_touch_editing(void) { return s_edit; }
void port_touch_edit_done(void) { layout_save(); port_touch_edit(0); }
void port_touch_layout_reset(void)
{
    pthread_mutex_lock(&s_mx);
    layout_default(0); layout_default(1); layout_save();
    if (s_w) spots();
    pthread_mutex_unlock(&s_mx);
}
static void edit_press(int b)                   /* under the lock */
{
    Spot *p = s_echo >= 0 ? &s_lay[s_elay][s_echo] : NULL;
    switch (b) {
    case E_PLAY: case E_MENUS: s_elay = b == E_MENUS; s_echo = -1; s_eadd = 0; break;
    case E_LESS: if (p && p->size > 50) p->size -= 10; break;
    case E_MORE: if (p && p->size < 250) p->size += 10; break;
    case E_AWAY: if (p && s_echo != MENU) { p->on = 0; s_echo = -1; } break;     /* F1 is the way back here */
    case E_ADD: s_eadd = !s_eadd; break;
    case E_RESET: layout_default(s_elay); s_echo = -1; break;
    case E_CANCEL: memcpy(s_lay, s_before, sizeof s_lay); s_edit = 0; break;
    case E_DONE: layout_save(); s_edit = 0; break;
    }
    spots(); s_ever++;
}
static int is_in(const RECT *r, float x, float y) { return r->right > r->left && x >= r->left && x < r->right && y >= r->top && y < r->bottom; }
static void edit_event(int type, uint64_t id, float x, float y)      /* under the lock */
{
    int i;
    panel_place();
    if (type == SDL_EVENT_FINGER_DOWN) {
        float a = (x - s_px) / s_pk, b = (y - s_py) / s_pk;
        if (a >= 0 && b >= 0 && a < PANEL_W && b < PANEL_H) {
            for (i = 0; i < E_N; i++) if (is_in(&s_eb[i], a, b)) { edit_press(i); return; }
            for (i = 0; s_eadd && i < N; i++) if (is_in(&s_ec[i], a, b)) { s_lay[s_elay][i].on = P[i].menus == 2 && s_elay ? 2 : 1; s_echo = i; spots(); s_ever++; return; }
            if (!s_pmoving) { s_pmoving = 1; s_pfinger = id; s_pgx = x - s_px; s_pgy = y - s_py; }      /* it can be moved off what is under it */
            return;
        }
        if (s_emoving) return;
        i = under(x, y);
        if (i < 0 && there(STICK) && hypotf(x - s_x[STICK], y - s_y[STICK]) < s_r[STICK]) i = STICK;
        if (i != s_echo) { s_echo = i; s_ever++; }
        if (i >= 0) { s_emoving = 1; s_efinger = id; s_egx = x - s_x[i]; s_egy = y - s_y[i]; }
    } else if (type == SDL_EVENT_FINGER_MOTION) {
        if (s_pmoving && id == s_pfinger) { s_px = x - s_pgx; s_py = y - s_pgy; }
        else if (s_emoving && id == s_efinger && s_echo >= 0) {
            Spot *p = &s_lay[s_elay][s_echo];
            float r = s_r[s_echo], cx = x - s_egx, cy = y - s_egy;
            cx = cx < r ? r : cx > s_w - r ? s_w - r : cx; cy = cy < r ? r : cy > s_h - r ? s_h - r : cy;
            p->sx = cx < s_w * 0.36f ? -1 : cx > s_w * 0.64f ? 1 : 0;     /* it keeps to the nearest side, on any screen */
            p->sy = cy < s_h * 0.5f ? -1 : 1;
            p->x = (p->sx < 0 ? cx : p->sx ? s_w - cx : cx - s_w * 0.5f) / s_u;
            p->y = (p->sy < 0 ? cy : s_h - cy) / s_u;
            spots();
        }
    } else {
        if (id == s_pfinger) s_pmoving = 0;
        if (id == s_efinger) s_emoving = 0;
    }
}
static uint32_t *panel_paint(int w, int h)
{
    static const char *const B[E_N] = { "Playing", "Menus", "-", "+", "Remove", "Add", "Reset", "Cancel", "Done" };
    uint32_t *o = (uint32_t *)malloc((size_t)w * (size_t)h * 4), *t = NULL;
    BITMAPINFO bi; HDC dc; HBITMAP bm; CsUiFonts f; RECT r; char s[80]; int i, x;
    if (!o) return NULL;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    dc = CreateCompatibleDC(NULL); bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&t, NULL, 0);
    if (!bm) { DeleteDC(dc); free(o); return NULL; }
    SelectObject(dc, bm);
    csui_fonts_make(&f, s_pk);
#define R(a, b, c, d) SetRect(&r, csui_px(&f, a), csui_px(&f, b), csui_px(&f, c), csui_px(&f, d))
    R(0, 0, PANEL_W, PANEL_H); r.right = w; r.bottom = h; csui_panel(dc, &f, &r);
    memset(s_eb, 0, sizeof s_eb); memset(s_ec, 0, sizeof s_ec);
    SetRect(&s_eb[E_PLAY], 290, 10, 410, 44); SetRect(&s_eb[E_MENUS], 420, 10, 540, 44);
    R(20, 10, 280, 44); csui_text(dc, f.head, CSUI_WHITE, &r, "Touch controls", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (s_eadd) {
        int gone = 0, each;
        for (i = 0; i < N; i++) gone += i != KNOB && !s_lay[s_elay][i].on;
        each = gone ? 520 / gone : 0; each = each > 60 ? 60 : each < 46 ? 46 : each;      /* those that do not fit come once others are back */
        for (i = 0, x = 20; i < N; i++) if (i != KNOB && !s_lay[s_elay][i].on) {
            int cw = each - 5;
            if (x + cw > PANEL_W - 16) break;
            SetRect(&s_ec[i], x, 54, x + cw, 90);
            R(x, 54, x + cw, 90);
            csui_slant(dc, &r, 0, CSUI_NAVY_LIT, CSUI_EDGE);
            csui_text(dc, f.fine, CSUI_WHITE, &r, i == STICK ? "STICK" : i == UP ? "Up" : i == DOWN ? "Down" : i == LEFT ? "Left" : i == RIGHT ? "Right" : K[i].name, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            x += cw + 5;
        }
        if (x == 20) { R(20, 54, 540, 90); csui_text(dc, f.body, CSUI_CREAM, &r, "Every control is there already.", DT_LEFT | DT_VCENTER | DT_SINGLELINE); }
    } else if (s_echo < 0) { R(20, 54, 540, 90); csui_text(dc, f.body, CSUI_CREAM, &r, "Drag a control to move it. Tap one to change its size or remove it.", DT_LEFT | DT_VCENTER | DT_SINGLELINE); }
    else {
        SetRect(&s_eb[E_LESS], 290, 54, 340, 90); SetRect(&s_eb[E_MORE], 350, 54, 400, 90);
        if (s_echo != MENU) SetRect(&s_eb[E_AWAY], 420, 54, 540, 90);
        snprintf(s, sizeof s, "%s  %d%%", s_echo == STICK ? T("Stick") : s_echo >= UP && s_echo <= RIGHT ? "D-pad" : s_echo == MENU ? T("Settings") : K[s_echo].name, s_lay[s_elay][s_echo].size);
        R(20, 54, 280, 90); csui_text(dc, f.body, CSUI_WHITE, &r, s, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
    SetRect(&s_eb[E_ADD], 20, 102, 110, 136); SetRect(&s_eb[E_RESET], 120, 102, 220, 136); SetRect(&s_eb[E_CANCEL], 310, 102, 420, 136); SetRect(&s_eb[E_DONE], 430, 102, 540, 136);
    for (i = 0; i < E_N; i++) if (s_eb[i].right) {
        R(s_eb[i].left, s_eb[i].top, s_eb[i].right, s_eb[i].bottom);
        csui_button(dc, &f, &r, B[i], i == E_DONE || i == E_PLAY + s_elay || (i == E_ADD && s_eadd));
    }
#undef R
    for (i = 0; i < w * h; i++) o[i] = t[i] | 0xFF000000u;
    csui_fonts_free(&f); DeleteDC(dc); DeleteObject(bm);
    return o;
}

int port_touch_event(const SDL_Event *e, int w, int h)
{
    float x = e->tfinger.x * (float)w, y = e->tfinger.y * (float)h;
    int i, r = 1;
    if (w <= 0 || h <= 0 || (!s_edit && s_force == 0)) return 0;
    pthread_mutex_lock(&s_mx);
    place(w, h);
    if (s_edit) { edit_event((int)e->type, e->tfinger.fingerID, x, y); pthread_mutex_unlock(&s_mx); return 1; }
    if (g_cs_settings.touch == 2 || (s_show <= 0 && s_there)) {         /* the gear first, by itself */
        if (e->type == SDL_EVENT_FINGER_DOWN) {
            int was = gear_alone();
            if (was && hypotf(x - s_x[MENU], y - s_y[MENU]) < s_r[MENU] * 1.5f) { s_gear_at = 0; r = 2; }
            else if (was && g_cs_settings.touch != 2) { s_gear_at = 0; s_show = s_used = 1; s_touch_at = SDL_GetTicksNS(); }
            else s_gear_at = SDL_GetTicksNS();
        }
        pthread_mutex_unlock(&s_mx);
        return r;
    }
    s_touch_at = SDL_GetTicksNS();
    for (i = 0; i < 10 && !(s_f[i].on && s_f[i].id == e->tfinger.fingerID); i++) ;
    if (e->type == SDL_EVENT_FINGER_DOWN) {
        int hidden = s_show == 0, k = under(x, y);
        s_show = s_used = 1;
        if (hidden) ;                           /* this one only brings them */
        else if (k == MENU) r = 2;
        else {
            if (i == 10) for (i = 0; i < 10 && s_f[i].on; i++) ;
            if (k < 0) k = x < w * 0.42f ? (y > h * 0.35f ? STICK : -1) : LOOK;
            if (k == STICK) {
                int j;
                for (j = 0; j < 10; j++) if (s_f[j].on && s_f[j].k == STICK) k = -1;    /* one thumb */
                if (k == STICK && s_play > 0 && !g_cs_settings.touch_stick) {                 /* it comes to the thumb, whole on the screen */
                    float q = s_r[STICK];
                    s_bx = x < q ? q : x; s_by = y > h - q ? h - q : y;
                }
            }
            if (k == CROUCH && g_cs_settings.touch_duck && !g_cs_settings.crouch_toggle) { s_crouch = !s_crouch; k = -1; }
            if (k == JUMP) s_crouch = 0;
            if (k >= FIRE && k < N) s_until[k] = SDL_GetTicksNS() + 70000000u;
            if (i < 10 && k >= 0) { s_f[i].on = 1; s_f[i].id = e->tfinger.fingerID; s_f[i].k = k; s_f[i].x = x; s_f[i].y = y; s_f[i].fire = 0;
                if (k == LOOK) {                /* the second tap in the same place holds the trigger */
                    if (g_cs_settings.touch_tap && s_touch_at - s_tap_at < 300000000u && hypotf(x - s_tap_x, y - s_tap_y) < s_u) s_f[i].fire = 1;
                    s_tap_at = s_touch_at; s_tap_x = x; s_tap_y = y;
                } }
        }
    } else if (i < 10) {
        Finger *f = &s_f[i];
        if (e->type == SDL_EVENT_FINGER_MOTION) {
            if (f->k == LOOK || f->k == FIRE) look((x - f->x) / (float)w, (y - f->y) / (float)w);
            f->x = x; f->y = y;
        } else { f->on = 0; if (f->k == STICK) { s_bx = s_x[STICK]; s_by = s_y[STICK]; } }
    }
    again();
    pthread_mutex_unlock(&s_mx);
    return r;
}

void port_touch_release(void)
{
    pthread_mutex_lock(&s_mx);
    memset(s_f, 0, sizeof s_f); s_crouch = 0; s_bx = s_x[STICK]; s_by = s_y[STICK];
    again();
    pthread_mutex_unlock(&s_mx);
}

/* For the first controller (cs_pad.c). there: a real one has this port, and *g is what it holds. */
static int merge(void *pad, int there_)
{
    XINPUT_GAMEPAD *g = (XINPUT_GAMEPAD *)pad;
    int i, on;
    if (s_edit) return 1;
    s_there = there_;
    if (g_cs_settings.touch == 2 || s_force == 0) { s_show = 0; return 0; }
    pthread_mutex_lock(&s_mx);
    if (there_ && (g->wButtons || g->bLeftTrigger > 60 || g->bRightTrigger > 60 || abs(g->sThumbLX) > 16000 || abs(g->sThumbLY) > 16000 || abs(g->sThumbRX) > 16000 || abs(g->sThumbRY) > 16000)) s_pad_at = SDL_GetTicksNS();
    if (s_force != 1 && g_cs_settings.touch != 1) {
#ifdef __ANDROID__
        if (!s_used) s_show = !there_;
#else
        if (!s_used) s_show = 0;                /* a desktop or a Steam Deck: a touch brings them */
#endif
        if (s_pad_at > s_touch_at && s_show && there_) { s_show = 0; s_used = 1; memset(s_f, 0, sizeof s_f); s_crouch = 0; again(); }
#ifdef __ANDROID__
        if (!there_ && !s_show) s_show = 1;     /* it was switched off */
#endif
    } else s_show = 1;
    on = s_show > 0;
    if (on) {
        Uint64 t = SDL_GetTicksNS();
        for (i = FIRE; i < N; i++) if (s_down >> i & 1 || t < s_until[i]) {
            g->wButtons |= (WORD)(K[i].press & 0xFFFF);
            if (K[i].press & LT) g->bLeftTrigger = 255;
            if (K[i].press & RT) g->bRightTrigger = 255;
        }
        if (s_kx != 0 || s_ky != 0) { g->sThumbLX = (SHORT)(s_kx * 32767); g->sThumbLY = (SHORT)(-s_ky * 32767); }
        if (s_down >> TALK & 1) xbox_mic_talk();
    }
    pthread_mutex_unlock(&s_mx);
    return on;
}

/* ---- the pictures ---- */
static float cover(float d) { return d <= -0.5f ? 1.0f : d >= 0.5f ? 0.0f : 0.5f - d; }
/* A disc with a ring and its name, premultiplied. */
static uint32_t *paint(int size, int k, int on)
{
    uint32_t *o = (uint32_t *)malloc((size_t)size * (size_t)size * 4), *t = NULL;
    const char *name = K[k].name;
    size_t len = strlen(name);
    BITMAPINFO bi;
    HDC dc;
    HBITMAP bm;
    CsUiFonts f;
    RECT r;
    float R = (float)size / 2 - 1, ring = R * 0.07f < 1.5f ? 1.5f : R * 0.07f, cr = (float)(K[k].color >> 16 & 255), cg = (float)(K[k].color >> 8 & 255), cb = (float)(K[k].color & 255);
    int x, y, arrow = k >= UP && k <= RIGHT, gear = k == MENU;
    if (!o) return NULL;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = size; bi.bmiHeader.biHeight = -size; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    dc = CreateCompatibleDC(NULL);
    bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&t, NULL, 0);
    if (!bm) { DeleteDC(dc); free(o); return NULL; }
    SelectObject(dc, bm);
    memset(t, 0, (size_t)size * (size_t)size * 4);
    if (len && !arrow) {
        csui_fonts_make(&f, (float)size / (len == 1 ? 44.0f : len <= 3 ? 72.0f : 88.0f));
        SetRect(&r, 0, 0, size, size);
        csui_text(dc, f.head, RGB(255, 255, 255), &r, name, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        csui_fonts_free(&f);
    }
    for (y = 0; y < size; y++) for (x = 0; x < size; x++) {
        float px = (float)x + 0.5f - (float)size / 2, py = (float)y + 0.5f - (float)size / 2, d = hypotf(px, py) - R;
        float in = cover(d), edge = in - cover(d + ring), txt = (float)(t[y * size + x] >> 8 & 255) / 255;
        float base = k == STICK ? 0.16f : on ? 0.60f : 0.30f, dark = on ? 0.7f : 0.0f, a, p[3];
        if (arrow) {                            /* a triangle that points its way */
            float fw = k == UP ? -py : k == DOWN ? py : k == LEFT ? -px : px, s = fabsf(k == UP || k == DOWN ? px : py), e = R * 0.42f;
            float d1 = -fw - e * 0.6f, d2 = (s * 1.732f + fw - e * 1.1f) * 0.5f;
            txt = cover(d1 > d2 ? d1 : d2);
        }
        if (gear) {                             /* eight teeth round a ring */
            float l = hypotf(px, py), t8 = atan2f(py, px) * (4.0f / 3.14159265f), side, body, tooth;
            t8 = (t8 - roundf(t8)) * (3.14159265f / 4.0f);                 /* the angle from the nearest tooth's middle */
            side = fabsf(l * sinf(t8)) - (R * 0.135f - (l - R * 0.42f) * 0.22f);      /* they narrow outwards */
            tooth = l - R * 0.62f; if (side > tooth) tooth = side;
            if (R * 0.30f - l > tooth) tooth = R * 0.30f - l;
            body = l - R * 0.46f; if (R * 0.21f - l > body) body = R * 0.21f - l;
            txt = cover(body < tooth ? body : tooth);
        }
        a = in * base; p[0] = cr * dark * a; p[1] = cg * dark * a; p[2] = cb * dark * a;
        edge *= 0.65f;
        p[0] = p[0] * (1 - edge) + cr * edge; p[1] = p[1] * (1 - edge) + cg * edge; p[2] = p[2] * (1 - edge) + cb * edge; a = a * (1 - edge) + edge;
        txt *= 0.9f;
        p[0] = p[0] * (1 - txt) + 255 * txt; p[1] = p[1] * (1 - txt) + 255 * txt; p[2] = p[2] * (1 - txt) + 255 * txt; a = a * (1 - txt) + txt;
        o[y * size + x] = (uint32_t)(a * 255 + 0.5f) << 24 | (uint32_t)(p[0] + 0.5f) << 16 | (uint32_t)(p[1] + 0.5f) << 8 | (uint32_t)(p[2] + 0.5f);
    }
    DeleteDC(dc); DeleteObject(bm);
    return o;
}

static void fade(uint32_t *p, int size, int percent)
{
    int i;
    if (p && percent < 100) for (i = 0; i < size * size; i++) p[i] = ((p[i] >> 8 & 0xFF00FFu) * (uint32_t)percent / 100 & 0xFF00FFu) << 8 | ((p[i] & 0xFF00FFu) * (uint32_t)percent / 100 & 0xFF00FFu);
}

int port_touch_layers(VkrLayer *out, int max, int w, int h)     /* on the renderer's thread, which alone keeps the pictures */
{
    static struct { uint32_t *px; int size; } pic[N][2];
    static uint32_t ver;
    static int opacity;
    static uint32_t made[N][2];
    int i, n = 0;
    int alone;
    if (w <= 0 || h <= 0 || (!s_edit && s_force == 0)) return 0;
    pthread_mutex_lock(&s_mx);
    place(w, h);
    if (opacity != g_cs_settings.touch_opacity) { opacity = g_cs_settings.touch_opacity; for (i = 0; i < N; i++) pic[i][0].size = pic[i][1].size = 0; }
    alone = gear_alone();
    for (i = alone ? MENU : 0; (alone || s_edit || (s_show > 0 && g_cs_settings.touch != 2)) && i < (alone ? MENU + 1 : N) && n < max; i++) {
        int on = s_edit ? i == s_echo && i != KNOB : i == KNOB ? s_kx != 0 || s_ky != 0 : s_down >> i & 1, size = (int)(s_r[i] * 2);
        float x = i == STICK ? s_bx : i == KNOB ? s_bx + s_kx * s_r[STICK] * 0.7f : s_x[i], y = i == STICK ? s_by : i == KNOB ? s_by + s_ky * s_r[STICK] * 0.7f : s_y[i];
        if (!there(i) || size < 8) continue;
        if (pic[i][on].size != size) { free(pic[i][on].px); pic[i][on].px = paint(size, i, on); fade(pic[i][on].px, size, s_edit ? 100 : opacity); pic[i][on].size = size; made[i][on] = ++ver; }
        if (!pic[i][on].px) continue;
        out[n].x = (int)(x - s_r[i]); out[n].y = (int)(y - s_r[i]); out[n].w = out[n].h = (uint32_t)size;
        out[n].opaque = 0; out[n].id = 0xE0000000u + (uint32_t)i * 2 + (uint32_t)on; out[n].version = made[i][on]; out[n].px = pic[i][on].px;
        n++;
    }
    if (s_edit && n < max) {
        static uint32_t *px; static int pw, ph; static unsigned drawn; static float at;
        panel_place();
        if (drawn != s_ever || at != s_pk || !px) { free(px); pw = (int)(PANEL_W * s_pk); ph = (int)(PANEL_H * s_pk); px = panel_paint(pw, ph); drawn = s_ever; at = s_pk; ver++; }
        if (px) { out[n].x = (int)s_px; out[n].y = (int)s_py; out[n].w = (uint32_t)pw; out[n].h = (uint32_t)ph; out[n].opaque = 0; out[n].id = 0xE00000F0u; out[n].version = drawn; out[n].px = px; n++; }
    }
    pthread_mutex_unlock(&s_mx);
    return n;
}

/* ---- this device's own gyro (a phone, a tablet) ---- */
#ifdef __ANDROID__
static SDL_Sensor *s_gyro, *s_accel;
/* On the window's thread, now and then: the sensors run only while they are wanted (they cost battery). */
void port_gyro_tick(int front)
{
    static int none;
    int want = front && cs_gyro_wanted(), i, n = 0;
    SDL_SensorID *ids;
    if (none || want == (s_gyro != NULL)) return;
    if (!want) { SDL_CloseSensor(s_gyro); if (s_accel) SDL_CloseSensor(s_accel); s_gyro = s_accel = NULL; return; }
    if (!SDL_InitSubSystem(SDL_INIT_SENSOR)) { none = 1; return; }
    ids = SDL_GetSensors(&n);
    for (i = 0; ids && i < n; i++) {
        SDL_SensorType t = SDL_GetSensorTypeForID(ids[i]);
        if (t == SDL_SENSOR_GYRO && !s_gyro) s_gyro = SDL_OpenSensor(ids[i]);
        if (t == SDL_SENSOR_ACCEL && !s_accel) s_accel = SDL_OpenSensor(ids[i]);
    }
    SDL_free(ids);
    fprintf(stderr, "[TOUCH] this device's gyro: %s\n", s_gyro ? SDL_GetSensorName(s_gyro) : "it has none");
    if (!s_gyro) none = 1;
}
void port_gyro_event(const SDL_SensorEvent *e)
{
    static Uint64 last;
    float x = e->data[0], y = e->data[1], a = x, b = y;
    /* the device's axes turned to the screen's as it is held: SDL names Android's four rotations by these */
    switch (SDL_GetCurrentDisplayOrientation(SDL_GetPrimaryDisplay())) {
    case SDL_ORIENTATION_LANDSCAPE: a = -y; b = x; break;
    case SDL_ORIENTATION_PORTRAIT_FLIPPED: a = -x; b = -y; break;
    case SDL_ORIENTATION_LANDSCAPE_FLIPPED: a = y; b = -x; break;
    default: break;
    }
    if (s_gyro && e->which == SDL_GetSensorID(s_gyro)) {
        if (last && e->sensor_timestamp > last) cs_gyro_sample(a, b, e->data[2], (float)(e->sensor_timestamp - last) / 1e9f);
        last = e->sensor_timestamp;
    } else if (s_accel && e->which == SDL_GetSensorID(s_accel)) cs_gyro_accel(a, b, e->data[2]);
}
#endif

int port_touch_screen(void)                     /* there is one */
{
#ifdef __ANDROID__
    return 1;
#else
    int n = 0, i, r = 0;
    SDL_TouchID *t;
    if (s_force >= 0) return s_force;
    t = SDL_GetTouchDevices(&n);
    for (i = 0; t && i < n; i++) r |= SDL_GetTouchDeviceType(t[i]) == SDL_TOUCH_DEVICE_DIRECT;
    SDL_free(t);
    return r;
#endif
}

void port_touch_start(void)
{
    const char *e = getenv("CS_TOUCH");
    if (e && *e) s_force = *e == '1';
    layout_load();
    cs_pad_screen = merge;
}
