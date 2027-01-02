/* cs_wide_art.c -- menu, title and loading pictures carried on to the edges of a wide screen.
 *
 * Each of these screens is one 4:3 picture (1024 x 512 texels shown on 640 x 480) with the text drawn on top. Here the
 * picture keeps its shape in the middle, and what lies beside it is put together from pieces of the same picture, as if
 * it had been drawn wider: the grid paper, the green band and the panel's slanted edge of the menus, the title's beam,
 * the photo behind a mission's briefing. cs_wide_art.h says which piece goes where. Nothing is loaded or stored: the
 * pieces are drawn from the texture the game has just used, so every language and the picture add-on work too.
 *
 * The back ends call this right after such a picture (wide_place's bars) and draw what it returns.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define CS_WIDE_ART
#include "cs_wide.h"
#include "cs_wide_art.h"

#define PIECE 32.0f
#define OVER  12.0f         /* pieces fade in over this much of what is there */
#define REACH 240.0f        /* the tables go this far out */
enum { NONE, MENU, TITLE, LOAD };
#define MAX_V 16384u

static Nv2aVertex s_v[MAX_V];
static uint32_t s_n, s_color;
static int s_dusk;          /* this picture's sides darken towards the screen's edges */
static float s_side, s_px, s_py, s_tw, s_th, s_w, s_h;

/* The picture's colour around a point (0..1), from a DXT block's two colours. */
static void color_at(const Nv2aTexture *t, const uint8_t *px, float x, float y, int c[3])
{
    uint32_t size = t->color == 0x0C ? 8u : 16u, bx = (uint32_t)(x * (float)(t->width / 4)), by = (uint32_t)(y * (float)(t->height / 4)), a, b;
    const uint8_t *p = px + (by * (t->width / 4) + bx) * size + (size - 8u);
    a = p[0] | (uint32_t)p[1] << 8; b = p[2] | (uint32_t)p[3] << 8;
    c[0] = (int)(((a >> 11) + (b >> 11)) * 255u / 62u);
    c[1] = (int)(((a >> 5 & 63) + (b >> 5 & 63)) * 255u / 126u);
    c[2] = (int)(((a & 31) + (b & 31)) * 255u / 62u);
}
static int grey(const int *c)  { return c[0] > 130 && c[0] < 230 && abs(c[0] - c[1]) < 16 && abs(c[1] - c[2]) < 16; }
static int white(const int *c) { return c[0] > 205 && c[1] > 205 && c[2] > 175; }
static int lime(const int *c)  { return c[0] > 125 && c[1] > 130 && c[2] < 90; }
static int dark(const int *c)  { return c[0] < 64 && c[1] < 64 && c[2] < 64; }

static int kind_of(const Nv2aTexture *t, const uint8_t *px)
{
    int a[3], b[3], c[3], d[3];
    if (t->width != 1024 || t->height != 512 || (t->color != 0x0C && t->color != 0x0E && t->color != 0x0F)) return NONE;
    color_at(t, px, 0.02f, 0.03f, a); color_at(t, px, 0.5f, 0.97f, b);
    color_at(t, px, 0.5f, 0.16f, c); color_at(t, px, 0.05f, 0.5f, d);
    if (grey(a) && grey(b) && lime(c)) return MENU;
    if (lime(a) && lime(b) && white(d)) return TITLE;
    if (dark(a) && dark(b)) { color_at(t, px, 0.97f, 0.97f, c); if (dark(c)) return LOAD; }
    return NONE;
}

static uint32_t dusk(float x)
{
    float d = x < 0.0f ? -x : x > 640.0f ? x - 640.0f : 0.0f, k = 1.0f - d / 270.0f;
    uint32_t m = s_dusk ? (uint32_t)(k * 256.0f) : 256u;
    return ((s_color >> 16 & 255) * m >> 8) << 16 | ((s_color >> 8 & 255) * m >> 8) << 8 | (s_color & 255) * m >> 8;
}
/* One rectangle; an edge that fades in makes a cell of its own. */
static void rect(float dx, float dy, float w, float h, float sx, float sy, float sw, float sh, float fl, float ft, float fr, float fb)
{
    float x[4], y[4], ax[4], ay[4];
    int nx = 0, ny = 0, i, j, k;
    if (dx + w <= -s_side || dx >= 640.0f + s_side || (dx >= 0.0f && dx + w <= 640.0f)) return;
    x[nx] = 0; ax[nx++] = fl > 0 ? 0.0f : 1.0f;
    if (fl > 0) { x[nx] = fl; ax[nx++] = 1.0f; }
    if (fr > 0) { x[nx] = w - fr; ax[nx++] = 1.0f; }
    x[nx] = w; ax[nx++] = fr > 0 ? 0.0f : 1.0f;
    y[ny] = 0; ay[ny++] = ft > 0 ? 0.0f : 1.0f;
    if (ft > 0) { y[ny] = ft; ay[ny++] = 1.0f; }
    if (fb > 0) { y[ny] = h - fb; ay[ny++] = 1.0f; }
    y[ny] = h; ay[ny++] = fb > 0 ? 0.0f : 1.0f;
    for (j = 0; j + 1 < ny; j++)
        for (i = 0; i + 1 < nx; i++) {
            /* the cell's diagonal goes to a corner that is clear, so that a corner fades both ways */
            static const uint8_t A[6] = { 0, 1, 2, 2, 1, 3 }, B[6] = { 0, 1, 3, 0, 3, 2 };
            int flip = (ax[i] * ay[j] == 0.0f && ax[i + 1] * ay[j + 1] == 1.0f) || (ax[i] * ay[j] == 1.0f && ax[i + 1] * ay[j + 1] == 0.0f);
            if (x[i + 1] - x[i] < 0.01f || y[j + 1] - y[j] < 0.01f || s_n + 6 > MAX_V) continue;
            for (k = 0; k < 6; k++) {
                int c = flip ? B[k] : A[k], cx = i + (c & 1), cy = j + (c >> 1);
                Nv2aVertex *v = &s_v[s_n++];
                memset(v, 0, sizeof *v);
                v->x = (dx + x[cx] + s_side) * s_px; v->y = (dy + y[cy]) * s_py; v->rhw = 1.0f;
                v->u = (sx + x[cx] / w * sw) * s_tw; v->v = (sy + y[cy] / h * sh) * s_th;
                v->tex[0][0] = v->u / s_w; v->tex[0][1] = v->v / s_h; v->tex[0][3] = 1.0f; v->fog = 1.0f;
                v->diffuse = dusk(dx + x[cx]) | (uint32_t)(ax[cx] * ay[cy] * 255.0f + 0.5f) << 24;
            }
        }
}
static void pieces(const short (*p)[4], size_t n, int left)
{
    for (; n--; p++) {
        int dy = (*p)[1] & 4095;
        rect((*p)[0], (float)dy, PIECE, PIECE, (*p)[2], (*p)[3], PIECE, PIECE, left ? 0.0f : OVER, (*p)[1] & 4096 ? OVER : 0.0f, left ? OVER : 0.0f, 0.0f);
    }
}
static void rects(const float (*q)[12], size_t n)
{
    for (; n--; q++) rect((*q)[0], (*q)[1], (*q)[2], (*q)[3], (*q)[4], (*q)[5], (*q)[6], (*q)[7], (*q)[8], (*q)[9], (*q)[10], (*q)[11]);
}
#define N(a) (sizeof (a) / sizeof (a)[0])

/* The sides of the picture t, just drawn by pic over 640 x 480 in the middle of a target wide times as wide and w x h in real
 * pixels, whose colour was diffuse. NULL: not one of these pictures, or the screen is wider than the tables go. */
const Nv2aBatch *cs_wide_art(const Nv2aBatch *pic, const Nv2aTexture *t, const uint8_t *px, uint32_t diffuse, float wide, uint32_t w, uint32_t h)
{
    static Nv2aBatch b; static Nv2aRenderState st; static Nv2aTexture tex[4];
    static struct { int kind; uint32_t diffuse, w, h; float wide; } had;
    uint32_t a = diffuse >> 24;
    int kind;
    if (!t || !(kind = kind_of(t, px)) || wide > (640.0f + 2.0f * REACH + 2.0f) / 640.0f) return NULL;
    if (kind != had.kind || diffuse != had.diffuse || w != had.w || h != had.h || wide != had.wide) {
        had.kind = kind; had.diffuse = diffuse; had.w = w; had.h = h; had.wide = wide;
        s_n = 0;
        s_side = 320.0f * (wide - 1.0f);
        s_px = (float)w / 640.0f / wide; s_py = (float)h / 480.0f;     /* the target's x is the title's, stretched by the viewport */
        s_w = (float)t->width; s_h = (float)t->height;
        s_tw = (float)t->width / 640.0f; s_th = (float)t->height / 480.0f;
        /* a picture fading in or out: as it is over black, for the pieces lie on top of each other */
        s_color = ((diffuse >> 16 & 255) * a / 255u) << 16 | ((diffuse >> 8 & 255) * a / 255u) << 8 | (diffuse & 255) * a / 255u;
        s_dusk = kind == LOAD;
        if (kind == MENU) {
            int c[3];
            pieces(MENU_L, N(MENU_L), 1);
            rects(MENU_R0, N(MENU_R0)); pieces(MENU_R, N(MENU_R), 0); rects(MENU_R2, N(MENU_R2));
            color_at(t, px, 0.68f, 0.21f, c);
            if (c[0] > 150) rects(MENU_R3, N(MENU_R3));              /* the panel reaches the right edge: not on the main menu, whose soldier is here */
        }
        else if (kind == TITLE) { pieces(TITLE_L, N(TITLE_L), 1); pieces(TITLE_R, N(TITLE_R), 0); }
        else rects(LOADING, N(LOADING));
    }
    st = *pic->state;
    st.blend_enable = 1; st.blend_src = 0x302; st.blend_dst = 0x303; st.blend_eq = 0x8006;
    st.alpha_test_enable = st.depth_test_enable = st.depth_write = st.cull_enable = st.stencil_enable = st.poly_offset_fill = 0;
    tex[0] = *t;
    b = *pic;                   /* and its combiners: the game puts its colours into a television's range there */
    b.vertices = s_v; b.count = s_n; b.texture = tex; b.state = &st;
    if (b.stages) { b.stages = tex; b.stage_valid = 1; }
    return s_n ? &b : NULL;
}

/* ---- the films ----
 * The logos' film and the game's own trailer are shown larger, so that they fill the screen's width; what is lost is sky
 * above and below. The notice before online play has words near the top, so it is carried on to the sides like the title. Films on black
 * (the Valve logo, the credits) stay in the middle, where black continues them. Told apart by the frame: once both its
 * sides show something the film fills the screen, until a black frame. */
static int film_kind(const uint32_t *px, int had)
{
    static const short P[5][2] = { { 8, 20 }, { 628, 20 }, { 8, 460 }, { 628, 460 }, { 320, 472 } };
    int x, y, lit = 0, l = 0, r = 0, i;
    for (y = 0; y < 480; y += 4)
        for (x = 0; x < 640; x += 4) {
            uint32_t p = px[y * 640 + x];
            if ((p >> 16 & 255) <= 28 && (p >> 8 & 255) <= 28 && (p & 255) <= 28) continue;
            lit++; l += x < 16; r += x >= 624;
        }
    if (lit < 40) return 0;                         /* of 19200 */
    if (had) return had;
    if (l < 20 || r < 20) return 0;                 /* of 480 */
    for (i = 0; i < 5; i++) {
        uint32_t p = px[P[i][1] * 640 + P[i][0]];
        int cr = (int)(p >> 16 & 255), cg = (int)(p >> 8 & 255), cb = (int)(p & 255);
        if (cr <= 16 || cb * 3 >= cr || abs(cr - cg) * 3 >= cg) return 1;
    }
    return 2;
}
static void film_pieces(uint32_t *o, int ow, int side, const uint32_t *px, const short (*p)[4], size_t n, int left)
{
    for (; n--; p++) {
        int dy = (*p)[1] & 4095, top = (*p)[1] & 4096, x, y;
        for (y = 0; y < (int)PIECE; y++)
            for (x = 0; x < (int)PIECE; x++) {
                int tx = (*p)[0] + x, e = left ? (int)PIECE - 1 - x : x, a = 256;
                uint32_t s, *d;
                if (tx < -side || tx >= 640 + side || (tx >= 0 && tx < 640)) continue;
                if (e < (int)OVER) a = (2 * e + 1) * 256 / (2 * (int)OVER);
                if (top && y < (int)OVER) a = a * (2 * y + 1) / (2 * (int)OVER);
                s = px[((*p)[3] + y) * 640 + (*p)[2] + x];
                d = &o[(dy + y) * ow + side + tx];
                *d = 0xFF000000u | (((*d & 0xFF00FFu) * (uint32_t)(256 - a) + (s & 0xFF00FFu) * (uint32_t)a) >> 8 & 0xFF00FFu)
                                 | (((*d & 0xFF00u) * (uint32_t)(256 - a) + (s & 0xFF00u) * (uint32_t)a) >> 8 & 0xFF00u);
            }
    }
}
const uint32_t *cs_wide_film(const uint32_t *px, float wide, int *w, int *h)
{
    static int kind;
    static uint32_t *out; static int cap;
    int side, y;
    if (!px || wide <= 1.0f) { kind = 0; return NULL; }
    if (!(kind = film_kind(px, kind))) return NULL;
    if (kind == 1 || wide > (640.0f + 2.0f * REACH) / 640.0f) {
        *w = 640; *h = (int)(480.0f / wide + 0.5f);
        return px + (480 - *h) / 2 * 640;
    }
    side = (int)(320.0f * (wide - 1.0f) + 0.5f);
    *w = 640 + 2 * side; *h = 480;
    if (cap < *w * 480) { free(out); cap = 0; if (!(out = (uint32_t *)malloc((size_t)*w * 480u * 4u))) return NULL; cap = *w * 480; }
    for (y = 0; y < 480; y++) {                     /* the pieces fade in over the picture's own edge */
        uint32_t *o = out + y * *w; int x;
        for (x = 0; x < side; x++) { o[x] = px[y * 640 + side - 1 - x]; o[side + 640 + x] = px[y * 640 + 639 - x]; }
        memcpy(o + side, px + y * 640, 640 * 4);
    }
    film_pieces(out, *w, side, px, ESRB_L, N(ESRB_L), 1);
    film_pieces(out, *w, side, px, ESRB_R, N(ESRB_R), 0);
    return out;
}
