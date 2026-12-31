/* touch.c - the controls on a touch screen. In a match: a stick under the left thumb (it comes to where the thumb
 * lands), the right side of the screen turns the view, and buttons with what they do on them. FIRE turns the view too
 * while it is held and dragged, and CROUCH stays down until it is tapped again. In the menus: the stick, the d-pad and the
 * pad's own buttons. What they press is part of the first controller (xbox_pad_touch, the toolkit's input/sdl3_pads.c).
 *
 * The view: by the right stick, as a controller turns it (Xbox Live too), or the view angles themselves when Mouse aim is
 * on (cs_mouse.c), which is exact but keeps Xbox Live closed, as with a mouse.
 *
 * With a controller there they start hidden; a touch brings them, a press on the controller hides them again.
 * CS_TOUCH=1 shows them always, 0 never. (From the Auto Modellista and MvC2 ports.) */
#include <windows.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include "xinput.h"
#include "touch.h"
#include "cs_mouse.h"
#include "cs_settings.h"
#include "cs_ui.h"

enum { STICK, KNOB, FIRE, JUMP, CROUCH, ALT, RELOAD, SWAP, NADE, BUY, DROP, UP, DOWN, LEFT, RIGHT, BA, BB, BX, BY, TL, TR, SCORE, START, MENU, N };
enum { LT = 0x10000, RT = 0x20000 };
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
    [SCORE] = { "BACK", XINPUT_GAMEPAD_BACK, 0xEBEEFA }, [START] = { "START", XINPUT_GAMEPAD_START, 0xEBEEFA }, [MENU] = { "F1", 0, 0xE2C62A },
};
/* Clear of the game's own: the radar at the top left, the money and ammunition at the bottom.
 * where each is: from which side (-1 left, 0 the middle, 1 right) and edge (-1 top, 1 bottom), in button sizes; the radius */
typedef struct { signed char sx, sy; float x, y, r; unsigned char play, menus; } Place;
static const Place P[N] = {
    [STICK] = { -1, 1, 1.75f, 1.75f, 1.25f, 1, 1 }, [KNOB] = { -1, 1, 1.75f, 1.75f, 0.55f, 1, 1 },
    [FIRE] = { 1, 1, 2.20f, 2.90f, 0.80f, 1, 0 }, [JUMP] = { 1, 1, 0.85f, 1.85f, 0.55f, 1, 0 }, [CROUCH] = { 1, 1, 0.80f, 0.65f, 0.48f, 1, 0 },
    [RELOAD] = { 1, 1, 2.35f, 0.65f, 0.48f, 1, 0 }, [ALT] = { 1, 1, 0.80f, 3.20f, 0.50f, 1, 0 }, [SWAP] = { 1, 1, 1.75f, 4.35f, 0.48f, 1, 0 },
    [NADE] = { 1, 1, 3.15f, 4.15f, 0.42f, 1, 0 }, [BUY] = { -1, -1, 0.80f, 3.70f, 0.45f, 1, 0 }, [DROP] = { -1, -1, 1.90f, 3.70f, 0.42f, 1, 0 },
    [UP] = { -1, 1, 1.75f, 4.55f, 0.36f, 0, 1 }, [DOWN] = { -1, 1, 1.75f, 3.35f, 0.36f, 0, 1 }, [LEFT] = { -1, 1, 1.15f, 3.95f, 0.36f, 0, 1 }, [RIGHT] = { -1, 1, 2.35f, 3.95f, 0.36f, 0, 1 },
    [BA] = { 1, 1, 1.75f, 0.75f, 0.55f, 0, 1 }, [BB] = { 1, 1, 0.75f, 1.75f, 0.55f, 0, 1 }, [BX] = { 1, 1, 2.75f, 1.75f, 0.55f, 0, 1 }, [BY] = { 1, 1, 1.75f, 2.75f, 0.55f, 0, 1 },
    [TL] = { -1, 1, 0.75f, 5.35f, 0.42f, 0, 2 }, [TR] = { 1, 1, 0.75f, 3.35f, 0.42f, 0, 2 },      /* the buy menu's ammunition */
    [SCORE] = { 0, -1, -1.0f, 0.50f, 0.38f, 1, 1 }, [START] = { 0, -1, 0.0f, 0.50f, 0.38f, 1, 1 }, [MENU] = { 0, -1, 1.0f, 0.50f, 0.38f, 1, 1 },
};

extern int (*xbox_pad_touch)(XINPUT_GAMEPAD *g, int there);     /* sdl3_pads.c */
extern void port_mouse_motion(float dx, float dy);

typedef struct { uint64_t id; int on, k; float x, y; } Finger;  /* k: the control it is on, or LOOK */
#define LOOK N
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static Finger s_f[10];
static float s_x[N], s_y[N], s_r[N], s_u;
static int s_w, s_h, s_play = -2, s_show = -1, s_used, s_crouch, s_force = -1;
static float s_kx, s_ky, s_bx, s_by;            /* the stick -1..1; where it is now (the thumb's place) */
static unsigned s_down;
static Uint64 s_until[N];                       /* a quick tap is held this long, or the game may not see it */
static Uint64 s_touch_at, s_pad_at;
/* the view's movement, in screen widths: the last moments of it */
static struct { Uint64 t; float x, y; } s_mv[32];
static unsigned s_mvn;

/* 1 in a match, 0 in the main menus, -1 in a match's own menu */
static int playing(void) { return !cs_mouse_in_play() ? 0 : cs_mouse_in_menu() ? -1 : 1; }

static void place(int w, int h)                 /* under the lock */
{
    int i, play = playing();
    float d, u;
    if (w == s_w && h == s_h && play == s_play) return;
    if (play != s_play) { memset(s_f, 0, sizeof s_f); s_kx = s_ky = 0; s_down = 0; s_crouch = 0; }
    s_w = w; s_h = h; s_play = play;
    d = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    u = 66 * (d > 0 ? d : 1);                   /* about 10 mm, unless the screen is small or huge */
    if (u > h * 0.165f) u = h * 0.165f;
    if (u < h * 0.105f) u = h * 0.105f;
    s_u = u;
    for (i = 0; i < N; i++) {
        s_x[i] = P[i].sx < 0 ? P[i].x * u : P[i].sx ? w - P[i].x * u : w * 0.5f + P[i].x * u;
        s_y[i] = P[i].sy < 0 ? P[i].y * u : h - P[i].y * u;
        s_r[i] = P[i].r * u;
    }
    s_bx = s_x[STICK]; s_by = s_y[STICK];
}
static int there(int i) { return s_play > 0 ? P[i].play : P[i].menus == 1 || (P[i].menus && s_play < 0); }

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

static void again(void)                         /* what the fingers hold */
{
    int i;
    s_down = 0; s_kx = s_ky = 0;
    for (i = 0; i < 10; i++) {
        Finger *f = &s_f[i];
        if (!f->on || f->k == LOOK) continue;
        if (f->k == STICK) {
            float reach = s_r[STICK] * 0.75f, x = (f->x - s_bx) / reach, y = (f->y - s_by) / reach, l = hypotf(x, y);
            if (l > 1) { x /= l; y /= l; }
            s_kx = x; s_ky = y;
        } else s_down |= 1u << f->k;
    }
    if (s_crouch) s_down |= 1u << CROUCH;
}

static void look(float dx, float dy)            /* in screen widths */
{
    if (s_play <= 0) return;
    if (g_cs_settings.mouse_aim) { port_mouse_motion(dx * 2700.0f, dy * 2700.0f); return; }   /* one width: half way round */
    s_mv[s_mvn & 31].t = SDL_GetTicksNS(); s_mv[s_mvn & 31].x = dx; s_mv[s_mvn & 31].y = dy; s_mvn++;
}

int port_touch_event(const SDL_Event *e, int w, int h)
{
    float x = e->tfinger.x * (float)w, y = e->tfinger.y * (float)h;
    int i, r = 1;
    if (s_force == 0 || w <= 0 || h <= 0) return 0;
    pthread_mutex_lock(&s_mx);
    place(w, h);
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
                if (k == STICK && s_play > 0) {                 /* it comes to the thumb, whole on the screen */
                    float q = s_r[STICK];
                    s_bx = x < q ? q : x; s_by = y > h - q ? h - q : y;
                }
            }
            if (k == CROUCH) { s_crouch = !s_crouch; k = -1; }
            if (k == JUMP) s_crouch = 0;
            if (k >= FIRE && k < N) s_until[k] = SDL_GetTicksNS() + 70000000u;
            if (i < 10 && k >= 0) { s_f[i].on = 1; s_f[i].id = e->tfinger.fingerID; s_f[i].k = k; s_f[i].x = x; s_f[i].y = y; }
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

static SHORT stick(float v)                     /* past the game's dead zone from the first movement on */
{
    if (fabsf(v) < 0.02f) return 0;
    v = v > 0 ? 0.24f + v * 0.76f : -0.24f + v * 0.76f;
    return (SHORT)((v > 1 ? 1 : v < -1 ? -1 : v) * 32767);
}

/* The toolkit's pad reader, for the first controller. there: a real one has this port, and *g is what it holds. */
static int merge(XINPUT_GAMEPAD *g, int there_)
{
    int i, on;
    pthread_mutex_lock(&s_mx);
    if (there_ && (g->wButtons || g->bLeftTrigger > 60 || g->bRightTrigger > 60 || abs(g->sThumbLX) > 16000 || abs(g->sThumbLY) > 16000 || abs(g->sThumbRX) > 16000 || abs(g->sThumbRY) > 16000)) s_pad_at = SDL_GetTicksNS();
    if (s_force != 1) {
        if (!s_used) s_show = !there_;
        if (s_pad_at > s_touch_at && s_show && there_) { s_show = 0; s_used = 1; memset(s_f, 0, sizeof s_f); s_crouch = 0; again(); }
        if (!there_ && !s_show) s_show = 1;     /* it was switched off */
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
        {   /* how fast the finger went in the last 50 ms: 1.2 screen widths a second is the stick all the way over */
            Uint64 now = SDL_GetTicksNS();
            float x = 0, y = 0;
            for (i = 0; i < 32; i++) if (s_mv[i].t && now - s_mv[i].t < 50000000u) { x += s_mv[i].x; y += s_mv[i].y; }
            x /= 0.05f * 1.2f; y /= 0.05f * 1.2f;
            if (x != 0 || y != 0) { g->sThumbRX = stick(x); g->sThumbRY = stick(-y); }
        }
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
    int x, y, arrow = k >= UP && k <= RIGHT;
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

int port_touch_layers(VkrLayer *out, int max, int w, int h)     /* on the renderer's thread, which alone keeps the pictures */
{
    static struct { uint32_t *px; int size; } pic[N][2];
    static uint32_t ver;
    static uint32_t made[N][2];
    int i, n = 0;
    if (s_force == 0 || w <= 0 || h <= 0) return 0;
    pthread_mutex_lock(&s_mx);
    place(w, h);
    for (i = 0; s_show > 0 && i < N && n < max; i++) {
        int on = i == KNOB ? s_kx != 0 || s_ky != 0 : s_down >> i & 1, size = (int)(s_r[i] * 2);
        float x = i == STICK ? s_bx : i == KNOB ? s_bx + s_kx * s_r[STICK] * 0.7f : s_x[i], y = i == STICK ? s_by : i == KNOB ? s_by + s_ky * s_r[STICK] * 0.7f : s_y[i];
        if (!there(i) || size < 8) continue;
        if (pic[i][on].size != size) { free(pic[i][on].px); pic[i][on].px = paint(size, i, on); pic[i][on].size = size; made[i][on] = ++ver; }
        if (!pic[i][on].px) continue;
        out[n].x = (int)(x - s_r[i]); out[n].y = (int)(y - s_r[i]); out[n].w = out[n].h = (uint32_t)size;
        out[n].opaque = 0; out[n].id = 0xE0000000u + (uint32_t)i * 2 + (uint32_t)on; out[n].version = made[i][on]; out[n].px = pic[i][on].px;
        n++;
    }
    pthread_mutex_unlock(&s_mx);
    return n;
}

void port_touch_start(void)
{
    const char *e = getenv("CS_TOUCH");
    int n = 0;
    if (e && *e) s_force = *e == '1';
    else { SDL_free(SDL_GetTouchDevices(&n)); if (!n && !SDL_GetHintBoolean(SDL_HINT_TOUCH_MOUSE_EVENTS, false)) fprintf(stderr, "[TOUCH] no touch screen seen yet\n"); }
    xbox_pad_touch = merge;
}
