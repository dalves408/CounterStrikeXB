/* cs_render.c - which renderer runs on Windows, and what the rest of the game asks of it (cs_d3d11.h): Vulkan (cs_vk.c) or
 * Direct3D 11 (cs_d3d11.c), by the player's setting. Where Vulkan is chosen but cannot start, Direct3D 11 takes over; so it
 * does after two starts in a row in which Vulkan never got pictures to the window (a driver that crashes or hangs leaves
 * vulkan.starting behind), until the player saves the settings again.
 * RECOMP_CS_RENDERER=vulkan / d3d11: this run only. RECOMP_CS_D3D11=0 (the toolkit's CPU rasteriser) as before. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cs_d3d11.h"
#include "cs_dx11.h"
#include "cs_vk.h"
#include "cs_settings.h"
#include "cs_render.h"

static int s_vk, s_told;

static int failed_starts(void)
{
    char p[MAX_PATH];
    int n = 0;
    FILE *f;
    if (!cs_settings_path(CS_RENDER_MARK, p, sizeof p, 0) || !(f = fopen(p, "r"))) return 0;
    if (fscanf(f, "%d", &n) != 1) n = 1;
    fclose(f);
    return n;
}
static void mark_start(int n)
{
    char p[MAX_PATH];
    FILE *f;
    if (!cs_settings_path(CS_RENDER_MARK, p, sizeof p, 1)) return;
    if (!n) { DeleteFileA(p); return; }
    if ((f = fopen(p, "w")) != NULL) { fprintf(f, "%d\n", n); fclose(f); }
}

#ifdef CS_TEST_BOT
/* RECOMP_CS_COMPARE=<every n pictures>,<dir>: Direct3D 11 draws every command along with Vulkan, and the two finished
 * pictures are compared. One "[CMP]" line each; where they differ in more than one pixel of 200 both are written to
 * <dir> (at most 12 pairs). A pixel differs when no pixel of the other picture next to it is within 6 in each colour. */
extern void xbox_FramebufferSetPresenter(void (*fn)(uint32_t, uint32_t));
static const Nv2aBackend *s_cb[2];
static Nv2aProgramDrawFn s_cp[2];
static void (*s_cpresent)(uint32_t, uint32_t);
static unsigned s_cevery = 60, s_cn, s_cprog[3], s_csaved;
static char s_cdir[MAX_PATH];
static void c_clear(const Nv2aSurface *s, const Nv2aRenderState *r, uint32_t f, uint32_t c, uint32_t z) { s_cb[0]->clear(s, r, f, c, z); s_cb[1]->clear(s, r, f, c, z); }
static int s_cskip;
static void c_draw(const Nv2aSurface *s, const Nv2aBatch *b)
{
    if (s_cskip != 1) s_cb[0]->draw(s, b);
    if (s_cskip != 2) s_cb[1]->draw(s, b);
    s_cskip = 0;
}
static void c_flip(void) { s_cb[0]->flip(); s_cb[1]->flip(); }
static int c_program(const Nv2aSurface *s, const Nv2aBatch *b, const Nv2aProgramDraw *p)
{
    int v = s_cp[0](s, b, p), d = s_cp[1](s, b, p);
    s_cprog[v && d ? 0 : v || d ? 1 : 2]++;
    s_cskip = v == d ? 0 : v ? 1 : 2;               /* one has drawn it: the executor's own transform is for the other */
    return v && d;
}
static void c_bmp(const char *name, const uint32_t *px, unsigned w, unsigned h)
{
    char p[MAX_PATH + 40];
    uint8_t hd[54] = { 'B', 'M' };
    uint32_t sz = 54 + w * h * 4;
    int32_t nh = -(int32_t)h;
    FILE *f;
    snprintf(p, sizeof p, "%s/cmp%02u_%s.bmp", s_cdir, s_csaved, name);
    if (!(f = fopen(p, "wb"))) return;
    memcpy(hd + 2, &sz, 4); hd[10] = 54; hd[14] = 40; memcpy(hd + 18, &w, 4); memcpy(hd + 22, &nh, 4); hd[26] = 1; hd[28] = 32;
    fwrite(hd, 1, 54, f); fwrite(px, 4, (size_t)w * h, f); fclose(f);
}
static int c_near(uint32_t a, uint32_t b)
{
    int r = (int)(a >> 16 & 255) - (int)(b >> 16 & 255), g = (int)(a >> 8 & 255) - (int)(b >> 8 & 255), l = (int)(a & 255) - (int)(b & 255);
    return r <= 6 && r >= -6 && g <= 6 && g >= -6 && l <= 6 && l >= -6;
}
static void c_present(uint32_t fb, uint32_t pitch)
{
    if (++s_cn % s_cevery == 0) {
        unsigned w = 0, h = 0, w2 = 0, h2 = 0, x, y, bad = 0, x0 = ~0u, y0 = ~0u, x1 = 0, y1 = 0;
        uint64_t la = 0, lb = 0;      /* the mean brightness of each: two black pictures are also equal */
        uint32_t *a = cs_vk_grab(fb, &w, &h), *b = cs_dx11_grab(fb, &w2, &h2);
        if (a && b && w == w2 && h == h2) {
            for (y = 1; y + 1 < h; y++) for (x = 1; x + 1 < w; x++) {
                uint32_t c = a[y * w + x], e = b[y * w + x];
                la += (c >> 16 & 255) + (c >> 8 & 255) + (c & 255); lb += (e >> 16 & 255) + (e >> 8 & 255) + (e & 255);
                int i, j, ok = c_near(c, b[y * w + x]);
                for (i = -1; i <= 1 && !ok; i++) for (j = -1; j <= 1 && !ok; j++) ok = c_near(c, b[(y + i) * w + x + j]);
                if (!ok) { bad++; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
            }
            fprintf(stderr, "[CMP] picture %u: %.2f%% differ (%u,%u-%u,%u of %ux%u); light %.1f %.1f; programs both %u, one %u, none %u\n", s_cn, bad * 100.0 / ((double)w * h),
                    bad ? x0 : 0, bad ? y0 : 0, x1, y1, w, h, la / (3.0 * w * h), lb / (3.0 * w * h), s_cprog[0], s_cprog[1], s_cprog[2]);
            if (bad * 200.0 > (double)w * h && s_csaved < 12) { c_bmp("vk", a, w, h); c_bmp("dx", b, w, h); s_csaved++; }
        } else fprintf(stderr, "[CMP] picture %u: %s %ux%u, %s %ux%u\n", s_cn, a ? "vk" : "no vk", w, h, b ? "dx" : "no dx", w2, h2);
        free(a); free(b);
    }
    s_cpresent(fb, pitch);
}
static void compare_start(void)
{
    static const Nv2aBackend be = { c_clear, c_draw, c_flip };
    const char *e = getenv("RECOMP_CS_COMPARE"), *c;
    if (!e || !*e) return;
    if (atoi(e) > 0) s_cevery = (unsigned)atoi(e);
    snprintf(s_cdir, sizeof s_cdir, "%s", (c = strchr(e, ',')) ? c + 1 : ".");
    s_cb[0] = cs_vk_twin(&s_cp[0], &s_cpresent);
    s_cb[1] = cs_dx11_twin(&s_cp[1]);
    xbox_FramebufferSetPresenter(c_present);
    nv2a_backend_register(&be);
    nv2a_backend_register_program(c_program);
    fprintf(stderr, "[CMP] comparing Vulkan with Direct3D 11 every %u pictures\n", s_cevery);
}
#else
#define compare_start() ((void)0)
#endif

void cs_d3d11_init(void)
{
    const char *e = getenv("RECOMP_CS_RENDERER"), *cpu = getenv("RECOMP_CS_D3D11");
    int want = g_cs_settings.renderer == CS_RENDER_VULKAN, bad = 0;
    if (e && *e) want = _stricmp(e, "vulkan") == 0;
    else if (want) bad = failed_starts();
    cs_now_ms();
    if (cpu && *cpu == '0') want = 0;
    if (want && bad >= 2) {
        fprintf(stderr, "[CS-GFX] Vulkan did not get going the last %d times: Direct3D 11 (save the settings to try again)\n", bad);
        want = 0;
    }
    if (want) {
        if (!(e && *e)) mark_start(bad + 1);
        if ((s_vk = cs_vk_init()) != 0) { fprintf(stderr, "[CS-GFX] Vulkan\n"); compare_start(); return; }
        mark_start(0);                              /* it said no, it did not crash: ask again next time */
        fprintf(stderr, "[CS-GFX] no usable Vulkan here: Direct3D 11\n");
    } else fprintf(stderr, "[CS-GFX] Direct3D 11\n");
    cs_dx11_init();
}
void cs_render_shown(void) { if (!s_told) { s_told = 1; mark_start(0); } }
const char *cs_render_name(void) { return s_vk ? "Vulkan" : "Direct3D 11"; }
int cs_d3d11_rate_max(void) { return s_vk ? cs_vk_rate_max() : cs_dx11_rate_max(); }
int cs_d3d11_pace_hz(void) { return s_vk ? cs_vk_pace_hz() : cs_dx11_pace_hz(); }
unsigned cs_d3d11_frames(void) { return s_vk ? cs_vk_frames() : cs_dx11_frames(); }
void cs_d3d11_settings_changed(void) { if (s_vk) cs_vk_settings_changed(); else cs_dx11_settings_changed(); }
