/* render_null.c - which renderer runs, and what the rest of the game asks of it (src/cs_d3d11.h): Vulkan (src/cs_vk.c), or
 * none with RECOMP_HEADLESS=1, for tests. */
#include <windows.h>
#include <time.h>
#include "cs_d3d11.h"
#include "cs_diag.h"
#include "cs_vk.h"
#include "port.h"
#include "nv2a_backend.h"

static int s_vk;

static volatile unsigned s_frames, s_draws, s_clears;
static double s_t0;

double cs_now_ms(void)
{
    struct timespec t;
    double ms;
    clock_gettime(CLOCK_MONOTONIC, &t);
    ms = (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
    if (s_t0 == 0) s_t0 = ms;
    return ms - s_t0;
}

static void n_clear(const Nv2aSurface *s, const Nv2aRenderState *rs, uint32_t f, uint32_t c, uint32_t z)
{ (void)s; (void)rs; (void)f; (void)c; (void)z; s_clears++; }
static void n_draw(const Nv2aSurface *s, const Nv2aBatch *b) { (void)s; (void)b; s_draws++; }
static int n_program(const Nv2aSurface *s, const Nv2aBatch *b, const Nv2aProgramDraw *p)
{ (void)s; (void)b; (void)p; s_draws++; return 1; }
static void n_flip(void)
{
    s_frames++;
    if (s_frames == 1 || s_frames % 300 == 0)
        fprintf(stderr, "[NULL] frame %u at %.1f s: %u draws, %u clears\n", s_frames, cs_now_ms() / 1000.0, s_draws, s_clears);
    cs_diag_frame();
}
static const Nv2aBackend k_null = { n_clear, n_draw, n_flip };

void cs_d3d11_init(void)
{
    const char *h = getenv("RECOMP_HEADLESS");
    static int done;
    if (done++) return;                         /* the first start's page needed it already */
    cs_now_ms();
    if (!(h && *h && *h != '0')) {
        if ((s_vk = cs_vk_init()) != 0) return;
        port_fatal("The game needs a graphics card with a Vulkan driver.");
        fflush(NULL); _exit(1);
    }
    nv2a_backend_register(&k_null);
    nv2a_backend_register_program(n_program);
}
unsigned cs_d3d11_frames(void) { return s_vk ? cs_vk_frames() : s_frames; }
int  cs_d3d11_rate_max(void) { return s_vk ? cs_vk_rate_max() : 60; }
int  cs_d3d11_pace_hz(void) { return s_vk ? cs_vk_pace_hz() : 60; }
void cs_d3d11_settings_changed(void) { if (s_vk) cs_vk_settings_changed(); }
