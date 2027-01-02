/*
 * cs_prompt_art.c -- the buttons in the game's pictures, as the device in use has them.
 *
 * The help lines at the foot of the menus, the button glyphs in the fonts, the controller screens and the title picture
 * all have the Xbox controller's buttons painted in. This finds those pictures by what is in them (cs_prompt_table.h)
 * and makes each again, larger: the old button is taken out (the ground closes over it), and another is drawn in its
 * place, in the look of the game's own: round and glossy, black with a light mark where the Xbox has no colour for it.
 * On the controller screens the controller goes too: the words are lifted off, another controller is drawn in the same
 * faded olive, and the words are put round it with lines to its buttons. For a keyboard they get the keys.
 *
 * Plain C on plain memory: no renderer, no window; tools can run it on a picture.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cs_prompt_art.h"
#include "cs_prompt_table.h"
#include "cs_prompt_pads.h"

#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define RGB_(r, g, b) ((uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float smooth(float a, float b, float v) { v = clamp01((v - a) / (b - a)); return v * v * (3 - 2 * v); }
static float minf(float a, float b) { return a < b ? a : b; }
static float maxf(float a, float b) { return a > b ? a : b; }
static uint32_t mix(uint32_t a, uint32_t b, float t)
{
    int i; uint32_t o = 0;
    for (i = 0; i < 24; i += 8) o |= (uint32_t)((float)(a >> i & 255) * (1 - t) + (float)(b >> i & 255) * t + 0.5f) << i;
    return o;
}

/* ---- finding a picture ---- */

static uint64_t content_key(const uint8_t *p, size_t n)             /* CRC-32 and Adler-32, as the texture pack's */
{
    static uint32_t t[256];
    uint32_t crc = ~0u, a = 1, b = 0, i, k;
    if (!t[1]) for (i = 256; i-- > 0;) { uint32_t v = i; for (k = 0; k < 8; k++) v = v >> 1 ^ (0xEDB88320u & (0u - (v & 1))); t[i] = v; }
    while (n) {
        size_t c = n < 5552 ? n : 5552;
        n -= c;
        while (c--) { crc = crc >> 8 ^ t[(crc ^ *p) & 255]; a += *p++; b += a; }
        a %= 65521; b %= 65521;
    }
    return (uint64_t)~crc << 32 | (b << 16 | a);
}

enum { ID_ROW = 0x100, ID_DIAGRAM = 0x200, ID_FONT = 0x300, ID_ONE = 0x400, ID_TITLE = 0x500 };
int cs_prompt_art_find(unsigned color, unsigned w, unsigned h, const void *data, size_t n)
{
    uint64_t k;
    int i, lo, hi;
    if (!(w == 1024 ? color == 0x0C && (h == 128 || h == 512) : w == 512 ? h == 256 || h == 1024 : w == 32 && h == 32 && (color == 0x0E || color == 0x06))) return 0;
    k = content_key(data, n);
    if (w == 1024 && h == 128) {
        for (lo = 0, hi = N(PT_ROW) - 1; lo <= hi;) { i = (lo + hi) / 2; if (PT_ROW[i].key == k) return ID_ROW + i; if (PT_ROW[i].key < k) lo = i + 1; else hi = i - 1; }
        return 0;
    }
    for (i = 0; w == 1024 && i < N(PT_DIAGRAM); i++) if (PT_DIAGRAM[i].key == k) return ID_DIAGRAM + i;
    for (i = 0; w == 1024 && i < N(PT_TITLE); i++) if (PT_TITLE[i].key == k) return ID_TITLE + i;
    for (i = 0; w == 512 && i < N(PT_FONT); i++) if (PT_FONT[i].key == k && PT_FONT[i].color == color && PT_FONT[i].h == h) return ID_FONT + i;
    for (i = 0; w == 32 && i < N(PT_ONE); i++) if (PT_ONE[i].key == k && PT_ONE[i].color == color) return ID_ONE + i;
    return 0;
}

/* ---- a picture to draw on. Everything is placed in the picture's units (sx, sy of its pixels each), in which a circle
 * is round on the screen. ---- */

typedef struct { uint32_t *px; int w, h; float sx, sy; } Cv;

static void put(uint32_t *q, uint32_t rgb, float a)
{
    uint32_t d = *q, da = d >> 24;
    if (a <= 0.002f) return;
    if (da == 255) { *q = 0xFF000000u | mix(d & 0xFFFFFF, rgb, a > 1 ? 1 : a); return; }
    {
        float b = (float)da / 255, o = a + b * (1 - a);
        *q = (uint32_t)(o * 255 + 0.5f) << 24 | mix(d & 0xFFFFFF, rgb, a / o);
    }
}
typedef struct { int x0, y0, x1, y1; } Box;
static Box box(const Cv *c, float x0, float y0, float x1, float y1)
{
    Box b = { (int)floorf(x0 * c->sx), (int)floorf(y0 * c->sy), (int)ceilf(x1 * c->sx), (int)ceilf(y1 * c->sy) };
    if (b.x0 < 0) b.x0 = 0;
    if (b.y0 < 0) b.y0 = 0;
    if (b.x1 > c->w) b.x1 = c->w;
    if (b.y1 > c->h) b.y1 = c->h;
    return b;
}
#define EACH(c, b) for (int y_ = (b).y0; y_ < (b).y1; y_++) for (int x_ = (b).x0; x_ < (b).x1; x_++)
#define AT(c) (&(c)->px[(size_t)y_ * (size_t)(c)->w + (size_t)x_])
#define UX(c) (((float)x_ + 0.5f) / (c)->sx)
#define UY(c) (((float)y_ + 0.5f) / (c)->sy)
static float cover(const Cv *c, float d) { return clamp01(0.5f - d * (c->sx + c->sy) * 0.5f); }

/* Lines through p (and back to the first: closed), and what they enclose. Only the pixels near an edge are measured. */
static void path(Cv *c, const float (*p)[2], int n, int closed, uint32_t fill, float fa, float w, uint32_t rgb, float a)
{
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, pad = w * 0.5f + 1.5f / minf(c->sx, c->sy), *dist;
    uint8_t *in;
    Box b;
    int i, W, H;
    for (i = 0; i < n; i++) { x0 = minf(x0, p[i][0]); x1 = maxf(x1, p[i][0]); y0 = minf(y0, p[i][1]); y1 = maxf(y1, p[i][1]); }
    b = box(c, x0 - pad, y0 - pad, x1 + pad, y1 + pad);
    W = b.x1 - b.x0; H = b.y1 - b.y0;
    if (W <= 0 || H <= 0) return;
    dist = malloc((size_t)W * H * sizeof *dist); in = calloc((size_t)(W + 1) * H, 1);
    if (!dist || !in) { free(dist); free(in); return; }
    for (i = 0; i < W * H; i++) dist[i] = 1e9f;
    for (i = closed ? 0 : 1; i < n; i++) {
        const float *q = p[i ? i - 1 : n - 1], *e = p[i];
        float vx = e[0] - q[0], vy = e[1] - q[1], l = vx * vx + vy * vy;
        Box g = box(c, minf(q[0], e[0]) - pad, minf(q[1], e[1]) - pad, maxf(q[0], e[0]) + pad, maxf(q[1], e[1]) + pad);
        EACH(c, g) {
            float wx = UX(c) - q[0], wy = UY(c) - q[1], t = l > 0 ? clamp01((wx * vx + wy * vy) / l) : 0, dx = wx - vx * t, dy = wy - vy * t, d = dx * dx + dy * dy, *o = &dist[(y_ - b.y0) * W + x_ - b.x0];
            if (d < *o) *o = d;
        }
        if (fa > 0) for (int y = g.y0; y < g.y1; y++) {
            float yy = ((float)y + 0.5f) / c->sy;
            if ((q[1] > yy) != (e[1] > yy)) {
                int x = (int)ceilf((q[0] + (yy - q[1]) * vx / vy) * c->sx - 0.5f) - b.x0;
                in[(size_t)(y - b.y0) * (W + 1) + (x < 0 ? 0 : x > W ? W : x)] ^= 1;
            }
        }
    }
    for (int y_ = b.y0; y_ < b.y1; y_++) {
        int s = 0;
        for (int x_ = b.x0; x_ < b.x1; x_++) {
            float d = dist[(y_ - b.y0) * W + x_ - b.x0];
            s ^= in[(size_t)(y_ - b.y0) * (W + 1) + x_ - b.x0];
            d = d < 1e8f ? sqrtf(d) : 1e4f;
            if (fa > 0 && (s || d < pad)) put(AT(c), fill, cover(c, s ? -d : d) * fa);
            if (w > 0 && d < pad) put(AT(c), rgb, cover(c, d - w * 0.5f) * a);
        }
    }
    free(dist); free(in);
}
static void line(Cv *c, const float (*p)[2], int n, float w, uint32_t rgb, float a) { path(c, p, n, 0, 0, 0, w, rgb, a); }
static void poly(Cv *c, const float (*p)[2], int n, uint32_t rgb, float a) { path(c, p, n, 1, rgb, a, 0, 0, 0); }
static float rbox(float x, float y, float hw, float hh, float r)    /* how far outside a box with round corners */
{
    float dx = fabsf(x) - hw + r, dy = fabsf(y) - hh + r;
    return hypotf(maxf(dx, 0), maxf(dy, 0)) + minf(maxf(dx, dy), 0) - r;
}

/* ---- letters: strokes on a grid of 4 by 6 (M, W 6 wide), squared off as the game's own ---- */

static const char *glyph(char ch)
{
    static const char *const G[128] = {
        ['A'] = "060110304146 0444", ['B'] = "0333424130000636454433", ['C'] = "4130100105163645", ['D'] = "00304145360600", ['E'] = "40000646 0333",
        ['F'] = "400006 0333", ['G'] = "41301001051636454323", ['H'] = "0006 4046 0343", ['I'] = "0006", ['J'] = "4045361605", ['K'] = "0006 4003 0346",
        ['L'] = "000646", ['M'] = "0600346066", ['N'] = "06004640", ['O'] = "103041453616050110", ['P'] = "06003041423303", ['Q'] = "103041453616050110 3446",
        ['R'] = "06003041423303 2346", ['S'] = "413010010213334445361605", ['T'] = "0040 2026", ['U'] = "000516364540", ['V'] = "002640", ['W'] = "0016325660",
        ['X'] = "0046 4006", ['Y'] = "002340 2326", ['Z'] = "00400646", ['0'] = "103041453616050110", ['1'] = "011016", ['2'] = "01103041420646",
        ['3'] = "011030414233 13334445361605", ['4'] = "36300444", ['5'] = "400003334445361605", ['6'] = "4130100105163645443303", ['7'] = "004016",
        ['8'] = "103041423313020110 1333444536160504 0413", ['9'] = "433313020110304145361605", ['+'] = "0343 2125", ['-'] = "0343", ['.'] = "0606", [','] = "1506",
        ['/'] = "0640", ['?'] = "01103041422324 2626", [';'] = "1212 1506", ['\''] = "0002", ['['] = "20000626", [']'] = "00202606", ['\\'] = "0046", ['`'] = "0011",
        ['='] = "0242 0444",
        ['^'] = "2026 032043", ['v'] = "2026 032643", ['<'] = "0343 200326", ['>'] = "0343 204326",                  /* arrows */
        ['_'] = "03056563", ['b'] = "206066260320 3254 3452", ['e'] = "606404 220426", ['t'] = "0343 214325 5155", ['s'] = "2003131636334320", /* space, backspace, enter, tab, shift */
        ['m'] = "0141 0343 0545", ['c'] = "0040430300 1516565333", ['r'] = "2024 0012 4032", ['p'] = "000632 3200", ['q'] = "400632 3240",
    };
    return (unsigned char)ch < 128 ? G[(unsigned char)ch] : NULL;
}
static float glyph_w(char ch)
{
    const char *g = glyph(ch);
    float w = 0;
    if (!g) return 2;
    for (; *g; g += g[0] == ' ' ? 1 : 2) if (*g != ' ') w = maxf(w, (float)(g[0] - '0'));
    return w;
}
static float text_w(const char *s) { float w = 0; for (; *s; s++) w += glyph_w(*s) + (s[1] ? 1.9f : 0); return w; }
/* In the middle of cx, cy, h high, no wider than maxw; w: the stroke, of the height. */
static void text(Cv *c, float cx, float cy, float h, float maxw, const char *s, float w, uint32_t rgb, float a)
{
    float ky = h / 6, tw = text_w(s), kx = ky, x;
    if (tw * kx > maxw && tw > 0) { kx = maxw / tw; if (kx < ky * 0.72f) ky = kx / 0.72f; }
    x = cx - tw * kx / 2;
    for (; *s; s++) {
        const char *g = glyph(*s);
        float p[24][2];
        int n = 0;
        for (; g;) {
            if (!*g || *g == ' ') { if (n) line(c, p, n, w * ky * 6, rgb, a); n = 0; if (!*g) break; g++; continue; }
            p[n][0] = x + (float)(g[0] - '0') * kx; p[n][1] = cy + ((float)(g[1] - '0') - 3) * ky; n++; g += 2;
        }
        x += (glyph_w(*s) + 1.9f) * kx;
    }
}

/* ---- the buttons ---- */

enum { M_NONE, M_TEXT, M_CROSS, M_CIRCLE, M_SQUARE, M_TRIANGLE, M_PLAY, M_BACK, M_DPAD };
static void mark(Cv *c, float x, float y, float r, int m, const char *s, float grow, uint32_t rgb, float a)
{
    float w = r * 0.20f + grow, k = r * 0.44f;
    switch (m) {
    case M_TEXT: text(c, x, y, r * 1.08f, r * 1.25f, s, 0.17f + grow / (r * 1.08f), rgb, a); break;
    case M_CROSS: { float p[2][2] = { { x - k, y - k }, { x + k, y + k } }, q[2][2] = { { x + k, y - k }, { x - k, y + k } }; line(c, p, 2, w, rgb, a); line(c, q, 2, w, rgb, a); break; }
    case M_SQUARE: { float p[5][2] = { { x - k, y - k }, { x + k, y - k }, { x + k, y + k }, { x - k, y + k }, { x - k, y - k } }; line(c, p, 5, w, rgb, a); break; }
    case M_TRIANGLE: { float t = r * 0.56f, p[4][2] = { { x, y - t }, { x + t * 0.95f, y + t * 0.6f }, { x - t * 0.95f, y + t * 0.6f }, { x, y - t } }; line(c, p, 4, w, rgb, a); break; }
    case M_CIRCLE: { Box b = box(c, x - r, y - r, x + r, y + r); EACH(c, b) put(AT(c), rgb, cover(c, fabsf(hypotf(UX(c) - x, UY(c) - y) - r * 0.50f) - w * 0.5f) * a); break; }
    case M_PLAY: case M_BACK: { float d = m == M_PLAY ? 1 : -1, p[3][2] = { { x - d * r * 0.34f, y - r * 0.46f }, { x + d * r * 0.52f, y }, { x - d * r * 0.34f, y + r * 0.46f } }; if (grow > 0) { float q[4][2]; memcpy(q, p, sizeof p); memcpy(q[3], p[0], sizeof q[3]); line(c, q, 4, grow * 2, rgb, a); } poly(c, p, 3, rgb, a); break; }
    case M_DPAD: { float l = r * 0.62f + grow / 2, t = r * 0.21f + grow / 2, p[12][2] = { { x - t, y - l }, { x + t, y - l }, { x + t, y - t }, { x + l, y - t }, { x + l, y + t }, { x + t, y + t }, { x + t, y + l }, { x - t, y + l }, { x - t, y + t }, { x - l, y + t }, { x - l, y - t }, { x - t, y - t } }; poly(c, p, 12, rgb, a); break; }
    default: break;
    }
}
/* The game's black START button: light from above on a black ball (hw = r), or on a wider plate. v: -1 top to 1 bottom. */
static uint32_t black_gloss(float v)
{
    uint32_t o = mix(RGB_(206, 208, 206), RGB_(58, 60, 58), smooth(-0.95f, -0.12f, v));
    o = mix(o, RGB_(14, 15, 14), smooth(-0.16f, 0.10f, v));
    return mix(o, RGB_(52, 54, 52), smooth(0.45f, 1.0f, v));
}
static void plate(Cv *c, float x, float y, float hw, float hh, float r)
{
    Box b = box(c, x - hw - 3, y - hh - 3, x + hw + 4, y + hh + 4);
    float k = minf(hh, hw);
    EACH(c, b) {
        float u = UX(c) - x, v = UY(c) - y, d = rbox(u, v, hw, hh, r), s = rbox(u - k * 0.10f, v - k * 0.14f, hw, hh, r);
        put(AT(c), 0, 0.45f * (1 - smooth(-0.10f * k, 0.16f * k, s)));
        put(AT(c), RGB_(22, 24, 22), cover(c, d));
        put(AT(c), black_gloss(v / hh), cover(c, d + 0.09f * k));
    }
}
static void ball(Cv *c, float x, float y, float r, uint32_t dark, uint32_t base, uint32_t light)
{
    Box b = box(c, x - r * 1.3f, y - r * 1.3f, x + r * 1.35f, y + r * 1.35f);
    EACH(c, b) {
        float u = (UX(c) - x) / r, v = (UY(c) - y) / r, l = hypotf(u, v), t;
        uint32_t o;
        put(AT(c), 0, 0.5f * (1 - smooth(0.90f, 1.16f, hypotf(u - 0.10f, v - 0.14f))));
        put(AT(c), dark, cover(c, (l - 1) * r));
        t = hypotf(u, v + 0.05f);
        o = mix(base, light, smooth(0.15f, 0.95f, v));                                                  /* lit through from below */
        o = mix(o, RGB_(255, 255, 255), 0.88f * smooth(-0.34f, -0.72f, v) * (1 - smooth(0.80f, 0.90f, t)));       /* the sheen on top */
        o = mix(o, light, 0.5f * smooth(0.55f, 0.85f, fabsf(u)));
        put(AT(c), o, cover(c, (l - 0.90f) * r));
    }
}

static int face_style(int st) { return st == PROMPT_PRO || st == PROMPT_JOYCON ? 2 : st == PROMPT_PS4 || st == PROMPT_PS5 ? 1 : 0; }
const char *cs_prompt_art_name(int st, int b)
{
    static const char *const NAME[3][PB_COUNT] = {
        { "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Left stick click", "Right stick click", "BACK", "START", "D-pad" },
        { "Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2", "L3", "R3", "Share", "Options", "D-pad" },
        { "B", "A", "Y", "X", "L", "R", "ZL", "ZR", "Left stick click", "Right stick click", "Minus", "Plus", "D-pad" } };
    if (b < 0 || b >= PB_COUNT) return "";
    if (st == PROMPT_XONE && b >= PB_BACK && b <= PB_START) return b == PB_BACK ? "View" : "Menu";
    if (st == PROMPT_PS5 && b == PB_BACK) return "Create";
    return NAME[face_style(st)][b];
}

/* A key as it is written on a cap. small: there is room for two letters or a sign. */
static const char *key_text(int vk, int small)
{
    static char one[2];
    static const struct { uint8_t vk; const char *t, *s; } K[] = {
        { 0x20, "SPACE", "_" }, { 0x08, "BKSP", "b" }, { 0x0D, "ENTER", "e" }, { 0x09, "TAB", "t" }, { 0x10, "SHIFT", "s" }, { 0xA0, "SHIFT", "s" }, { 0xA1, "SHIFT", "s" },
        { 0x11, "CTRL", "CT" }, { 0xA2, "CTRL", "CT" }, { 0xA3, "CTRL", "CT" }, { 0x12, "ALT", "AL" }, { 0x14, "CAPS", "CA" }, { 0x25, "<", "<" }, { 0x26, "^", "^" }, { 0x27, ">", ">" }, { 0x28, "v", "v" },
        { 0x21, "PGUP", "PU" }, { 0x22, "PGDN", "PD" }, { 0x23, "END", "EN" }, { 0x24, "HOME", "HM" }, { 0x2D, "INS", "IN" }, { 0x2E, "DEL", "DE" }, { 0x6A, "NUM X", "X" }, { 0x6B, "NUM +", "+" },
        { 0x6D, "NUM -", "-" }, { 0x6E, "NUM .", "." }, { 0x6F, "NUM /", "/" }, { 0xBA, ";", ";" }, { 0xBB, "=", "=" }, { 0xBC, ",", "," }, { 0xBD, "-", "-" }, { 0xBE, ".", "." }, { 0xBF, "/", "/" },
        { 0xC0, "`", "`" }, { 0xDB, "[", "[" }, { 0xDC, "\\", "\\" }, { 0xDD, "]", "]" }, { 0xDE, "'", "'" } };
    static const char *const FN[12] = { "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12" };
    static const char *const NUM[10] = { "NUM 0", "NUM 1", "NUM 2", "NUM 3", "NUM 4", "NUM 5", "NUM 6", "NUM 7", "NUM 8", "NUM 9" };
    int i;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { one[0] = (char)vk; return one; }
    if (vk >= 0x60 && vk <= 0x69) return small ? NUM[vk - 0x60] + 4 : NUM[vk - 0x60];
    if (vk >= 0x70 && vk <= 0x7B) return FN[vk - 0x70];
    for (i = 0; i < N(K); i++) if (K[i].vk == vk) return small ? K[i].s : K[i].t;
    return vk ? "?" : "-";
}
static int is_mouse(int vk) { return vk == 1 || vk == 2 || vk == 4 || vk == 5 || vk == 6 || vk == 0x0E || vk == 0x0F; }
/* A mouse, the button or the wheel in question lit. vk 0: none. */
static void mouse(Cv *c, float x, float y, float hh, int vk, uint32_t body, uint32_t ink, uint32_t lit)
{
    float hw = hh * 0.68f, lw = hh * 0.11f, top = y - hh, mid = y - hh * 0.12f;
    Box b = box(c, x - hw - 2, y - hh - 2, x + hw + 2, y + hh + 2);
    EACH(c, b) {
        float px = UX(c), py = UY(c), d = rbox(px - x, py - y, hw, hh, hw * 0.92f);
        uint32_t o = body;
        if (py < mid && ((vk == 1 && px < x) || (vk == 2 && px > x))) o = lit;
        put(AT(c), ink, cover(c, d));
        put(AT(c), o, cover(c, d + lw));
        if (d < -lw * 0.5f) {
            put(AT(c), ink, cover(c, fabsf(py - mid) - lw * 0.4f));
            if (py < mid) put(AT(c), ink, cover(c, fabsf(px - x) - lw * 0.4f));
        }
    }
    {
        int wheel = vk == 4 || vk == 0x0E || vk == 0x0F;
        float wy = top + hh * 0.48f, w[2][2] = { { x, wy - hh * 0.16f }, { x, wy + hh * 0.16f } };
        line(c, w, 2, hh * 0.38f, ink, 1);
        line(c, w, 2, hh * 0.20f, wheel ? lit : body, 1);
        if (vk == 0x0E || vk == 0x0F || vk == 5 || vk == 6) text(c, x, y + hh * 0.42f, hh * 0.5f, hw * 1.4f, vk == 0x0E ? "^" : vk == 0x0F ? "v" : vk == 5 ? "4" : "5", 0.2f, ink, 1);
    }
}
/* The half width a cap for vk takes at this size. */
static float cap_hw(int vk, float r, float maxhw, int small)
{
    float w;
    if (is_mouse(vk)) return r * 0.72f;
    w = text_w(key_text(vk, small)) * (r * 0.92f / 6) / 2 + r * 0.42f;
    return maxf(r * 0.94f, minf(w, maxhw));
}
static void keycap(Cv *c, float x, float y, float r, float hw, int vk, int small)
{
    float hh = r * 0.94f;
    if (is_mouse(vk)) { mouse(c, x, y, r, vk, RGB_(236, 238, 230), RGB_(44, 46, 42), RGB_(150, 176, 0)); return; }
    {
        Box b = box(c, x - hw - 3, y - hh - 3, x + hw + 4, y + hh + 4);
        EACH(c, b) {
            float u = UX(c) - x, v = UY(c) - y, d = rbox(u, v, hw, hh, r * 0.24f), f = rbox(u, v + r * 0.09f, hw - r * 0.17f, hh - r * 0.20f, r * 0.20f);
            put(AT(c), 0, 0.45f * (1 - smooth(-0.1f * r, 0.17f * r, rbox(u - r * 0.09f, v - r * 0.12f, hw, hh, r * 0.24f))));
            put(AT(c), RGB_(48, 50, 46), cover(c, d));
            put(AT(c), RGB_(168, 172, 160), cover(c, d + 0.08f * r));
            put(AT(c), mix(RGB_(252, 253, 248), RGB_(222, 225, 212), clamp01(v / hh * 0.5f + 0.5f)), cover(c, f));
        }
    }
    text(c, x, y - r * 0.09f, r * (small ? 1.0f : 0.92f), (hw - r * 0.36f) * 2, key_text(vk, small), small ? 0.16f : 0.15f, RGB_(40, 42, 38), 1);
}

/* Button b as the look has it, r its half height. left: how far to the left of x - r it may go as well. */
static void button(Cv *c, float x, float y, float r, float left, int b, const PromptLook *k, int small)
{
    static const uint32_t XC[4][4] = {                              /* rim, body, its light, the letter */
        { RGB_(22, 84, 14), RGB_(52, 160, 20), RGB_(214, 250, 20), RGB_(10, 92, 6) }, { RGB_(140, 24, 28), RGB_(226, 92, 92), RGB_(255, 222, 220), RGB_(190, 10, 14) },
        { RGB_(24, 70, 150), RGB_(96, 166, 240), RGB_(216, 242, 255), RGB_(28, 84, 176) }, { RGB_(140, 84, 0), RGB_(246, 186, 8), RGB_(255, 244, 120), RGB_(172, 88, 0) } };
    static const uint32_t PC[4] = { RGB_(140, 190, 246), RGB_(255, 112, 112), RGB_(246, 138, 222), RGB_(84, 224, 178) };
    int st = k->style, f = face_style(st);
    const char *s = NULL;
    if (st == PROMPT_KEYS) {
        int vk = k->nowkey[b];
        float hw = cap_hw(vk, r, r + left / 2, small);
        keycap(c, x + r * 0.94f - hw < x ? x + r * 0.94f - hw : x, y, r, hw, vk, small);
        return;
    }
    if (b <= PB_Y && f == 0) {
        static const char *const L[4] = { "A", "B", "X", "Y" };
        ball(c, x, y, r, XC[b][0], XC[b][1], XC[b][2]);
        mark(c, x, y, r, M_TEXT, L[b], r * 0.12f, mix(XC[b][3], 0, 0.45f), 1);
        mark(c, x, y, r, M_TEXT, L[b], 0, XC[b][3], 1);
        return;
    }
    if (b <= PB_Y || b == PB_DPAD || b == PB_L3 || b == PB_R3 || (b >= PB_BACK && st != PROMPT_PS4)) {
        static const int PM[4] = { M_CROSS, M_CIRCLE, M_SQUARE, M_TRIANGLE };
        static const char *const NL[4] = { "B", "A", "Y", "X" };
        uint32_t col = RGB_(240, 242, 236);
        int m = M_TEXT;
        if (b <= PB_Y) { if (f == 1) { m = PM[b]; if (st == PROMPT_PS4) col = PC[b]; } else s = NL[b]; }
        else if (b == PB_DPAD) m = M_DPAD;
        else if (b == PB_L3) s = f == 1 ? "L3" : "LS";
        else if (b == PB_R3) s = f == 1 ? "R3" : "RS";
        else if (f == 2) s = b == PB_BACK ? "-" : "+";
        else if (st == PROMPT_X360) m = b == PB_BACK ? M_BACK : M_PLAY;
        else s = b == PB_START ? "m" : st == PROMPT_PS5 ? "r" : "c";
        plate(c, x, y, r, r, r);
        mark(c, x, y, r, m, s, r * 0.14f, RGB_(8, 9, 8), 0.8f);
        mark(c, x, y, r, m, s, 0, col, 1);
        return;
    }
    {
        static const char *const L[3][6] = { { "LB", "RB", "LT", "RT", "", "" }, { "L1", "R1", "L2", "R2", "SHARE", "OPTIONS" }, { "L", "R", "ZL", "ZR", "", "" } };
        float hh = r * (b >= PB_BACK ? 0.72f : 0.86f), hw = r * 1.0f, tw;
        s = L[f][b >= PB_BACK ? b - PB_BACK + 4 : b - PB_LB];
        tw = text_w(s) * hh * 1.10f / 6 / 2 + hh * 0.5f;
        if (tw > hw) hw = minf(tw, r + left / 2);
        if (hw > r) x = x + r - hw;
        plate(c, x, y, hw, hh, b == PB_LT || b == PB_RT ? hh * 0.75f : hh * 0.45f);
        text(c, x, y, hh * 1.10f, (hw - hh * 0.38f) * 2, s, 0.28f, RGB_(8, 9, 8), 0.8f);
        text(c, x, y, hh * 1.10f, (hw - hh * 0.38f) * 2, s, 0.15f, RGB_(240, 242, 236), 1);
    }
}

/* ---- the ground under a button ---- */

/* Closes the holes (mask 1) in a picture with what is round them: averaged down until there are none, and back up. */
static void heal(uint32_t *px, int stride, int w, int h, const uint8_t *mask)
{
    struct { float *v; int w, h; } L[12];
    int n = 1, i, x, y, c;
    L[0].w = w; L[0].h = h; L[0].v = malloc((size_t)w * h * 4 * sizeof(float));
    if (!L[0].v) return;
    for (i = 0; i < w * h; i++) {
        uint32_t p = px[(size_t)(i / w) * stride + i % w];
        float a = mask[i] ? 0.0f : 1.0f;
        for (c = 0; c < 3; c++) L[0].v[i * 4 + c] = (float)(p >> (c * 8) & 255) * a;
        L[0].v[i * 4 + 3] = a;
    }
    while (n < 12 && (L[n - 1].w > 1 || L[n - 1].h > 1)) {
        int W = L[n - 1].w, H = L[n - 1].h, w2 = (W + 1) / 2, h2 = (H + 1) / 2;
        const float *s = L[n - 1].v;
        float *d = calloc((size_t)w2 * h2 * 4, sizeof(float));
        if (!d) break;
        for (y = 0; y < H; y++) for (x = 0; x < W; x++) for (c = 0; c < 4; c++) d[((y / 2) * w2 + x / 2) * 4 + c] += s[(y * W + x) * 4 + c];
        for (i = 0; i < w2 * h2; i++) if (d[i * 4 + 3] > 1) { float k = 1 / d[i * 4 + 3]; for (c = 0; c < 4; c++) d[i * 4 + c] *= k; }
        L[n].v = d; L[n].w = w2; L[n].h = h2; n++;
    }
    for (i = n - 2; i >= 0; i--) {                                  /* from the coarsest: fill what is missing by the level above */
        int W = L[i].w, H = L[i].h, W2 = L[i + 1].w, H2 = L[i + 1].h;
        for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
            float *d = &L[i].v[(y * W + x) * 4], fx = (float)x * 0.5f - 0.25f, fy = (float)y * 0.5f - 0.25f, tx, ty;
            int x0, y0, x1, y1;
            if (d[3] >= 1) continue;
            x0 = (int)floorf(fx); y0 = (int)floorf(fy); tx = fx - (float)x0; ty = fy - (float)y0;
            x1 = x0 + 1 < W2 ? x0 + 1 : W2 - 1; y1 = y0 + 1 < H2 ? y0 + 1 : H2 - 1;
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            for (c = 0; c < 3; c++) {
                const float *v = L[i + 1].v;
                float a = v[(y0 * W2 + x0) * 4 + c] * (1 - tx) + v[(y0 * W2 + x1) * 4 + c] * tx, b = v[(y1 * W2 + x0) * 4 + c] * (1 - tx) + v[(y1 * W2 + x1) * 4 + c] * tx;
                d[c] += (a * (1 - ty) + b * ty) * (1 - d[3]);
            }
            d[3] = 1;
        }
    }
    for (i = 0; i < w * h; i++) if (mask[i]) {
        uint32_t o = 0xFF000000u;
        for (c = 0; c < 3; c++) o |= (uint32_t)(clamp01(L[0].v[i * 4 + c] / 255) * 255 + 0.5f) << (c * 8);
        px[(size_t)(i / w) * stride + i % w] = o;
    }
    for (i = 0; i < n; i++) free(L[i].v);
}
/* k times as large, as the GPU would stretch it: the picture looks the same. */
static uint32_t *enlarge(const uint32_t *s, int w, int h, int k)
{
    uint32_t *d = malloc((size_t)w * k * h * k * 4);
    int x, y, W = w * k;
    if (!d) return NULL;
    for (y = 0; y < h * k; y++) {
        int sy = y * 2 + 1 - k, y0 = sy >= 0 ? sy / (2 * k) : -1, ty = sy - y0 * 2 * k, y1 = y0 + 1 < h ? y0 + 1 : h - 1;
        const uint32_t *a = s + (size_t)(y0 < 0 ? 0 : y0) * w, *b = s + (size_t)y1 * w;
        uint32_t m = (uint32_t)(ty * 256 / (2 * k));
        for (x = 0; x < W; x++) {
            int sx = x * 2 + 1 - k, x0 = sx >= 0 ? sx / (2 * k) : -1, tx = sx - x0 * 2 * k, x1 = x0 + 1 < w ? x0 + 1 : w - 1;
            uint32_t n = (uint32_t)(tx * 256 / (2 * k)), p, q, r, t, lo, hi;
            if (x0 < 0) x0 = 0;
            p = a[x0]; q = a[x1]; r = b[x0]; t = b[x1];
            if (p == q && p == r && p == t) { d[(size_t)y * W + x] = p; continue; }
            {
                uint32_t pl = (p & 0xFF00FF) * (256 - n) + (q & 0xFF00FF) * n, ph = (p >> 8 & 0xFF00FF) * (256 - n) + (q >> 8 & 0xFF00FF) * n;
                uint32_t rl = (r & 0xFF00FF) * (256 - n) + (t & 0xFF00FF) * n, rh = (r >> 8 & 0xFF00FF) * (256 - n) + (t >> 8 & 0xFF00FF) * n;
                pl = pl >> 8 & 0xFF00FF; ph = ph >> 8 & 0xFF00FF; rl = rl >> 8 & 0xFF00FF; rh = rh >> 8 & 0xFF00FF;
                lo = (pl * (256 - m) + rl * m) >> 8 & 0xFF00FF; hi = (ph * (256 - m) + rh * m) >> 8 & 0xFF00FF;
                d[(size_t)y * W + x] = lo | hi << 8;
            }
        }
    }
    return d;
}

/* ---- a controller in the faded olive of the controller screens ---- */

typedef struct { int art; float cx, cy, half; } Pad;
/* Where a part is, and how large. */
static int part(const Pad *p, const char *name, float *x, float *y, float *r)
{
    int i, j;
    for (i = 0; i < ART[p->art].n; i++) {
        const ArtShape *a = &ART_SH[ART[p->art].first + i];
        const int16_t (*q)[2] = ART_PT + a->at;
        float k = p->half / 10000, x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        if (strcmp(a->part, name)) continue;
        if (a->kind == 2) { *x = p->cx + q[0][0] * k; *y = p->cy + q[0][1] * k; *r = q[1][0] * k; return 1; }
        for (j = 0; j < a->n; j++) { x0 = minf(x0, q[j][0]); x1 = maxf(x1, q[j][0]); y0 = minf(y0, q[j][1]); y1 = maxf(y1, q[j][1]); }
        *x = p->cx + (x0 + x1) / 2 * k; *y = p->cy + (y0 + y1) / 2 * k; *r = minf(x1 - x0, y1 - y0) / 2 * k;
        return 1;
    }
    return 0;
}
static void pad_draw(Cv *to, const Pad *p, const PromptLook *look)
{
    static const uint32_t FILL[7] = { 0, RGB_(128, 131, 78), RGB_(118, 121, 70), RGB_(120, 123, 72), RGB_(121, 124, 73), RGB_(142, 145, 90), RGB_(186, 188, 130) };
    float k = p->half / 10000, top = p->cy - p->half, tx = p->cx - p->half * 1.05f;
    int i, j, on_button = 0, W = (int)(p->half * 2.1f * to->sx), H = (int)(p->half * 2 * to->sy), x, y;
    Cv c = { NULL, W, H, to->sx, to->sy };
    float (*pt)[2] = malloc(sizeof *pt * 1024);
    c.px = calloc((size_t)W * H, 4);
    if (!c.px || !pt) { free(c.px); free(pt); return; }
    for (i = 0; i < ART[p->art].n; i++) {
        const ArtShape *a = &ART_SH[ART[p->art].first + i];
        const int16_t (*q)[2] = ART_PT + a->at;
        float w = a->w * k * (a->line == 1 ? 0.8f : a->line == 3 ? 1.5f : 1.0f);
        uint32_t lc = a->line == 1 ? RGB_(184, 187, 128) : RGB_(168, 171, 114), fc = FILL[a->fill];
        int face = a->kind == 2 && a->part[0] && !a->part[1], key = a->part[0] == 'k', lit = 0;
        if (face) { fc = RGB_(192, 195, 140); lc = RGB_(214, 217, 160); on_button = 1; }
        else if (a->line == 3) lc = on_button ? RGB_(104, 107, 58) : RGB_(206, 209, 152);
        else if (a->kind != 1) on_button = 0;
        if (key && look) for (j = 0; j < PK_COUNT * 3; j++) { int v = look->key[j / 3][j % 3], m = atoi(a->part + 1); if (v && (v == m || (v == 0x10 && m == 0xA0) || (v == 0x11 && m == 0xA2))) lit = 1; }
        if (lit) { fc = RGB_(232, 236, 186); lc = RGB_(244, 247, 204); }
        if (w > 0 && w < 0.55f) w = 0.55f;
        if (a->kind == 2) {
            float cx = p->cx - tx + q[0][0] * k, cy = p->cy - top + q[0][1] * k, r = q[1][0] * k;
            Box b = box(&c, cx - r - w - 1, cy - r - w - 1, cx + r + w + 1, cy + r + w + 1);
            EACH(&c, b) {
                float d = hypotf(UX(&c) - cx, UY(&c) - cy) - r;
                if (a->fill || face) put(AT(&c), fc, cover(&c, d));
                if (a->w) put(AT(&c), lc, cover(&c, fabsf(d) - w / 2));
            }
            continue;
        }
        if (a->n > 1000) continue;
        for (j = 0; j < a->n; j++) { pt[j][0] = p->cx - tx + q[j][0] * k; pt[j][1] = p->cy - top + q[j][1] * k; }
        path(&c, pt, a->n, a->kind == 0, fc, a->kind == 0 && a->fill ? 1.0f : 0.0f, a->w ? w : 0, lc, 1);
    }
    {   /* over the ground, which shows through a little */
        int ox = (int)(tx * to->sx), oy = (int)(top * to->sy);
        for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
            uint32_t v = c.px[(size_t)y * W + x];
            if (v >> 24 && x + ox >= 0 && x + ox < to->w && y + oy >= 0 && y + oy < to->h) put(&to->px[(size_t)(y + oy) * to->w + x + ox], v & 0xFFFFFF, (float)(v >> 24) / 255 * 0.82f);
        }
    }
    free(c.px); free(pt);
}

/* ---- the controller screens ---- */

#define TX 1.6f                         /* their texels to a unit */
#define TY (512.0f / 480.0f)
#define INK RGB_(50, 50, 14)
#define LEFT 78.0f                      /* inside their frame */
#define RIGHT 568.0f
#define TOP 176.0f
#define BOTTOM 345.0f

typedef struct { int what, x, y, w, h; uint8_t *a; } Word;          /* lifted ink, w x h texels; x, y: where it was */
static int lum(uint32_t p) { return (int)((p >> 16 & 255) * 77 + (p >> 8 & 255) * 150 + (p & 255) * 29) >> 8; }
static int in_duke(float x, float y, int dx, int dy)
{
    int i, j = N(PT_DUKE) - 1, in = 0;
    for (i = 0; i < N(PT_DUKE); j = i++) {
        float ax = (float)PT_DUKE[i][0] + (float)dx, ay = (float)PT_DUKE[i][1] + (float)dy, bx = (float)PT_DUKE[j][0] + (float)dx, by = (float)PT_DUKE[j][1] + (float)dy;
        if ((ay > y) != (by > y) && x < (bx - ax) * (y - ay) / (by - ay) + ax) in = !in;
    }
    return in;
}
static void lift(Word *o, const uint32_t *s, int x0, int y0, int x1, int y1)
{
    int x, y, i;
    memset(o, 0, sizeof *o);
    o->w = x1 - x0; o->h = y1 - y0; o->x = x0; o->y = y0;
    if (o->w <= 0 || o->h <= 0 || !(o->a = malloc((size_t)o->w * o->h))) { o->w = o->h = 0; return; }
    for (x = 0; x < o->w; x++) {                                    /* the ground's brightness here: it may be the old controller */
        int hist[256] = { 0 }, n = 0, g = 200;
        for (y = y0 - 2; y < y1 + 2; y++) for (i = x0 + x - 3; i <= x0 + x + 3; i++) { int l = lum(s[y * 1024 + i]); if (l > 120) { hist[l]++; n++; } }
        for (i = 255, n = n * 2 / 5; i > 120; i--) if ((n -= hist[i]) <= 0) { g = i; break; }
        g -= g > 180 ? 14 : 8;
        for (y = 0; y < o->h; y++) o->a[y * o->w + x] = (uint8_t)(255 * clamp01((float)(g - lum(s[(y + y0) * 1024 + x + x0])) / (float)(g - 62)));
    }
}
/* Its top left corner at x, y (units). */
static void word(Cv *c, const Word *w, float x, float y)
{
    Box b = box(c, x, y, x + w->w / TX, y + w->h / TY);
    if (!w->a) return;
    EACH(c, b) {
        float u = (UX(c) - x) * TX - 0.5f, v = (UY(c) - y) * TY - 0.5f, a = 0;
        int i, j, x0 = (int)floorf(u), y0 = (int)floorf(v);
        for (j = 0; j < 2; j++) for (i = 0; i < 2; i++)
            if (x0 + i >= 0 && x0 + i < w->w && y0 + j >= 0 && y0 + j < w->h)
                a += (float)w->a[(y0 + j) * w->w + x0 + i] / 255 * (i ? u - (float)x0 : 1 - u + (float)x0) * (j ? v - (float)y0 : 1 - v + (float)y0);
        put(AT(c), INK, smooth(0.10f, 0.90f, a));
    }
}
typedef struct { int what, first, n; float w, h, y; float ax, ay, ar; int btn, right; } Label;     /* one or more words that stay together */
static void group(const Word *w, const Label *l, float *x0, float *y0, float *x1, float *y1)
{
    int i;
    *x0 = *y0 = 1e9f; *x1 = *y1 = -1e9f;
    for (i = l->first; i < l->first + l->n; i++) if (w[i].w) {
        *x0 = minf(*x0, w[i].x / TX); *y0 = minf(*y0, w[i].y / TY); *x1 = maxf(*x1, (w[i].x + w[i].w) / TX); *y1 = maxf(*y1, (w[i].y + w[i].h) / TY);
    }
}
static void words(Cv *c, const Word *w, const Label *l, float x, float y)
{
    float x0, y0, x1, y1;
    int i;
    group(w, l, &x0, &y0, &x1, &y1);
    for (i = l->first; i < l->first + l->n; i++) word(c, &w[i], x + w[i].x / TX - x0, y + w[i].y / TY - y0);
}

/* The size of a controller's drawing: half its width, and where its middle goes so that it stands in the frame. */
static Pad pad_for(int style, float room)
{
    static const int8_t ARTS[PROMPT_STYLES] = { [PROMPT_X360] = ART_X360, [PROMPT_XONE] = ART_XONE, [PROMPT_PS4] = ART_PS4, [PROMPT_PS5] = ART_PS5, [PROMPT_PRO] = ART_PRO, [PROMPT_JOYCON] = ART_JOYCON };
    Pad p = { ARTS[style], 0, 0, 0 };
    float y0 = 1e9f, y1 = -1e9f;
    int i, j;
    for (i = 0; i < ART[p.art].n; i++) {
        const ArtShape *a = &ART_SH[ART[p.art].first + i];
        for (j = 0; j < (a->kind == 2 ? 1 : a->n); j++) { y0 = minf(y0, ART_PT[a->at + j][1]); y1 = maxf(y1, ART_PT[a->at + j][1]); }
    }
    y0 /= 10000; y1 /= 10000;
    p.half = minf(room / 2, minf(112, (BOTTOM - TOP - 10) / (y1 - y0)));
    p.cy = (TOP + BOTTOM) / 2 - (y0 + y1) / 2 * p.half;
    return p;
}

static int by_place(const void *a, const void *b) { const Label *p = a, *q = b; return p->right != q->right ? p->right - q->right : p->ay < q->ay ? -1 : p->ay > q->ay; }

static void side_rows(Label *l, int n)                              /* down one side, as near to their buttons' height as they fit */
{
    float sum = 0, gap, y;
    int i, pass;
    for (i = 0; i < n; i++) sum += l[i].h;
    gap = n > 1 ? minf(7.5f, (BOTTOM - TOP - sum) / (float)(n - 1)) : 0;
    for (i = 0; i < n; i++) l[i].y = l[i].ay - 6;
    for (pass = 0; pass < 16; pass++) {
        for (i = 1; i < n; i++) { float o = l[i - 1].y + l[i - 1].h + gap - l[i].y; if (o > 0) { l[i - 1].y -= o / 2; l[i].y += o / 2; } }
        if (n && l[0].y < TOP) l[0].y = TOP;
        if (n && l[n - 1].y + l[n - 1].h > BOTTOM) l[n - 1].y = BOTTOM - l[n - 1].h;
    }
    for (i = 0, y = TOP; i < n; i++) { l[i].y = maxf(l[i].y, y); y = l[i].y + l[i].h + gap; }
}

static void arrow(Cv *c, float x, float y, float dx, float dy, float len, float k)       /* from x, y; k: its size */
{
    float a = 4.3f * k, h = 9.0f * k, l = 11.5f * k, p[7][2];
    const float q[7][2] = { { 0, -a }, { len - l, -a }, { len - l, -h }, { len, 0 }, { len - l, h }, { len - l, a }, { 0, a } };
    int i;
    for (i = 0; i < 7; i++) { p[i][0] = x + q[i][0] * dx - q[i][1] * dy; p[i][1] = y + q[i][0] * dy + q[i][1] * dx; }
    poly(c, p, 7, INK, 1);
}
static void curved(Cv *c, float x, float y, float dx, float len)    /* turning: up and over to the side */
{
    float p[30][2];
    int i, n = 0;
    for (i = 0; i <= 10; i++) { float t = (float)i / 10 * 1.5708f; p[n][0] = x + dx * (len - 13) * (1 - cosf(t)); p[n][1] = y + 17 - 21 * sinf(t); n++; }
    p[n][0] = x + dx * (len - 13); p[n][1] = y - 13; n++; p[n][0] = x + dx * len; p[n][1] = y; n++; p[n][0] = x + dx * (len - 13); p[n][1] = y + 13; n++;
    for (i = 10; i >= 0; i--) { float t = (float)i / 10 * 1.5708f; p[n][0] = x + dx * (8.5f + (len - 21.5f) * (1 - cosf(t))); p[n][1] = y + 17 - 13 * sinf(t); n++; }
    poly(c, p, n, INK, 1);
}

/* The line from a label to its button: level, then slanting, as the game's. */
static void leader_path(float lx, float ly, float ax, float ay, float ar, float p[3][2])
{
    float side = ax > lx ? 1.0f : -1.0f, run = fabsf(ay - ly) * 1.25f, ex = ax - side * maxf(run, ar + 4), d;
    if ((ex - lx) * side < 7) ex = lx + side * 7;
    d = maxf(hypotf(ax - ex, ay - ly), 0.01f);
    p[0][0] = lx; p[0][1] = ly; p[1][0] = ex; p[1][1] = ly;
    p[2][0] = ax - (ax - ex) / d * (ar + 0.8f); p[2][1] = ay - (ay - ly) / d * (ar + 0.8f);
}
static int cross(const float *a, const float *b, const float *c, const float *d)
{
    #define SIDE(p, q, r) (((q)[0] - (p)[0]) * ((r)[1] - (p)[1]) - ((q)[1] - (p)[1]) * ((r)[0] - (p)[0]))
    return (SIDE(a, b, c) > 0) != (SIDE(a, b, d) > 0) && (SIDE(c, d, a) > 0) != (SIDE(c, d, b) > 0);
}
static float near_(const float *a, const float *b, float x, float y)
{
    float vx = b[0] - a[0], vy = b[1] - a[1], l = vx * vx + vy * vy, t = l > 0 ? clamp01(((x - a[0]) * vx + (y - a[1]) * vy) / l) : 0;
    return hypotf(x - a[0] - vx * t, y - a[1] - vy * t);
}
static float line_y(const Label *l) { return l->y + minf(l->h, 13) / 2; }
static float tangle(const Label *l, int n, float edge)              /* lines that cross, or run over another button */
{
    float p[PB_COUNT + 1][3][2], cost = 0;
    int i, j, s, t;
    for (i = 0; i < n; i++) { leader_path(edge, line_y(&l[i]), l[i].ax, l[i].ay, l[i].ar, p[i]); cost += fabsf(line_y(&l[i]) - l[i].ay) * 0.02f; }
    for (i = 0; i < n; i++) for (j = 0; j < n; j++) if (i != j) for (s = 0; s < 2; s++) {
        float d = near_(p[i][s], p[i][s + 1], l[j].ax, l[j].ay);
        if (d < l[j].ar + 1) cost += 3 + (l[j].ar + 1 - d) * 1.5f;
        if (i < j) for (t = 0; t < 2; t++) if (cross(p[i][s], p[i][s + 1], p[j][t], p[j][t + 1])) cost += 20;
    }
    return cost;
}
static void best_order(Label *l, int n, float edge)                 /* of every order of the labels the one with the least of that */
{
    Label now[8], best[8];
    float least = 1e9f;
    int c[8] = { 0 }, i = 0;
    if (n < 1 || n > 7) { side_rows(l, n); return; }
    memcpy(now, l, sizeof *l * (size_t)n);
    for (;;) {
        Label t[8];
        float k;
        memcpy(t, now, sizeof *l * (size_t)n); side_rows(t, n); k = tangle(t, n, edge);
        if (k < least) { least = k; memcpy(best, t, sizeof *l * (size_t)n); }
        while (i < n && c[i] >= i) c[i++] = 0;                      /* Heap's permutations */
        if (i >= n) break;
        { int j = i & 1 ? c[i] : 0; Label x = now[j]; now[j] = now[i]; now[i] = x; }
        c[i]++; i = 0;
    }
    memcpy(l, best, sizeof *l * (size_t)n);
}
static void leader(Cv *c, float lx, float ly, float ax, float ay, float ar)
{
    float p[3][2];
    leader_path(lx, ly, ax, ay, ar, p);
    line(c, p, 3, 1.7f, RGB_(12, 12, 6), 1);
}

static void buttons_screen(Cv *c, const PromptLook *k, const Word *w, Label *l, int n)
{
    static const char *const PART[PB_COUNT] = { "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "L3", "R3", "BACK", "START", "" };
    float wl = 0, wr = 0, x0, y0, x1, y1;
    int i, nl = 0, keys = k->style == PROMPT_KEYS;
    Pad p;
    for (i = 0; i < n; i++) {
        group(w, &l[i], &x0, &y0, &x1, &y1); l[i].w = x1 - x0; l[i].h = y1 - y0;
        l[i].btn = l[i].what;
    }
    if (keys) {                                                     /* the words, their keys beside them, and a keyboard in the middle */
        float yl = TOP + 2, yr = TOP + 2, capl, capr, room;
        float sum[2] = { 0, 0 }, gap[2];
        int pass, cnt[2] = { 0, 0 };
        for (i = 0; i < n; i++) { l[i].right = l[i].what <= PB_RB; cnt[l[i].right]++; sum[l[i].right] += maxf(16.4f, l[i].h); if (l[i].right) wr = maxf(wr, l[i].w); else wl = maxf(wl, l[i].w); }
        for (i = 0; i < 2; i++) gap[i] = cnt[i] > 1 ? minf(16, (BOTTOM - TOP - 6 - sum[i]) / (float)(cnt[i] - 1)) : 0;
        capl = LEFT + wl + 9; capr = RIGHT - wr - 9;
        for (i = 0; i < n; i++) {                                   /* in the order they came */
            float r = 8.2f, x, y;
            int j, m = 0, vk[4], right = l[i].right;
            if (l[i].btn == PB_DPAD) for (j = 0; j < 4; j++) { if (k->key[PK_UP + j][0]) vk[m++] = k->key[PK_UP + j][0]; }
            else for (j = 0; j < 3; j++) if (k->key[l[i].btn][j]) vk[m++] = k->key[l[i].btn][j];
            if (m > 2 && l[i].btn != PB_DPAD) m = 2;
            if (right) { y = yr; yr += maxf(r * 2, l[i].h) + gap[1]; } else { y = yl; yl += maxf(r * 2, l[i].h) + gap[0]; }
            words(c, w, &l[i], right ? RIGHT - wr : LEFT, y + maxf(0, (r * 2 - l[i].h) / 2));
            x = right ? capr : LEFT + l[i].w + 9;
            for (j = 0; j < m; j++) {
                float hw = cap_hw(vk[j], r, 30, 0);
                x += right ? -hw : hw; keycap(c, x, y + r, r, hw, vk[j], 0); x += right ? -hw - 3 : hw + 3;
            }
        }
        for (pass = 0, capl = LEFT, capr = RIGHT; pass < n; pass++) {       /* what is left between them */
            int j, m = 0; float cw = 0;
            i = pass;
            if (l[i].btn == PB_DPAD) { cw = 4 * 19.5f; }
            else for (j = 0; j < 3 && m < 2; j++) if (k->key[l[i].btn][j]) { cw += cap_hw(k->key[l[i].btn][j], 8.2f, 30, 0) * 2 + 3; m++; }
            if (l[i].right) capr = minf(capr, RIGHT - wr - 9 - cw); else capl = maxf(capl, LEFT + l[i].w + 9 + cw);
        }
        room = capr - capl - 16;
        if (room > 70) {
            float half = minf(room / 2, 100), mh = half * 0.26f;
            p.art = ART_KEYS; p.half = half; p.cx = (capl + capr) / 2; p.cy = (TOP + BOTTOM) / 2 - mh * 0.9f;
            pad_draw(c, &p, k);
            mouse(c, p.cx, p.cy + half * 0.40f + mh + 5, mh, k->mouse ? 1 : 0, RGB_(146, 149, 94), RGB_(190, 193, 136), RGB_(232, 236, 186));
        }
        return;
    }
    p = pad_for(k->style, 1000);
    for (i = 0; i < n; i++) {
        int b = l[i].btn < PB_BUTTONS ? k->play[l[i].btn] : PB_DPAD;
        l[i].btn = b;
        l[i].right = b == PB_A || b == PB_B || b == PB_X || b == PB_Y || b == PB_RB || b == PB_RT || b == PB_R3 || b == PB_START;
        if (l[i].right) wr = maxf(wr, l[i].w); else { wl = maxf(wl, l[i].w); nl++; }
    }
    {
        float room = RIGHT - LEFT - wl - wr - 44;
        if (p.half * 2 > room) p = pad_for(k->style, room);
        p.cx = (LEFT + wl + RIGHT - wr) / 2;
    }
    for (i = 0; i < n; i++) {
        if (l[i].btn != PB_DPAD) part(&p, PART[l[i].btn], &l[i].ax, &l[i].ay, &l[i].ar);
        else { part(&p, "LEFT", &l[i].ax, &l[i].ay, &l[i].ar); part(&p, "DOWN", &x1, &l[i].ay, &y1); l[i].ar = 1; l[i].ax += 1; l[i].ay -= y1 * 0.4f; }
        if (l[i].btn == PB_LT || l[i].btn == PB_RT || l[i].btn == PB_LB || l[i].btn == PB_RB) l[i].ar = 1.5f;
        if (l[i].btn == PB_X) l[i].ay -= 0.5f;
    }
    pad_draw(c, &p, k);
    qsort(l, (size_t)n, sizeof *l, by_place);
    best_order(l, nl, LEFT + wl); best_order(l + nl, n - nl, RIGHT - wr);
    for (i = 0; i < n; i++) {
        float first = minf(l[i].h, 13) / 2;
        float lx = l[i].right ? RIGHT - wr : LEFT + wl - l[i].w;
        words(c, w, &l[i], lx, l[i].y);
        leader(c, l[i].right ? lx - 5 : lx + l[i].w + 5, l[i].y + first, l[i].ax, l[i].ay, l[i].ar);
    }
}

static void cluster(Cv *c, float x, float y, const PromptLook *k, int first)       /* the four keys of a stick, as they lie */
{
    static const int8_t AT_[4][2] = { { 0, -1 }, { 0, 1 }, { -1, 1 }, { 1, 1 } };
    int i;
    for (i = 0; i < 4; i++) { int vk = k->key[first + i][0]; keycap(c, x + AT_[i][0] * 24.0f, y + AT_[i][1] * 11.5f, 10.5f, cap_hw(vk, 10.5f, 11.3f, 1), vk, 1); }
}
static void sticks_screen(Cv *c, const PromptLook *k, const Word *w, const Label *l, int n, int kind)
{
    /* who looks: bit 0 up and down by the left stick, 1 sideways by the left, 2 and 3 by the right */
    static const uint8_t LOOKS[5] = { 0, 4 | 8, 1 | 2, 2 | 4, 1 | 8 };
    const Label *g[50] = { 0 };
    float sx[2], sy[2], r, x0, y0, x1, y1, up[2] = { 0 }, dn[2] = { 0 }, ux[2], dx_[2], foot[2], hl, yb = BOTTOM;
    int i, s, keys = k->style == PROMPT_KEYS, looks = LOOKS[kind];
    Pad p;
    for (i = 0; i < n; i++) if (l[i].what < 50) g[l[i].what] = &l[i];
    if (!keys) {
        p = pad_for(k->style, 1000); p.cx = (LEFT + RIGHT) / 2 - 2;
        pad_draw(c, &p, k);
        if (!part(&p, "L3", &sx[0], &sy[0], &r) || !part(&p, "R3", &sx[1], &sy[1], &r)) return;
    } else { sx[0] = 245; sx[1] = 355; sy[0] = sy[1] = (TOP + BOTTOM) / 2 - 12; }
    for (s = 0; s < 2; s++) {                                       /* where the lists at the foot begin */
        y0 = 1e9f; y1 = -1e9f;
        for (i = 0; i < n; i++) if (l[i].what / 10 == 3 + s) { float a, b, c_, d; group(w, &l[i], &a, &b, &c_, &d); y0 = minf(y0, b); y1 = maxf(y1, d); }
        foot[s] = keys ? BOTTOM - 60 : BOTTOM - 16 - maxf(0, y1 - y0);
    }
    for (s = 0; s < 2; s++) {
        if (g[20 + 3 * s]) { group(w, g[20 + 3 * s], &x0, &y0, &x1, &y1); up[s] = x1 - x0; }
        if (g[21 + 3 * s]) { group(w, g[21 + 3 * s], &x0, &y0, &x1, &y1); dn[s] = x1 - x0; yb = minf(yb, BOTTOM + 1 - (y1 - y0)); }
        ux[s] = dx_[s] = sx[s];
    }
    {   /* the two words of a line apart from each other */
        float o = (up[0] + up[1]) / 2 + 12 - (ux[1] - ux[0]);
        if (o > 0) { ux[0] -= o / 2; ux[1] += o / 2; }
        o = (dn[0] + dn[1]) / 2 + 12 - (dx_[1] - dx_[0]);
        if (o > 0) { dx_[0] -= o / 2; dx_[1] += o / 2; }
    }
    hl = minf(50, (sx[1] - sx[0]) / 2 - 3);
    for (s = 0; s < 2; s++) {
        float t = TOP + 15, b = yb - 3, sg, inner = hl, outer = maxf(hl, 46);
        int lookv = looks >> (s * 2) & 1, lookh = looks >> (s * 2 + 1) & 1;
        const int lie = keys && !(k->mouse && s == 1);              /* keys: the words close to them */
        if (g[20 + 3 * s]) words(c, w, g[20 + 3 * s], ux[s] - up[s] / 2, lie ? sy[s] - 42 : TOP - 1);
        if (g[21 + 3 * s]) words(c, w, g[21 + 3 * s], dx_[s] - dn[s] / 2, lie ? sy[s] + 27 : yb);
        if (keys && !(k->mouse && s == 1)) cluster(c, sx[s], sy[s], k, s ? PK_RUP : PK_LUP);
        else if (keys) mouse(c, sx[s], sy[s], 24, 0, RGB_(236, 238, 230), RGB_(44, 46, 42), 0);
        if (!keys || (k->mouse && s == 1)) {
            float q = keys ? 27 : lookv ? 0 : 9, e = keys ? 20 : 10;
            if (lookv && !keys) { arrow(c, sx[s], sy[s], 0, -1, sy[s] - t, 1); arrow(c, sx[s], sy[s], 0, 1, b - sy[s], 1); }
            else { arrow(c, sx[s], sy[s] - q, 0, -1, minf(34, sy[s] - q - t), 1); arrow(c, sx[s], sy[s] + q, 0, 1, minf(34, b - sy[s] - q), 1); }
            if (keys) { inner = 48; outer = 48; }
            for (sg = -1; sg <= 1; sg += 2) {
                float len = (sg < 0) == (s == 0) ? outer : inner;
                if (lookh && !keys) curved(c, sx[s] + sg * (lookv ? 7.0f : 7.0f), sy[s], sg, len - 7); else arrow(c, sx[s] + sg * e, sy[s], sg, 0, len - e, 1);
            }
        }
        if (g[22 + 3 * s]) {                                        /* sideways: beside the outer arrow */
            float y, lx, tip = keys ? 52 : outer + 6;
            group(w, g[22 + 3 * s], &x0, &y0, &x1, &y1);
            y = minf(sy[s] - 6, foot[s] - 5 - (y1 - y0)); lx = s ? maxf(sx[1] + tip, 0) : sx[0] - tip - (x1 - x0);
            if (!keys) { float edge = s ? p.cx + p.half * 1.03f + 4 : p.cx - p.half * 1.03f - 4 - (x1 - x0); if (s ? edge > lx : edge < lx) lx = edge; }
            if (keys && s && lx + x1 - x0 > RIGHT + 2) y = sy[s] + 11;  /* too long: under the arrow */
            if (keys && !s && lx < LEFT - 2) y = sy[s] - 19;            /* ... or beside the upper key */
            lx = minf(maxf(lx, LEFT - 2), RIGHT + 2 - (x1 - x0));
            words(c, w, g[22 + 3 * s], lx, y);
        }
    }
    for (s = 0; s < 2; s++) {                                       /* the lists: what a stick does pressed in */
        int base = s ? 40 : 30;
        if (!keys) {
            float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f, ox, oy;
            for (i = 0; i < n; i++) if (l[i].what / 10 == base / 10) { group(w, &l[i], &x0, &y0, &x1, &y1); bx0 = minf(bx0, x0); by0 = minf(by0, y0); bx1 = maxf(bx1, x1); by1 = maxf(by1, y1); }
            if (bx1 < 0) continue;
            ox = s ? RIGHT - (bx1 - bx0) : LEFT; oy = BOTTOM - 16 - (by1 - by0);
            for (i = 0; i < n; i++) if (l[i].what / 10 == base / 10) { group(w, &l[i], &x0, &y0, &x1, &y1); words(c, w, &l[i], ox + x0 - bx0, oy + y0 - by0); }
        } else {
            float y = BOTTOM - (g[base + 2] ? 58 : 36), wid = 0, x, cw = 0;
            int b = s ? PB_R3 : PB_L3, j, m = 0, vk[2];
            for (j = 0; j < 3 && m < 2; j++) if (k->key[b][j]) { vk[m] = k->key[b][j]; cw += cap_hw(vk[m], 8.5f, 30, 0) * 2 + 3; m++; }
            for (i = 1; i < 3; i++) if (g[base + i]) { group(w, g[base + i], &x0, &y0, &x1, &y1); wid = maxf(wid, x1 - x0); }
            x = s ? RIGHT - wid - cw - 6 : LEFT;
            for (j = 0; j < m; j++) { float hw = cap_hw(vk[j], 8.5f, 30, 0); keycap(c, x + hw, y + (g[base + 2] ? 19 : 8.5f), 8.5f, hw, vk[j], 0); x += hw * 2 + 3; }
            for (i = 1; i < 3; i++) if (g[base + i]) { group(w, g[base + i], &x0, &y0, &x1, &y1); words(c, w, g[base + i], x + 5, y + (float)(i - 1) * 21 + 2); }
        }
    }
}

static int diagram(int at, const PromptLook *k, const uint32_t *src, PromptImage *out)
{
    enum { MAXW = 24, X0 = 90, X1 = 948, Y0 = 181, Y1 = 379 };
    const int kind = PT_DIAGRAM[at].kind, n = PT_DIAGRAM[at].n;
    const PtLabel *t = PT_LABEL + PT_DIAGRAM[at].first;
    Word w[MAXW];
    Label l[MAXW];
    Cv c;
    uint32_t *im = malloc(1024 * 512 * 4);
    uint8_t *m = calloc((X1 - X0) * (Y1 - Y0), 1), *m2 = calloc((X1 - X0) * (Y1 - Y0), 1);
    int i, x, y, nl = 0, dx = 0, best = -1, ok = 0;
    memset(w, 0, sizeof w); memset(l, 0, sizeof l);
    if (!im || !m || !m2 || n > MAXW) goto done;
    memcpy(im, src, 1024 * 512 * 4);
    for (i = -35; i <= 0; i += 35) {                                   /* where the old one is: dark inside its outline, light just outside */
        int sc = 0;
        for (x = 0; x < N(PT_DUKE); x++) {
            int px = PT_DUKE[x][0] + i, py = PT_DUKE[x][1], in = px + (PT_DUKE[x][0] < 506 ? 5 : -5), ou = px + (PT_DUKE[x][0] < 506 ? -5 : 5);
            if (py > 372 || py < 190) continue;
            sc += lum(src[py * 1024 + ou]) > 175; sc += lum(src[py * 1024 + in]) < 170;
        }
        if (sc > best) { best = sc; dx = i; }
    }
    for (i = 0; i < n; i++) {
        int keys = k->style == PROMPT_KEYS, x0 = t[i].x0 - 1, y1 = t[i].y1 + 1;
        if (keys && t[i].what >= 30) { if (t[i].what % 10 == 0 || t[i].words + 2 >= t[i].x1) continue; x0 = t[i].words - 1; }
        if (!keys && t[i].what >= 30 && t[i].what % 10 == 0) y1 += 3;       /* the line under it */
        lift(&w[i], src, x0, t[i].y0 - 1, t[i].x1 + 2, y1);
        w[i].what = t[i].what;
        if (nl && l[nl - 1].what == t[i].what) l[nl - 1].n = i + 1 - l[nl - 1].first;
        else { l[nl].what = t[i].what; l[nl].first = i; l[nl].n = 1; nl++; }
    }
    for (y = Y0; y < Y1; y++) for (x = X0; x < X1; x++) {
        int l_ = lum(src[y * 1024 + x]);
        m[(y - Y0) * (X1 - X0) + x - X0] = (uint8_t)((l_ < 158 && y < 376) || in_duke((float)x, (float)y, dx, kind == 9 ? -13 : 0));
    }
    for (y = 0; y < Y1 - Y0; y++) for (x = 4; x < X1 - X0 - 4; x++)            /* and the soft edge round all that */
        if (m[y * (X1 - X0) + x]) memset(&m2[y * (X1 - X0) + x - 4], 1, 9);
    memcpy(m, m2, (X1 - X0) * (Y1 - Y0));
    for (y = 3; y < Y1 - Y0 - 3; y++) for (i = -3; i <= 3; i++) for (x = 0; x < X1 - X0; x++) m2[y * (X1 - X0) + x] |= m[(y + i) * (X1 - X0) + x];
    heal(im + Y0 * 1024 + X0, 1024, X1 - X0, Y1 - Y0, m2);
    c.px = enlarge(im, 1024, 512, 2); c.w = 2048; c.h = 1024; c.sx = TX * 2; c.sy = TY * 2;
    if (!c.px) goto done;
    if (kind == 9) { if (k->style == PROMPT_KEYS) { Pad p = { ART_KEYS, (LEFT + RIGHT) / 2, (TOP + BOTTOM) / 2, 150 }; pad_draw(&c, &p, k); } else { Pad p = pad_for(k->style, 1000); p.cx = (LEFT + RIGHT) / 2 - 7; pad_draw(&c, &p, k); } }
    else if (!kind) buttons_screen(&c, k, w, l, nl);
    else sticks_screen(&c, k, w, l, nl, kind);
    out->px = c.px; out->w = 2048; out->h = 1024; ok = 1;
done:
    for (i = 0; i < MAXW; i++) free(w[i].a);
    free(im); free(m); free(m2);
    return ok;
}

/* ---- the others ---- */

static int shown(const PromptLook *k, int b) { return k->style == PROMPT_KEYS ? b : k->now[b]; }
/* The Xbox's own buttons, which the newer ones still have as they were. */
static int same(const PromptLook *k, int b) { return (k->style == PROMPT_X360 || k->style == PROMPT_XONE) && shown(k, b) == b && (b <= PB_Y || (b == PB_START && k->style == PROMPT_X360)); }

static void hole(uint8_t *m, int w, int h, float cx, float cy, float rx, float ry)
{
    int x, y;
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) { float u = ((float)x + 0.5f - cx) / rx, v = ((float)y + 0.5f - cy) / ry; if (u * u + v * v < 1) m[y * w + x] = 1; }
}

static int row(const PtRow *t, const PromptLook *k, const uint32_t *src, PromptImage *out)
{
    enum { H = 72 };                                                /* the line; below it is nothing */
    uint32_t *im;
    uint8_t *m;
    Cv c;
    int i, any = 0;
    for (i = 0; i < t->n; i++) any |= !same(k, t->icon[i].what);
    if (!any) return 0;
    im = malloc(1024 * 128 * 4); m = calloc(1024 * H, 1);
    if (!im || !m) { free(im); free(m); return 0; }
    memcpy(im, src, 1024 * 128 * 4);
    for (i = 0; i < t->n; i++) if (!same(k, t->icon[i].what)) hole(m, 1024, H, t->icon[i].x + 1.5f, t->icon[i].y + 1.5f, t->icon[i].what == PB_RB ? 17 : 24, 27);
    heal(im, 1024, 1024, H, m);
    c.px = enlarge(im, 1024, 128, 2); c.w = 2048; c.h = 256; c.sx = 3.2f; c.sy = 2 * 128 / 68.0f;
    free(im); free(m);
    if (!c.px) return 0;
    for (i = 0; i < t->n; i++) if (!same(k, t->icon[i].what)) button(&c, (t->icon[i].x - (t->icon[i].what == PB_RB ? 4 : 0)) / 1.6f, (t->icon[i].y + 0.5f) * 68 / 128, 11.9f, i ? 7 : 15, shown(k, t->icon[i].what), k, 0);
    out->px = c.px; out->w = 2048; out->h = 256;
    return 1;
}

static int font(int at, const PromptLook *k, const uint32_t *src, PromptImage *out)
{
    const int w = PT_FONT[at].w, h = PT_FONT[at].h, z = h > 512 ? 2 : 4;
    const float r = PT_FONT[at].r;
    uint32_t *im;
    Cv c;
    int i, x, y, any = 0;
    for (i = 0; i < 6; i++) any |= !same(k, i);
    if (!any || !(im = malloc((size_t)w * h * 4))) return 0;
    memcpy(im, src, (size_t)w * h * 4);
    for (i = 0; i < 6; i++) if (!same(k, i))
        for (y = (int)(PT_FONT[at].at[i][1] - r - 1.5f); y <= (int)(PT_FONT[at].at[i][1] + r + 2); y++)
            for (x = (int)(PT_FONT[at].at[i][0] - r - 1); x <= (int)(PT_FONT[at].at[i][0] + r + 2); x++) if (x >= 0 && y >= 0 && x < w && y < h) im[y * w + x] = 0;
    c.px = enlarge(im, w, h, z); c.w = w * z; c.h = h * z; c.sx = c.sy = (float)z;
    free(im);
    if (!c.px) return 0;
    for (i = 0; i < 6; i++) if (!same(k, i)) button(&c, PT_FONT[at].at[i][0] + 0.2f, PT_FONT[at].at[i][1], r, 0, shown(k, i), k, 1);
    out->px = c.px; out->w = (unsigned)(w * z); out->h = (unsigned)(h * z);
    return 1;
}

static int title(int at, const PromptLook *k, const uint32_t *src, PromptImage *out)
{
    const int x0 = PT_TITLE[at].x0, x1 = PT_TITLE[at].x1, y0 = (int)PT_TITLE[at].y - 15, H = 30;
    const float wide = (float)(x1 - x0) / TX, r = 9.5f;
    uint32_t *im = malloc(1024 * 512 * 4);
    uint8_t *m = calloc((size_t)(x1 - x0 + 24) * H, 1);
    Cv c;
    int x, y, W = x1 - x0 + 24;
    if (!im || !m) { free(im); free(m); return 0; }
    memcpy(im, src, 1024 * 512 * 4);
    for (y = 2; y < H - 2; y++) for (x = 12; x < W - 12; x++) m[y * W + x] = 1;
    heal(im + y0 * 1024 + x0 - 12, 1024, W, H, m);
    c.px = enlarge(im, 1024, 512, 2); c.w = 2048; c.h = 1024; c.sx = TX * 2; c.sy = TY * 2;
    free(im); free(m);
    if (!c.px) return 0;
    {   /* in the middle of the gap, whatever its width */
        float mid = (float)(x0 + x1) / 2 / TX, hw = r;
        if (k->style == PROMPT_KEYS) hw = cap_hw(k->nowkey[PB_START], r, wide / 2, 0);
        else if (k->style == PROMPT_PS4) hw = wide * 0.46f;
        button(&c, mid + hw - r, PT_TITLE[at].y / TY, r, (hw - r) * 2, shown(k, PB_START), k, 0);
    }
    out->px = c.px; out->w = 2048; out->h = 1024;
    return 1;
}

int cs_prompt_art_make(int id, const PromptLook *k, const uint32_t *src, PromptImage *out)
{
    int at = id & 0xFF;
    memset(out, 0, sizeof *out);
    if (k->style == PROMPT_XBOX) {                                  /* the game's own, unless they do something else now */
        int i, moved = 0;
        for (i = 0; i < PB_BUTTONS; i++) moved |= k->now[i] != i;
        if (!moved || (id & 0xF00) != ID_FONT) return 0;
    }
    switch (id & 0xF00) {
    case ID_ROW: return row(&PT_ROW[at], k, src, out);
    case ID_DIAGRAM: return diagram(at, k, src, out);
    case ID_FONT: return font(at, k, src, out);
    case ID_TITLE: return title(at, k, src, out);
    case ID_ONE: {
        Cv c = { calloc(128 * 128, 4), 128, 128, 4, 4 };
        if (!c.px) return 0;
        if (same(k, PT_ONE[at].what)) { free(c.px); return 0; }
        button(&c, 15.5f, 15.5f, 13, 0, shown(k, PT_ONE[at].what), k, 1);
        out->px = c.px; out->w = out->h = 128;
        return 1;
    }
    default: return 0;
    }
}
