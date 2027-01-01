/* cs_border_draw.c -- the border picture cut to the black bars of this window (see cs_borders.h). Only the bars are made,
 * by the processor and only when something changed, so both renderers just draw one or two small pictures. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cs_options.h"
#include "cs_borders.h"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 8192
#include "../third_party/stb/stb_image.h"

enum { FIT_EDGES, FIT_COVER, FIT_STRETCH, FIT_TILE };
typedef struct { int fit, line, shadow; uint32_t colour; } Look;
static _Thread_local struct { uint32_t *px; int w, h; Look look; } s_im;   /* the picture as it is, BGRA over black (the game's thread, the menu's) */

static void look_read(const char *name, Look *l)
{
    size_t n;
    char *d = (char *)cs_borders_file(name, ".ini", &n), *s, *e;
    memset(l, 0, sizeof *l);
    for (s = d; s && *s; s = e) {
        char k[24] = "", v[24] = "";
        e = s + strcspn(s, "\r\n");
        while (*e == '\r' || *e == '\n') *e++ = 0;
        if (*s == ';' || *s == '#' || sscanf(s, " %23[^= \t] = %23s", k, v) != 2) continue;
        if (!_stricmp(k, "fit")) l->fit = !_stricmp(v, "cover") ? FIT_COVER : !_stricmp(v, "stretch") ? FIT_STRETCH : !_stricmp(v, "tile") ? FIT_TILE : FIT_EDGES;
        else if (!_stricmp(k, "line_color") || !_stricmp(k, "line_colour")) l->colour = (uint32_t)strtoul(v[0] == '#' ? v + 1 : v, NULL, 16) & 0xFFFFFFu;
        else if (!_stricmp(k, "line")) l->line = atoi(v);
        else if (!_stricmp(k, "shadow")) l->shadow = atoi(v);
    }
    if (l->line < 0) l->line = 0; if (l->line > 100) l->line = 100;
    if (l->shadow < 0) l->shadow = 0; if (l->shadow > 400) l->shadow = 400;
    free(d);
}

static int picture_read(const char *name)
{
    size_t n;
    unsigned char *d = cs_borders_file(name, NULL, &n), *p;
    int w, h, c, i;
    free(s_im.px); s_im.px = NULL;
    if (!d) { fprintf(stderr, "[CS-BORDER] \"%s\" is not there\n", name); return 0; }
    p = stbi_load_from_memory(d, (int)n, &w, &h, &c, 4);
    free(d);
    if (!p) { fprintf(stderr, "[CS-BORDER] \"%s\" cannot be read: %s\n", name, stbi_failure_reason()); return 0; }
    for (i = 0; i < w * h; i++) {
        unsigned char *q = p + (size_t)i * 4, r = q[0];
        unsigned a = q[3];
        q[0] = (unsigned char)(q[2] * a / 255); q[1] = (unsigned char)(q[1] * a / 255); q[2] = (unsigned char)(r * a / 255); q[3] = 255;
    }
    s_im.px = (uint32_t *)p; s_im.w = w; s_im.h = h;
    look_read(name, &s_im.look);
    return 1;
}

static uint32_t *halve(const uint32_t *s, int w, int h, int *nw, int *nh)
{
    int x, y, W = w > 1 ? w / 2 : 1, H = h > 1 ? h / 2 : 1;
    uint32_t *d = (uint32_t *)malloc((size_t)W * H * 4);
    for (y = 0; d && y < H; y++) {
        const uint32_t *a = s + (size_t)(y * 2) * w, *b = y * 2 + 1 < h ? a + w : a;
        for (x = 0; x < W; x++) {
            int i = x * 2, j = i + 1 < w ? i + 1 : i;
            uint32_t rb = (a[i] & 0xFF00FFu) + (a[j] & 0xFF00FFu) + (b[i] & 0xFF00FFu) + (b[j] & 0xFF00FFu) + 0x20002u;
            uint32_t g = (a[i] >> 8 & 0xFFu) + (a[j] >> 8 & 0xFFu) + (b[i] >> 8 & 0xFFu) + (b[j] >> 8 & 0xFFu) + 2;
            d[(size_t)y * W + x] = 0xFF000000u | (rb >> 2 & 0xFF00FFu) | (g >> 2) << 8;
        }
    }
    *nw = W; *nh = H;
    return d;
}

typedef struct { int a, b, f; } Tap;                            /* between pixels a and b, f of 256 */
static Tap tap(float at, int n, int wrap)
{
    Tap t;
    float fl = floorf(at - 0.5f);
    t.a = (int)fl; t.b = t.a + 1; t.f = (int)((at - 0.5f - fl) * 256.0f);
    if (wrap) { t.a = (t.a % n + n) % n; t.b = (t.b % n + n) % n; }
    else { if (t.a < 0) t.a = 0; if (t.b < 0) t.b = 0; if (t.a >= n) t.a = n - 1; if (t.b >= n) t.b = n - 1; }
    return t;
}
static uint32_t mix(uint32_t a, uint32_t b, int f)
{
    uint32_t rb = ((a & 0xFF00FFu) * (uint32_t)(256 - f) + (b & 0xFF00FFu) * (uint32_t)f) >> 8 & 0xFF00FFu;
    uint32_t g = ((a & 0xFF00u) * (uint32_t)(256 - f) + (b & 0xFF00u) * (uint32_t)f) >> 8 & 0xFF00u;
    return 0xFF000000u | rb | g;
}

/* One bar, b, around the game, g. side: it is left (0) or right (1) of the game, or above (0) or below (1) it. round: bars
 * on all four sides, which have to be one picture. */
static uint32_t *bar_make(int W, int H, const CsBorderPiece *g, int bx, int by, int bw, int bh, int upright, int side, int round)
{
    const Look *l = &s_im.look;
    int w = s_im.w, h = s_im.h, x, y, mw = w, mh = h, fit = round && l->fit == FIT_EDGES ? FIT_COVER : l->fit;
    float sx, sy, k;
    uint32_t *out = (uint32_t *)malloc((size_t)bw * bh * 4), *m = s_im.px, *t;
    Tap *tx = (Tap *)malloc(sizeof(Tap) * (size_t)bw);
    if (!out || !tx) { free(out); free(tx); return NULL; }
    sx = sy = 1.0f;
    switch (fit) {
    case FIT_STRETCH: sx = (float)W / w; sy = (float)H / h; break;
    case FIT_COVER: sx = sy = fmaxf((float)W / w, (float)H / h); break;
    case FIT_TILE: sx = sy = H / 1080.0f; break;
    default:            /* the picture's height is the screen's, each half at its own edge of the screen */
        if (upright) { sx = (float)H / h; if (sx * w * 0.5f < bw) sx = bw * 2.0f / w; }
        else { sx = (float)W / w; if (sx * h * 0.5f < bh) sx = bh * 2.0f / h; }
        sy = sx;
    }
    for (k = fminf(sx, sy); k < 0.5f && mw > 1 && mh > 1; k *= 2.0f) {      /* smaller first, so nothing flickers away */
        t = halve(m, mw, mh, &mw, &mh);
        if (m != s_im.px) free(m);
        if (!(m = t)) { free(out); free(tx); return NULL; }
    }
    for (x = 0; x < bw; x++) {
        float at = fit == FIT_EDGES && upright ? (side ? w - (bw - x - 0.5f) / sx : (x + 0.5f) / sx)
                 : fit == FIT_TILE || fit == FIT_STRETCH ? (bx + x + 0.5f) / sx : w * 0.5f + (bx + x + 0.5f - W * 0.5f) / sx;
        tx[x] = tap(at * mw / w, mw, fit == FIT_TILE);
    }
    for (y = 0; y < bh; y++) {
        float at = fit == FIT_EDGES && !upright ? (side ? h - (bh - y - 0.5f) / sy : (y + 0.5f) / sy)
                 : fit == FIT_TILE || fit == FIT_STRETCH ? (by + y + 0.5f) / sy : h * 0.5f + (by + y + 0.5f - H * 0.5f) / sy;
        Tap ty = tap(at * mh / h, mh, fit == FIT_TILE);
        const uint32_t *a = m + (size_t)ty.a * mw, *b = m + (size_t)ty.b * mw;
        uint32_t *o = out + (size_t)y * bw;
        for (x = 0; x < bw; x++) o[x] = mix(mix(a[tx[x].a], a[tx[x].b], tx[x].f), mix(b[tx[x].a], b[tx[x].b], tx[x].f), ty.f);
    }
    /* beside the game: a shadow, then a line */
    k = (W * 9 < H * 16 ? W * 9.0f / 16.0f : H) / 1080.0f;
    {
        int line = l->line ? (int)fmaxf(1.0f, l->line * k + 0.5f) : 0, shade = (int)(l->shadow * k + 0.5f);
        for (y = 0; y < bh; y++) {
            int ay = by + y < g->y ? g->y - by - y - 1 : by + y - g->y - g->h;      /* pixels away from the game; below 0: level with it */
            uint32_t *o = out + (size_t)y * bw;
            for (x = 0; x < bw; x++) {
                int ax = bx + x < g->x ? g->x - bx - x - 1 : bx + x - g->x - g->w, n = ax > ay ? ax : ay;
                if (n < line) o[x] = 0xFF000000u | l->colour;
                else if (n < line + shade) { float q = 1.0f - (float)(n - line) / shade; o[x] = mix(o[x], 0xFF000000u, (int)(q * q * 190.0f)); }
            }
        }
    }
    if (m != s_im.px) free(m);
    free(tx);
    return out;
}

/* The player's file changed (they are drawing it): looked at once a second. */
static uint64_t stamp(const char *name)
{
    static const char *const E[2] = { NULL, ".ini" };
    WIN32_FILE_ATTRIBUTE_DATA a;
    char p[MAX_PATH + 300];
    uint64_t r = 0;
    int i;
    for (i = 0; i < 2; i++)
        if (cs_borders_own(name, E[i], p, sizeof p) && GetFileAttributesExA(p, GetFileExInfoStandard, &a))
            r = r * 31 + ((uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime) + a.nFileSizeLow;
    return r;
}

static const char *border_name(int border)              /* NULL: none */
{
    static const CsOption *o;
    int i;
    for (i = 0; !o && i < cs_option_count; i++) if (cs_option_is(&cs_options[i], "border")) o = &cs_options[i];
    return o && border > 0 && border < o->n ? o->choice[border].ini : NULL;
}

static uint32_t *piece_make(int W, int H, const CsBorderPiece *g, int i, CsBorderPiece *p)    /* left, right, above, below */
{
    p->x = i == 1 ? g->x + g->w : i == 0 ? 0 : g->x; p->w = i == 0 ? g->x : i == 1 ? W - g->x - g->w : g->w;
    p->y = i == 3 ? g->y + g->h : 0; p->h = i < 2 ? H : i == 2 ? g->y : H - g->y - g->h;
    return p->w < 1 || p->h < 1 ? NULL : bar_make(W, H, g, p->x, p->y, p->w, p->h, i < 2, i & 1, g->w < W - 1 && g->h < H - 1);
}

const uint32_t *cs_border_preview(int border, int W, int H, int w, int h)
{
    static uint32_t *px;
    static int was[5];
    int now[5] = { border, W, H, w, h }, i, y;
    const char *name = border_name(border);
    CsBorderPiece g = { (W - w) / 2, (H - h) / 2, w, h, NULL }, p;
    if (px && !memcmp(was, now, sizeof now)) return px;
    memcpy(was, now, sizeof now);
    free(px);
    if (!(px = (uint32_t *)malloc((size_t)W * H * 4))) return NULL;
    for (i = 0; i < W * H; i++) px[i] = 0xFF000000u;
    for (y = 0; y < h; y++) for (i = 0; i < w; i++) px[(size_t)(g.y + y) * W + g.x + i] = 0xFF2A3A30u + (uint32_t)(y * 40 / h) * 0x010101u;
    if (name && (w < W || h < H) && picture_read(name)) {
        for (i = 0; i < 4; i++) {
            uint32_t *b = piece_make(W, H, &g, i, &p);
            for (y = 0; b && y < p.h; y++) memcpy(px + (size_t)(p.y + y) * W + p.x, b + (size_t)y * p.w, (size_t)p.w * 4);
            free(b);
        }
        free(s_im.px); s_im.px = NULL;
    }
    return px;
}

int cs_border_pieces(int W, int H, int x, int y, int w, int h, CsBorderPiece out[CS_BORDER_PIECES], unsigned *version)
{
    static CsBorderPiece made[CS_BORDER_PIECES];
    static int n, was[7] = { -1 }, have = -1;
    static unsigned ver;
    static uint64_t seen;
    static int bad;                                     /* that picture cannot be read */
    static DWORD looked;
    int now[7] = { g_cs_settings.border, W, H, x, y, w, h }, i;
    const char *name = border_name(now[0]);
    DWORD t;
    if (!name || W < 16 || H < 16 || (w >= W && h >= H)) return 0;
    t = GetTickCount();
    if (have == now[0] && t - looked > 1000) {
        uint64_t s = stamp(name);
        looked = t;
        if (s != seen) have = -1;
    }
    if (have != now[0] || memcmp(was, now, sizeof now)) {
        if (have != now[0]) { have = now[0]; looked = t; seen = stamp(name); bad = !picture_read(name); }
        else if (!s_im.px && !bad) picture_read(name);
        memcpy(was, now, sizeof now);
        for (i = 0; i < CS_BORDER_PIECES; i++) { free((void *)made[i].px); made[i].px = NULL; }
        n = 0; ver++;
        for (i = 0; s_im.px && i < 4; i++) {
            CsBorderPiece g = { x > 0 ? x : 0, y > 0 ? y : 0, w, h, NULL };
            if ((made[n].px = piece_make(W, H, &g, i, &made[n])) != NULL) n++;
        }
        fprintf(stderr, "[CS-BORDER] \"%s\" for %dx%d, the game %dx%d: %d pieces, %lu ms\n", name, W, H, w, h, n, (unsigned long)(GetTickCount() - t));
#ifdef __ANDROID__
        free(s_im.px); s_im.px = NULL;                  /* little memory: read again when it is needed */
#endif
    }
    for (i = 0; i < n; i++) out[i] = made[i];
    *version = ver;
    return n;
}
