/* window.c - the game's window on Linux and Android (SDL3), on the process's main thread: events, the menus' own loop, and
 * what the renderer asks of a window (src/vk/vk_host.h). The game runs on a thread of its own, and its graphics thread
 * draws and shows the pictures, so neither holds the other up. From the MvC2 port's window.c.
 * F11 or Alt+Enter: full screen. Tests: CS_WINDOW=<w>x<h>, CS_FULLSCREEN=0|1, CS_KEYS (script_keys). */
#include <windows.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <pthread.h>
#include <stdatomic.h>
#include "video/video_player.h"
#include "video/pvideo_scanout.h"
#include "nv2a_mmio_hook.h"
#include "keyboard_sdl.h"
#include "port.h"
#include "cs_settings.h"
#include "vk/vk_host.h"
#include "touch.h"
#include "cs_overlay.h"
#include "cs_launch.h"

extern ptrdiff_t xbox_GetMemoryOffset(void);
extern HWND xbox_fb_window(void);
extern void port_mouse_motion(float dx, float dy);
extern int  port_mouse_wanted(void);

static SDL_Window *s_win;
static char s_title[128] = "Counter-Strike";
static int (*s_guest)(void);
static Uint32 s_ev_wake, s_ev_done;
static atomic_int s_wake, s_loop, s_w, s_h, s_full, s_full_req = -1, s_req_w, s_req_h, s_flash, s_title_new, s_hz;
static atomic_uint s_epoch;
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static char s_req_title[128];
static xbox_FramebufferPresenterFn s_presenter;
static xbox_FramebufferKeyFilterFn s_filter;

int  port_window_is_full(void) { return s_full; }
/* Does the player have this window in front? 1 until it has been once: with no window manager nothing ever is. Android
 * sends a controller only to the program in front. */
static atomic_int s_front;                          /* 0 not yet, 1 in front, -1 was */
int  port_window_in_front(void)
{
#ifdef __ANDROID__
    return 1;
#else
    return s_front >= 0;
#endif
}
int  port_window_hz(void) { return s_hz; }
void port_window_fullscreen(int on);
void port_window_request(int w, int h, const char *title);

/* ---- the toolkit's window (video/video_player.h) ---- */
int (*xbox_fb_key_hook)(unsigned vk, long lparam, int down);
static int key_hook(unsigned vk, long l, int down)
{
    return s_filter ? s_filter(xbox_fb_window(), down ? (l & 1L << 29 ? WM_SYSKEYDOWN : WM_KEYDOWN) : WM_KEYUP, vk, l) : 0;
}
void xbox_FramebufferWindowStart(void) {}
void xbox_FramebufferWindowSet(uint32_t va, uint32_t pitch) { (void)va; (void)pitch; }
void xbox_FramebufferWindowSetAA(uint32_t sy) { (void)sy; }
void xbox_FramebufferWindowPresent(uint32_t va, uint32_t pitch) { if (s_presenter) s_presenter(va, pitch); }
void xbox_FramebufferWindowFrameStats(uint32_t d) { (void)d; }
void xbox_FramebufferSetPresenter(xbox_FramebufferPresenterFn fn) { s_presenter = fn; }
void xbox_FramebufferSetKeyFilter(xbox_FramebufferKeyFilterFn fn) { s_filter = fn; xbox_fb_key_hook = fn ? key_hook : NULL; }
void *xbox_FramebufferWindowHwnd(void) { return s_win ? xbox_fb_window() : NULL; }
void xbox_FramebufferToggleFullscreen(void) { port_window_fullscreen(!s_full); }
int  xbox_FramebufferIsFullscreen(void) { return s_full; }
void xbox_FramebufferWindowSetTitle(const uint16_t *name, int n)
{
    char t[128];
    int i;
    for (i = 0; i < n && i < 127 && name[i]; i++) t[i] = name[i] < 127 ? (char)name[i] : ' ';
    t[i] = 0;
    if (i) port_window_request(0, 0, t);
}

/* The toolkit's older drawing path (nv2a_pgraph_d3d11.c), linked in beside the video overlay's registers; this
 * game draws through nv2a_pb_exec.c. */
void *xbox_GetD3DDevice(void) { return NULL; }

/* The movies: the NV2A's video overlay drawn over a 640x480 picture (the toolkit's video/fb_present.c). A frame stays up
 * until the next one or STOP; its bank is handed back to the game at once, so its pixels are kept here. */
int xbox_FramebufferComposeOverlay(uint32_t *dst)
{
    static uint8_t *kept;
    static size_t kept_n;
    static unsigned kept_bank;
    static uint32_t kept_regs[0x1000 / 4];
    static uint64_t kept_stop;
    uint32_t regs[0x1000 / 4];
    uint64_t stop;
    unsigned bank;
    int shown = 0;
    if (!dst || !nv2a_hook_pvideo_snapshot(regs, &stop)) return 0;
    if (kept_stop != stop || (kept && regs[(NV_PVIDEO_SIZE_IN + kept_bank * 4) / 4] == UINT32_MAX)) { free(kept); kept = NULL; }
    kept_stop = stop;
    for (bank = 0; bank < 2; bank++) {
        uint64_t phys = (uint64_t)regs[(NV_PVIDEO_BASE + bank * 4) / 4] + regs[(NV_PVIDEO_OFFSET + bank * 4) / 4];
        uint64_t n = (uint64_t)(regs[(NV_PVIDEO_FORMAT + bank * 4) / 4] & NV_PVIDEO_FORMAT_PITCH) * (regs[(NV_PVIDEO_SIZE_IN + bank * 4) / 4] >> 16 & 0x7FF);
        uint8_t *c;
        if (!(regs[NV_PVIDEO_BUFFER / 4] & 1u << bank * 4u) || !n || phys + n > 0x04000000u || !(c = (uint8_t *)malloc((size_t)n))) continue;
        memcpy(c, (const uint8_t *)xbox_GetMemoryOffset() + 0x80000000u + (uint32_t)phys, (size_t)n);
        if (!pvideo_scanout(regs, c, (size_t)n, dst, 640, 480, bank)) { free(c); continue; }
        if (!nv2a_hook_pvideo_consume(bank, stop)) { free(c); free(kept); kept = NULL; continue; }
        free(kept);
        kept = c; kept_n = (size_t)n; kept_bank = bank; memcpy(kept_regs, regs, sizeof regs);
        shown = 1;
    }
    return shown || (kept && pvideo_scanout(kept_regs, kept, kept_n, dst, 640, 480, kept_bank));
}

/* ---- what the renderer asks (src/vk/vk_host.h), on its thread ---- */
const char *const *vkr_desktop_instance_exts(uint32_t *n)
{
    Uint32 c = 0;
    const char *const *e = s_win ? SDL_Vulkan_GetInstanceExtensions(&c) : NULL;
    *n = e ? c : 0;
    return e;
}
int vkr_window_surface(void *instance, void *out)
{
    VkSurfaceKHR s = 0;
    if (!s_win) return 0;
    if (!SDL_Vulkan_CreateSurface(s_win, (VkInstance)instance, NULL, &s)) { fprintf(stderr, "[WIN] no surface: %s\n", SDL_GetError()); return 0; }
    memcpy(out, &s, sizeof s);
    return 1;
}
void vkr_window_size(int *w, int *h) { *w = s_w; *h = s_h; }
unsigned vkr_window_epoch(void) { return s_epoch; }
#ifdef __ANDROID__
/* Off the screen there is no surface, and drawing on the old one ends in the driver: the picture under way is finished
 * but not shown (the game may be spinning on it), and the game waits at its next kernel call until the app is back. A match with other players goes on, unseen. */
static atomic_int s_bg;
void port_window_wake(void);
static pthread_mutex_t s_pm = PTHREAD_MUTEX_INITIALIZER;
void port_window_pausing(void)
{
    int i;
    s_bg = 1;
    for (i = 0; i < 100 && pthread_mutex_trylock(&s_pm); i++) usleep(5000);
    if (i < 100) pthread_mutex_unlock(&s_pm);
}
void port_window_fresh(void) { s_epoch++; s_bg = 0; port_window_wake(); }
/* The app starts itself again for every map: that puts this one in the background while its game still has to end, and
 * held here it never did (a black screen for good). */
static atomic_int s_leaving;
void port_window_leaving(void) { s_leaving = 1; }
static void gate(void) { while (s_bg && !s_leaving && !cs_launch_net_match()) usleep(20000); }
int vkr_window_hold(void)
{
    if (s_bg) return 0;
    pthread_mutex_lock(&s_pm);
    if (!s_bg) return 1;
    pthread_mutex_unlock(&s_pm);
    return 0;
}
void vkr_window_release(void) { pthread_mutex_unlock(&s_pm); }
#endif
int vkr_host_layers(VkrLayer *out, int max)
{
    PortLayer p[16];
    int i, n;
    extern volatile int port_first_run_open;
    int t = port_first_run_open || cs_overlay_active() ? 0 : port_touch_layers(out, max, s_w, s_h);      /* under the menus */
    out += t; max -= t;
    port_ui_lock();                              /* until vkr_host_layers_done */
    n = port_ui_layers(p, max < 16 ? max : 16);
    for (i = 0; i < n; i++) {
        out[i].x = p[i].x; out[i].y = p[i].y; out[i].w = (uint32_t)p[i].w; out[i].h = (uint32_t)p[i].h;
        out[i].opaque = p[i].opaque; out[i].id = p[i].id; out[i].version = p[i].version; out[i].px = p[i].px;
    }
    return n + t;
}
void vkr_host_layers_done(void) { port_ui_unlock(); }

/* ---- from any thread ---- */
void port_window_wake(void)
{
    SDL_Event e;
    if (!s_loop || atomic_exchange(&s_wake, 1)) return;
    memset(&e, 0, sizeof e);
    e.type = s_ev_wake;
    if (!SDL_PushEvent(&e)) s_wake = 0;
}
#ifdef __ANDROID__
void port_window_fullscreen(int on) { (void)on; }        /* always */
#else
void port_window_fullscreen(int on) { s_full_req = on != 0; port_window_wake(); }
#endif
void port_window_request(int w, int h, const char *title)
{
    if (title) { pthread_mutex_lock(&s_mx); snprintf(s_req_title, sizeof s_req_title, "%s", title); s_title_new = 1; pthread_mutex_unlock(&s_mx); }
    if (w > 0 && h > 0) { s_req_w = w; s_req_h = h; }
    port_window_wake();
}
void port_window_flash(void) { s_flash = 1; port_window_wake(); }
void port_window_text_input(int on, int x, int y, int w, int h) { (void)on; (void)x; (void)y; (void)w; (void)h; }

/* ---- the window's thread ---- */
static void *guest_thread(void *u)
{
    SDL_Event e;
    (void)u;
    s_guest();
    memset(&e, 0, sizeof e);
    e.type = s_ev_done;
    SDL_PushEvent(&e);
    return NULL;
}

/* CS_KEYS=<ms>:<key>,... (tests): keys pressed for 80 ms each, by SDL's names, at those times; "@XxY" is a click.
 * CS_KEYS2: the same for a game that restarted itself for a match. */
static int s_again;
static int s_plain;
static void script_keys(void)
{
    static const char *p; static int on = -1; static Uint64 up; static SDL_Event last;
    char name[40]; long ms; int n;
    if (on < 0) { p = getenv(s_again ? "CS_KEYS2" : "CS_KEYS"); on = p != NULL; }
    if (up && SDL_GetTicks() >= up) { up = 0; last.type = last.type == SDL_EVENT_KEY_DOWN ? SDL_EVENT_KEY_UP : SDL_EVENT_MOUSE_BUTTON_UP; SDL_PushEvent(&last); }
    if (!on || up || !*p) return;
    if (sscanf(p, "%ld:%39[^,]%n", &ms, name, &n) != 2) { on = 0; return; }
    if (SDL_GetTicks() < (Uint64)ms) return;
    p += n; if (*p == ',') p++;
    memset(&last, 0, sizeof last);
    if (name[0] == '~') {                       /* "~D3x100y200": finger 3 down there; M moves it, U lifts it (tests) */
        float x = 0, y = 0; int id = 0;
        sscanf(name + 2, "%dx%fy%f", &id, &x, &y);
        last.type = name[1] == 'D' ? SDL_EVENT_FINGER_DOWN : name[1] == 'M' ? SDL_EVENT_FINGER_MOTION : SDL_EVENT_FINGER_UP;
        last.tfinger.fingerID = (SDL_FingerID)id + 1; last.tfinger.x = x / (float)s_w; last.tfinger.y = y / (float)s_h;
        SDL_PushEvent(&last);
        return;
    }
    if (name[0] == '@') {
        float x = 0, y = 0;
        sscanf(name + 1, "%f%*c%f", &x, &y);
        last.type = SDL_EVENT_MOUSE_MOTION; last.motion.x = x; last.motion.y = y; SDL_PushEvent(&last);
        memset(&last, 0, sizeof last); last.type = SDL_EVENT_MOUSE_BUTTON_DOWN; last.button.button = 1; last.button.x = x; last.button.y = y;
    } else {
        last.type = SDL_EVENT_KEY_DOWN; last.key.key = SDL_GetKeyFromName(name); last.key.scancode = SDL_GetScancodeFromKey(last.key.key, &last.key.mod);
    }
    SDL_PushEvent(&last); up = SDL_GetTicks() + 80;
}

static int vk_of(SDL_Keycode k)
{
    int v = xbox_InputSdlKeyToVk((int)k);
    if (v) return v;
    if (k >= SDLK_F1 && k <= SDLK_F12) return VK_F1 + (int)(k - SDLK_F1);
    switch (k) { case SDLK_BACKSPACE: return VK_BACK; case SDLK_RETURN: case SDLK_KP_ENTER: return VK_RETURN; case SDLK_LALT: case SDLK_RALT: return VK_MENU; case SDLK_DELETE: return VK_DELETE; }
    return 0;
}
static void on_event(const SDL_Event *e)         /* the menus first, then the game */
{
    int took = 0;
    float d = SDL_GetWindowPixelDensity(s_win);
    switch (e->type) {
    case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION: case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED: {
        extern volatile int port_first_run_open;
        static uint64_t one; static int held;     /* in a menu the first finger is the mouse */
        int x = (int)(e->tfinger.x * (float)s_w), y = (int)(e->tfinger.y * (float)s_h), down = e->type == SDL_EVENT_FINGER_DOWN;
        if (held || s_plain || port_first_run_open || cs_overlay_active()) {
            port_touch_release();
            if (down && !held) { held = 1; one = e->tfinger.fingerID; port_ui_mouse(x, y, 0, 0, 0); port_ui_mouse(x, y, 1, 1, 0); }
            else if (held && one == e->tfinger.fingerID) {
                port_ui_mouse(x, y, 0, 0, 0);
                if (e->type != SDL_EVENT_FINGER_MOTION) { held = 0; port_ui_mouse(x, y, 1, 0, 0); }
            }
        } else if (port_touch_event(e, s_w, s_h) == 2) { port_ui_key(VK_F1, 1, 1, NULL); port_ui_key(VK_F1, 1L | 3L << 30, 0, NULL); }
        return; }
#ifdef __ANDROID__
    case SDL_EVENT_SENSOR_UPDATE: port_gyro_event(&e->sensor); return;
#endif
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: {
        int down = e->type == SDL_EVENT_KEY_DOWN, vk = e->key.key == SDLK_AC_BACK ? VK_F1 : vk_of(e->key.key);
        long l = 1L | (e->key.repeat || !down ? 1L << 30 : 0) | (e->key.mod & SDL_KMOD_ALT ? 1L << 29 : 0) | (down ? 0 : 1L << 31);
        if (port_touch_editing() && (vk == VK_F1 || vk == VK_ESCAPE)) { if (down && !e->key.repeat) port_touch_edit_done(); return; }
        if (s_plain && down && vk == VK_F1) vk = VK_ESCAPE;
        if (vk) took = port_ui_key((unsigned)vk, l, down, NULL);
        break; }
    case SDL_EVENT_MOUSE_MOTION:
        if (SDL_GetWindowRelativeMouseMode(s_win)) port_mouse_motion(e->motion.xrel, e->motion.yrel);
        else took = port_ui_mouse((int)(e->motion.x * d), (int)(e->motion.y * d), 0, 0, 0);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
        took = port_ui_mouse((int)(e->button.x * d), (int)(e->button.y * d), e->button.button, e->type == SDL_EVENT_MOUSE_BUTTON_DOWN, 0); break;
    case SDL_EVENT_MOUSE_WHEEL: took = port_ui_mouse((int)(e->wheel.mouse_x * d), (int)(e->wheel.mouse_y * d), 0, 0, e->wheel.y > 0 ? 1 : -1); break;
    }
    if (!took || e->type == SDL_EVENT_KEY_UP || e->type == SDL_EVENT_MOUSE_BUTTON_UP) xbox_InputSdlEvent(e);
}

/* The next event, or none within ms. On Android SDL_WaitEventTimeout looks every millisecond, all through a game, and each
 * look wakes a core; this sleeps until an event is pushed. SDL tells a watcher just before the event is in the queue. */
#ifdef __ANDROID__
static SDL_Semaphore *s_ev_sem;
static bool SDLCALL ev_pushed(void *u, SDL_Event *e) { (void)u; (void)e; SDL_SignalSemaphore(s_ev_sem); return true; }
static bool next_event(SDL_Event *e, int ms)
{
    if (!s_ev_sem) {
        if (!(s_ev_sem = SDL_CreateSemaphore(0))) return SDL_WaitEventTimeout(e, ms);
        SDL_AddEventWatch(ev_pushed, NULL);
    }
    if (SDL_PollEvent(e)) return true;
    if (!SDL_WaitSemaphoreTimeout(s_ev_sem, ms)) return SDL_PollEvent(e);
    while (SDL_TryWaitSemaphore(s_ev_sem)) ;
    if (SDL_PollEvent(e)) return true;
    SDL_DelayNS(200000);
    return SDL_PollEvent(e);
}
#else
#define next_event SDL_WaitEventTimeout
#endif

/* A window without the game or a graphics card: Setup and the settings program (port/src/setup.c, config/config.c), whose
 * own pages fill it. Drawn by the processor. */
static int s_drawn, s_exposed;
static void plain_show(void)
{
    SDL_Surface *d = SDL_GetWindowSurface(s_win);
    PortLayer p[16];
    int i, n;
    if (!d) return;
    s_exposed = 0;
    port_ui_lock();
    n = port_ui_layers(p, 16);
    for (i = 0; i < n; i++) {
        SDL_Surface *s = SDL_CreateSurfaceFrom(p[i].w, p[i].h, p[i].opaque ? SDL_PIXELFORMAT_XRGB8888 : SDL_PIXELFORMAT_ARGB8888, (void *)p[i].px, p[i].w * 4);
        SDL_Rect at = { p[i].x, p[i].y, p[i].w, p[i].h };
        if (!s) continue;
        SDL_SetSurfaceBlendMode(s, p[i].opaque ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        SDL_BlitSurface(s, NULL, d, &at);
        SDL_DestroySurface(s);
    }
    port_ui_unlock();
    SDL_UpdateWindowSurface(s_win);
}
/* A controller works the pages as the keys do. */
static void plain_pad(void)
{
    static const struct { unsigned bit, vk; } K[] = { { 0x0001, VK_UP }, { 0x0002, VK_DOWN }, { 0x0004, VK_LEFT }, { 0x0008, VK_RIGHT }, { 0x1000, VK_RETURN }, { 0x2000, VK_ESCAPE }, { 0x0100, VK_PRIOR }, { 0x0200, VK_NEXT } };
    static unsigned was = ~0u;
    static Uint64 again;
    extern DWORD xbox_InputHostPad(DWORD port, void *state);
    struct { DWORD n; WORD b; BYTE lt, rt; SHORT lx, ly, rx, ry; } x;
    unsigned b, i;
    memset(&x, 0, sizeof x);
    if (xbox_InputHostPad(0, &x)) { was = 0; return; }
    b = x.b;
    if (x.ly > 16000) b |= 1; if (x.ly < -16000) b |= 2; if (x.lx < -16000) b |= 4; if (x.lx > 16000) b |= 8;
    if (b != was) again = SDL_GetTicks() + 350;
    for (i = 0; i < 8; i++) if (b & K[i].bit && (!(was & K[i].bit) || (i < 4 && SDL_GetTicks() >= again))) {
        port_ui_key(K[i].vk, 1, 1, NULL); port_ui_key(K[i].vk, 1L | 3L << 30, 0, NULL);
        if (was & K[i].bit) again = SDL_GetTicks() + 110;
    }
    was = b;
}
int port_open_folder(const char *path)
{
    char u[1200], b[1100];
    snprintf(u, sizeof u, "file://%s", port_path(path, b, sizeof b));
    return SDL_OpenURL(u);
}
int port_plain_main(int (*guest)(void), const char *title)
{
    s_plain = 1;
    snprintf(s_title, sizeof s_title, "%s", title);
    return port_window_main(guest);
}

int port_window_main(int (*guest)(void))
{
    pthread_attr_t a;
    pthread_t th;
    SDL_Event e;
    int w = s_plain ? 960 : 1280, h = s_plain ? 640 : 960, run = 1, tick = 0;
    const char *v = getenv("CS_WINDOW"), *f = getenv("CS_FULLSCREEN");
    const SDL_DisplayMode *m;

    s_again = getenv("CS_LAUNCH_PAGE") != NULL;
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetAppMetadata("Counter-Strike XB", NULL, "counterstrikexb");
    if (!SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "[WIN] %s\n", SDL_GetError()); port_fatal("The game could not open a window."); return 1; }
    m = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    if (v) sscanf(v, "%dx%d", &w, &h);
    else if (s_plain) { if (m && (m->w < 1056 || m->h < 760)) { float k = m->w / 1056.0f < m->h / 760.0f ? m->w / 1056.0f : m->h / 760.0f; w = (int)(w * k); h = (int)(h * k); } }
    else if (m && m->h < 1080) { h = m->h * 3 / 4; w = h * 4 / 3; }
    s_win = SDL_CreateWindow(s_title, w, h, (s_plain ? 0 : SDL_WINDOW_VULKAN) | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY
#ifdef __ANDROID__
                             | SDL_WINDOW_FULLSCREEN
#endif
                             );
    if (!s_win) { fprintf(stderr, "[WIN] %s\n", SDL_GetError()); port_fatal("The game needs a graphics card with a Vulkan driver."); return 1; }
    fprintf(stderr, "[WIN] %s, %s video, %dx%d\n", SDL_GetPlatform(), SDL_GetCurrentVideoDriver(), w, h);
    if (!s_plain) SDL_DisableScreenSaver();
    SDL_GetWindowSizeInPixels(s_win, &w, &h);
    s_w = w; s_h = h;
    port_ui_size(w, h, 1);
    if (f && *f == '1') s_full_req = 1;
    s_ev_wake = SDL_RegisterEvents(2); s_ev_done = s_ev_wake + 1;
    xbox_InputSdlInit();
    port_touch_start();
#ifdef __ANDROID__
    { extern void (*xbox_bridge_gate)(void); xbox_bridge_gate = gate; }
#endif
    s_loop = 1;
    s_guest = guest;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 64u << 20);
    if (pthread_create(&th, &a, guest_thread, NULL)) { port_fatal("The game could not start."); return 1; }
    pthread_detach(th);
    while (run) {
        if (next_event(&e, 10)) do {
            if (e.type == s_ev_wake) { s_wake = 0; continue; }
            if (s_plain && e.type == SDL_EVENT_QUIT && port_ui_root()) { PostMessageA(port_ui_root(), WM_CLOSE, 0, 0); continue; }
            if (e.type == s_ev_done || e.type == SDL_EVENT_QUIT) { run = 0; break; }
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.key == SDLK_F11 || (e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT)))) { s_full_req = !s_full; continue; }
            if (e.type == SDL_EVENT_WINDOW_EXPOSED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) s_exposed = 1;
            on_event(&e);
        } while (SDL_PollEvent(&e));
        if (!run) break;
        if (s_full_req >= 0) { SDL_SetWindowFullscreen(s_win, s_full_req != 0); s_full_req = -1; }
        if (s_req_w > 0 && s_plain) s_req_w = 0;     /* it has its size */
        if (s_req_w > 0) { float d = SDL_GetWindowPixelDensity(s_win); SDL_SetWindowSize(s_win, (int)(s_req_w / d), (int)(s_req_h / d)); s_req_w = 0; }
        if (s_title_new) { pthread_mutex_lock(&s_mx); SDL_SetWindowTitle(s_win, s_req_title); s_title_new = 0; pthread_mutex_unlock(&s_mx); }
        if (s_flash) { s_flash = 0; if (!(SDL_GetWindowFlags(s_win) & SDL_WINDOW_INPUT_FOCUS)) SDL_FlashWindow(s_win, SDL_FLASH_UNTIL_FOCUSED); }
        s_full = (SDL_GetWindowFlags(s_win) & SDL_WINDOW_FULLSCREEN) != 0;
        SDL_GetWindowSizeInPixels(s_win, &w, &h);
        s_w = w; s_h = h;
        if (tick++ % 100 == 0 && (m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(s_win))) != NULL) s_hz = (int)(m->refresh_rate + 0.5f);
        {   /* mouse aim holds the pointer while the window is in front and no menu is open */
            bool want = port_mouse_wanted() && (SDL_GetWindowFlags(s_win) & SDL_WINDOW_INPUT_FOCUS);
            if (want != SDL_GetWindowRelativeMouseMode(s_win)) SDL_SetWindowRelativeMouseMode(s_win, want);
        }
        port_ui_size(w, h, !(SDL_GetWindowFlags(s_win) & SDL_WINDOW_MINIMIZED));
        s_front = SDL_GetWindowFlags(s_win) & SDL_WINDOW_INPUT_FOCUS ? 1 : s_front ? -1 : 0;
#ifdef __ANDROID__
        if (tick % 25 == 0) port_gyro_tick(!s_bg);
#endif
        s_drawn = port_ui_tick();
        script_keys();
        if (s_plain) { plain_pad(); if (port_ui_quitting()) break; if (s_drawn || s_exposed) plain_show(); }
    }
    fflush(stderr);
#ifndef __ANDROID__
    if (s_plain) { SDL_HideWindow(s_win); port_plain_end(); }
#endif
#ifdef __ANDROID__
    port_android_quit();
#else
    SDL_HideWindow(s_win);
#endif
    _exit(0);                                    /* the game's threads cannot be stopped half way */
}
