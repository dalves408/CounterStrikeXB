/*
 * cs_overlay.c -- the ESC quit prompt and the F1 settings menu.
 *
 * The mouse works in them too (game_proc): pointing selects, clicking changes.
 * Both are drawn with GDI, in the look of the game's manual (cs_ui.c), into one
 * layered popup over the game window's client area (owned by it, never activated, so the keys keep going to the game
 * window and arrive here through the toolkit's key filter).
 *
 * A host-side layer and nothing more: the game keeps running underneath --
 * clocks, sound, frames, and whatever network play is added later -- and the
 * menu never touches its state or timing. Its one contact with the game is
 * input: while a menu is open every key goes to the menu, and controller 1
 * (which drives it too: D-pad or left stick, A confirms, B or START closes)
 * reads as neutral to the game (xbox_InputSetHold), so a press meant for the
 * menu is not also a shot or a jump. The keys mapped to A and B confirm and
 * close as well. Holding BACK and pressing START opens the settings menu from
 * the controller; the game never sees that START (pad_filter).
 * F1 (or the menu's own lines) changes the settings of cs_settings.h; each
 * change is saved to settings.ini at once and applied while the game runs:
 * render scale, anti-aliasing, anisotropy and hi-res textures between frames, the rest at the
 * next present. config.exe offers the same options before the game starts.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <xinput.h>
#include "cs_overlay.h"
#include "cs_settings.h"
#include "cs_d3d11.h"
#include "cs_diag.h"
#include "cs_mouse.h"
#include "cs_bot.h"
#include "cs_wide.h"
#include "cs_borders.h"
#include "cs_ui.h"
#include "cs_lang.h"
#include "cs_page.h"
#include "cs_pad.h"
#include "cs_prompt.h"
#include "cs_voice.h"
#include "apu/apu.h"
#include "video/video_player.h"

extern void xbox_InputKeysClear(void);      /* toolkit input/keyboard.c */
extern void xbox_InputKeyboardReload(void); /* toolkit input/keyboard.c: keymap.ini again */
extern void xbox_InputSetMouseKeys(int on);  /* toolkit input/keyboard.c */
extern void mkb_set_enabled(int on);         /* toolkit input/mkb_input.c: mouse aim */
extern int  xbox_InputKeyFaceButton(int vk); /* toolkit input/keyboard.c: 0 A, 1 B, ... or -1 */
extern void xbox_InputSetHold(int on);      /* toolkit input/xinput_device.c */
extern int  xbox_FramebufferKeyDown(int vk); /* toolkit input/keyboard.c: a key or mouse button held */
extern DWORD xbox_InputHostPad(DWORD port, XINPUT_STATE *st);   /* any controller, through SDL3 */

/* Port 0's state as the toolkit hands it to the title (input/xinput_xbox.h,
 * mirrored here: that header brings the Xbox's own Windows types). */
typedef struct CsPadState {
    DWORD dwPacketNumber;
    WORD  wButtons;
    BYTE  bAnalogButtons[8];
    SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY;
} CsPadState;
#define PAD_START 0x0010
#define PAD_BACK  0x0020

enum { MODE_QUIT, MODE_SETTINGS, MODE_LIVE };   /* MODE_LIVE: Xbox Live refused for mouse aim or widescreen */
#define VK_LIVE_NOTICE 0x97                     /* unassigned: posted to open MODE_LIVE */
#define VK_FPS_WINDOW 0x98                      /* the same: the frame rate's window */
static void menu_close(void), page_open(void), unarm(void), hear(int vk);
static volatile LONG s_active;
static int s_mode, s_quit_sel, s_armed;
static CsPage s_page;                       /* the settings (cs_page.c) */
static CsKeyMap s_keys;
static HWND s_ov, s_game;
static int s_cw, s_ch, s_ox, s_oy;          /* what was last drawn */
static RECT s_btn[2];                       /* the prompts' two buttons, in the game window's client coordinates */
static WNDPROC s_game_proc;                 /* the game window's own procedure (subclassed while open) */
static WORD s_pad_prev;
static DWORD s_pad_repeat;
static int s_pad_seen, s_pad_release;

int cs_overlay_active(void) { return s_active != 0; }

/* ---- the settings ----------------------------------------------------------- */
/* What the running game does with them. */
static void apply_all(void)
{
    cs_wide_apply();
    cs_d3d11_settings_changed();
    cs_mouse_apply();
    cs_voice_apply();
    cs_pad_apply();
    apu_output_volume = g_cs_settings.volume;
    cs_overlay_fps(g_cs_settings.show_fps);
}

static int page_count(CsPage *p, const CsOption *o)
{
    (void)p;
    return cs_option_is(o, "frame-rate") ? cs_settings_rate_choices(cs_d3d11_rate_max()) : o->n;    /* 72 only where it is smooth */
}
static int page_get(CsPage *p, const CsOption *o)
{
    int v = cs_option_value(p->set, o);
    if (cs_option_is(o, "fullscreen")) v = xbox_FramebufferIsFullscreen() != 0;
    if (cs_option_is(o, "frame-rate")) v = cs_settings_rate_effective(v, cs_d3d11_rate_max());
    return cs_option_index(o, v);
}
static const char *page_text(CsPage *p, const CsOption *o, int k)
{
    static char buf[64];
    float a = cs_wide_aspect();                  /* what cs_wide_apply found for this screen */
    (void)p;
    if (o->section && !strcmp(o->section, "pad") && cs_prompt_style() != PROMPT_KEYS) return cs_prompt_art_name(cs_prompt_style(), o->choice[k].value);   /* as on the controller in use */
    if (!cs_option_is(o, "widescreen") || o->choice[k].value != 1) return NULL;
    snprintf(buf, sizeof buf, T("Your screen (%s)"), cs_settings_aspect_name(a < 4.0f / 3.0f + 0.01f ? 0.0f : a));
    return buf;
}
static void page_put(CsPage *p, const CsOption *o, int k)
{
    if (cs_option_is(o, "fullscreen") && k != page_get(p, o)) xbox_FramebufferToggleFullscreen();
    cs_option_put(p->set, o, o->choice[k].value);
    apply_all();
    cs_settings_save(p->set);
    cs_diag_log_video("settings changed");       /* the log says what a report's picture was drawn with */
}
static void page_act(CsPage *p, const CsOption *o)
{
    if (cs_option_is(o, "border-own")) { cs_borders_open(p->status, sizeof p->status); return; }
    if (cs_option_is(o, "pad-reset")) {
        CsSettings d;
        cs_settings_defaults(&d);
        memcpy(p->set->pad, d.pad, sizeof d.pad);
        cs_settings_save(p->set);
        cs_page_say(p, "The buttons are the Xbox's again.");
    }
#ifndef _WIN32
    {
        extern void port_touch_edit(int on), port_touch_layout_reset(void);
#ifndef _WIN32
        extern void port_live_open(CsPage *p, int in_game);
        if (cs_option_is(o, "xbox-live")) port_live_open(p, 1);
#endif
        if (cs_option_is(o, "touch-edit")) { menu_close(); port_touch_edit(1); }
        if (cs_option_is(o, "touch-reset")) { port_touch_layout_reset(); cs_page_say(p, "The touch controls are back where they were at first."); }
#ifdef __ANDROID__
        { extern void port_android_report(char *out, unsigned n); if (cs_option_is(o, "report")) port_android_report(p->status, sizeof p->status); }
        { extern void port_move_ask(char *out, unsigned n); if (cs_option_is(o, "move-game")) port_move_ask(p->status, sizeof p->status); }
#endif
    }
#endif
}

/* settings.ini changed while the game runs (config.exe, RecompLauncher): take
 * the new values the way the F1 menu does. Called between frames, at most
 * twice a second. */
void cs_settings_watch(void)
{
    static DWORD last;
    DWORD now = GetTickCount();
    CsSettings n;
    const char *mode;
    if (now - last < 500) return;
    last = now;
    if (!cs_settings_changed_on_disk(&n)) return;
    mode = getenv("RECOMPLAUNCHER_MODE");
    if (n.fullscreen != (xbox_FramebufferIsFullscreen() != 0) && !(mode && !_stricmp(mode, "bigpicture")))
        xbox_FramebufferToggleFullscreen();
    g_cs_settings = n;
    apply_all();
    cs_diag_log_video("settings.ini changed");
}

/* ---- drawing --------------------------------------------------------------- */
/* In the look of the game's manual (cs_ui.c). The settings are one page over the whole window (cs_page.c); the quit
 * prompt and the Xbox Live notice are small panels over the dimmed game. */
/* The quit prompt and the Xbox Live notice: a panel in the middle, its title,
 * a line or two, then two buttons. *box: the panel. */
static void draw_prompt(HDC dc, int cw, int ch, RECT *box)
{
    CsUiFonts f;
    RECT band, msg;
    int live = s_mode == MODE_LIVE, bw, bh, i;
    float sc = csui_fit(cw, ch, NULL, NULL);
    static const char *const quit_btn[2] = { "No", "Yes" }, *const live_btn[2] = { "Off", "On" };
    /* which settings keep Xbox Live closed: mouse aim, widescreen or both */
    int m = g_cs_settings.mouse_aim != 0, wd = g_cs_settings.widescreen != 0, k = (m && wd) ? 2 : (wd ? 1 : 0);
    static const char *const line[3] = {
        "Xbox Live is shared with players on Xbox and xemu, so it is controller only: it needs mouse aim off. "
        "Mouse aim (also in F1):",
        "Xbox Live is shared with players on Xbox and xemu, so it plays in 4:3: it needs widescreen off. "
        "Widescreen (also in F1):",
        "Xbox Live is shared with players on Xbox and xemu: it needs mouse aim off, and plays in 4:3. "
        "Mouse aim and widescreen (also in F1):" };

    csui_fonts_make(&f, sc);
    bw = csui_px(&f, live ? 600 : 470);
    bh = csui_px(&f, live ? 270 : 220);
    SetRect(box, (cw - bw) / 2, (ch - bh) / 2, (cw - bw) / 2 + bw, (ch - bh) / 2 + bh);
    csui_panel(dc, &f, box);
    SetRect(&band, box->left + csui_px(&f, 2), box->top + csui_px(&f, 10), box->right - csui_px(&f, 2), box->top + csui_px(&f, 70));
    csui_title(dc, &f, &band, live ? "Xbox Live" : "Quit Game");
    SetRect(&msg, box->left + csui_px(&f, 30), band.bottom + csui_px(&f, 8), box->right - csui_px(&f, 30),
            box->bottom - csui_px(&f, 74));
    csui_text(dc, live ? f.body : f.head, CSUI_TEXT, &msg, live ? line[k] : "Quit Counter-Strike?",
              DT_CENTER | DT_VCENTER | (live ? DT_WORDBREAK : DT_SINGLELINE));
    for (i = 0; i < 2; i++) {
        int cx = (box->left + box->right) / 2 + (i ? csui_px(&f, 14) : -csui_px(&f, 14) - csui_px(&f, 150));
        SetRect(&s_btn[i], cx, box->bottom - csui_px(&f, 62), cx + csui_px(&f, 150), box->bottom - csui_px(&f, 22));
        csui_button(dc, &f, &s_btn[i], live ? live_btn[i] : quit_btn[i], i == s_quit_sel);
    }
    csui_fonts_free(&f);
}

static void draw(void)
{
    RECT cr, box;
    POINT o = { 0, 0 }, p0 = { 0, 0 };
    SIZE sz;
    BITMAPINFO bi;
    void *bits = NULL;
    HDC sdc, dc;
    HBITMAP bm;
    HGDIOBJ oldbm;
    BLENDFUNCTION bf;
    uint32_t *px;
    int cw, ch, x, y;

    if (!s_ov || !s_game || IsIconic(s_game)) return;
    GetClientRect(s_game, &cr);
    ClientToScreen(s_game, &o);
    cw = cr.right; ch = cr.bottom;
    if (cw <= 0 || ch <= 0) return;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = cw; bi.bmiHeader.biHeight = -ch;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    sdc = GetDC(NULL);
    dc = CreateCompatibleDC(sdc);
    bm = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bm || !bits) { if (bm) DeleteObject(bm); DeleteDC(dc); ReleaseDC(NULL, sdc); return; }
    oldbm = SelectObject(dc, bm);
    px = (uint32_t *)bits;
    memset(px, 0, (size_t)cw * ch * 4);
    SetBkMode(dc, TRANSPARENT);

    bf.BlendOp = AC_SRC_OVER; bf.BlendFlags = 0;
    if (s_mode == MODE_SETTINGS) {
        /* the whole window: the manual's page, the game faintly behind it */
        cs_page_draw(&s_page, dc, cw, ch);
        GdiFlush();
        bf.SourceConstantAlpha = 242; bf.AlphaFormat = 0;
    } else {
        /* the panel solid, the game around it dimmed (premultiplied: black at 63%) */
        draw_prompt(dc, cw, ch, &box);
        GdiFlush();
        for (y = 0; y < ch; y++)
            for (x = 0; x < cw; x++) {
                uint32_t *p = &px[(size_t)y * cw + x];
                if (*p && x >= box.left && x < box.right && y >= box.top && y < box.bottom) *p |= 0xFF000000u;
                else *p = 0xA0000000u;
            }
        bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA;
    }
    {   /* CS_OVERLAY_DUMP=<file.bmp> (testing): each drawn menu also goes to that file */
        const char *dump = getenv("CS_OVERLAY_DUMP");
        FILE *fp = dump && *dump ? fopen(dump, "wb") : NULL;
        if (fp) {
            BITMAPFILEHEADER fh;
            memset(&fh, 0, sizeof fh);
            fh.bfType = 0x4D42;
            fh.bfOffBits = sizeof fh + sizeof bi.bmiHeader;
            fh.bfSize = fh.bfOffBits + (DWORD)cw * ch * 4;
            fwrite(&fh, sizeof fh, 1, fp);
            fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, fp);
            fwrite(px, 4, (size_t)cw * ch, fp);
            fclose(fp);
        }
    }
    sz.cx = cw; sz.cy = ch;
    UpdateLayeredWindow(s_ov, sdc, &o, &sz, dc, &p0, 0, &bf, ULW_ALPHA);
    s_cw = cw; s_ch = ch; s_ox = o.x; s_oy = o.y;
    SelectObject(dc, oldbm);
    DeleteObject(bm); DeleteDC(dc); ReleaseDC(NULL, sdc);
}

/* ---- the frame rate, in the top left corner -------------------------------- */
static HWND s_fps;
static LRESULT CALLBACK fps_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    static unsigned was;
    static DWORD at;
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (m == WM_TIMER) {
        HWND game = (HWND)xbox_FramebufferWindowHwnd();
        DWORD now = GetTickCount();
        unsigned n = cs_frames_shown;
        RECT cr, r;
        POINT o = { 0, 0 }, p0 = { 0, 0 };
        SIZE sz;
        BITMAPINFO bi;
        void *bits = NULL;
        HDC sdc, dc;
        HBITMAP bm;
        HGDIOBJ old;
        BLENDFUNCTION bf;
        CsUiFonts f;
        char t[24];
        int i;
        if (!g_cs_settings.show_fps || !game || IsIconic(game) || s_active) { ShowWindow(h, SW_HIDE); at = 0; return 0; }
        if (!at || now - at > 5000) { at = now; was = n; return 0; }
        snprintf(t, sizeof t, "%.0f FPS", (n - was) * 1000.0 / (now - at ? now - at : 1));
        at = now; was = n;
        GetClientRect(game, &cr);
        ClientToScreen(game, &o);
        csui_fonts_make(&f, csui_fit(cr.right, cr.bottom, NULL, NULL));
        sz.cx = csui_px(&f, 84); sz.cy = csui_px(&f, 26);
        memset(&bi, 0, sizeof bi);
        bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = sz.cx; bi.bmiHeader.biHeight = -sz.cy;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        sdc = GetDC(NULL);
        dc = CreateCompatibleDC(sdc);
        bm = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (bm && bits) {
            old = SelectObject(dc, bm);
            memset(bits, 0, (size_t)sz.cx * sz.cy * 4);
            SetRect(&r, 0, 0, sz.cx, sz.cy);
            csui_text(dc, f.value, CSUI_GOLD, &r, t, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            GdiFlush();
            for (i = 0; i < sz.cx * sz.cy; i++) { uint32_t *p = (uint32_t *)bits + i; *p = (*p & 0xFFFFFFu) ? *p | 0xFF000000u : 0x90000000u; }
            o.x += csui_px(&f, 8); o.y += csui_px(&f, 8);
            bf.BlendOp = AC_SRC_OVER; bf.BlendFlags = 0; bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA;
            UpdateLayeredWindow(h, sdc, &o, &sz, dc, &p0, 0, &bf, ULW_ALPHA);
            SelectObject(dc, old);
            DeleteObject(bm);
            ShowWindow(h, SW_SHOWNOACTIVATE);
        }
        DeleteDC(dc);
        ReleaseDC(NULL, sdc);
        csui_fonts_free(&f);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}
static void fps_window(HWND game)               /* on the window's thread */
{
    WNDCLASSA wc;
    if (!s_fps) {
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = fps_proc; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "CounterStrikeXBFps";
        RegisterClassA(&wc);
        s_fps = CreateWindowExA(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT,
                                wc.lpszClassName, "", WS_POPUP, 0, 0, 1, 1, game, NULL, wc.hInstance, NULL);
    }
    if (s_fps && g_cs_settings.show_fps) SetTimer(s_fps, 1, 500, NULL);
    else if (s_fps) { KillTimer(s_fps, 1); ShowWindow(s_fps, SW_HIDE); }
}
void cs_overlay_fps(int on)
{
    static int was;
    HWND h = (HWND)xbox_FramebufferWindowHwnd();
    if (!h || on == was) return;
    was = on;
    PostMessageA(h, WM_KEYDOWN, VK_FPS_WINDOW, 1);
}

/* ---- open, close, keys ---------------------------------------------------- */
static void pad_tick(void);

static LRESULT CALLBACK ov_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_NCHITTEST) return HTTRANSPARENT;      /* the mouse goes through */
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (m == WM_TIMER && !s_active && s_pad_release) {
        /* closed: give the pad back once the button that closed the menu is up */
        XINPUT_STATE st;
        if (xbox_InputHostPad(0, &st) != ERROR_SUCCESS || (st.Gamepad.wButtons == 0
                && st.Gamepad.sThumbLX > -16000 && st.Gamepad.sThumbLX < 16000
                && st.Gamepad.sThumbLY > -16000 && st.Gamepad.sThumbLY < 16000)) {
            s_pad_release = 0;
            xbox_InputSetHold(0);
            KillTimer(h, 1);
        }
        return 0;
    }
    if (m == WM_TIMER && s_active) {
        RECT cr;
        POINT o = { 0, 0 };
        pad_tick();
        if (s_active && s_mode == MODE_SETTINGS && cs_page_tick(&s_page)) draw();
        if (s_active && s_game && !IsIconic(s_game)) {      /* follow the game window */
            GetClientRect(s_game, &cr);
            ClientToScreen(s_game, &o);
            if (cr.right != s_cw || cr.bottom != s_ch || o.x != s_ox || o.y != s_oy) draw();
            if (!IsWindowVisible(s_ov)) ShowWindow(s_ov, SW_SHOWNOACTIVATE);
        }
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

/* ---- the mouse ------------------------------------------------------------ */
/* While a menu is open the mouse is the menu's: mouse aim lets go of it (the
 * pointer is free and shown), and the game window's mouse messages come here
 * instead of reaching the game (game_proc, a subclass of the toolkit's window
 * procedure). Pointing selects; left click changes or presses, right click
 * steps a setting back or clears a key (elsewhere it closes the menu), the
 * wheel moves the selection. */
static LRESULT CALLBACK game_proc(HWND h, UINT m, WPARAM w, LPARAM l);

static void mouse_take(HWND game)
{
    if (!s_game_proc && game)
        s_game_proc = (WNDPROC)SetWindowLongPtrA(game, GWLP_WNDPROC, (LONG_PTR)game_proc);
    if (g_cs_settings.mouse_aim) {               /* aim stops pinning and hiding the pointer */
        mkb_set_enabled(0);
        xbox_InputSetMouseKeys(0);
    }
}

static void mouse_give_back(void)
{
    cs_mouse_apply();                            /* mouse aim as the settings say */
}

static int in(const RECT *r, int x, int y)
{
    return r->right > r->left && x >= r->left && x < r->right && y >= r->top && y < r->bottom;
}

static void menu_key(WPARAM w, int repeat);

/* The prompts: which button is there, or -1. */
static int prompt_hit(int x, int y) { return in(&s_btn[0], x, y) ? 0 : in(&s_btn[1], x, y) ? 1 : -1; }

/* The pointer moved: select what it is over. */
static void mouse_move(int x, int y)
{
    int b;
    if (s_mode == MODE_SETTINGS) {
        if (cs_page_point(&s_page, x, y)) { unarm(); draw(); }
    } else if ((b = prompt_hit(x, y)) >= 0 && b != s_quit_sel) { s_quit_sel = b; draw(); }
}

static void mouse_click(int x, int y, int right)
{
    int took;
    if (s_mode == MODE_SETTINGS) {
        took = cs_page_click(&s_page, x, y, right);
        if (took && s_active) draw();
    } else if ((took = prompt_hit(x, y)) >= 0) {
        s_quit_sel = took; took = 1;
        if (!right) menu_key(VK_RETURN, 0);
    } else took = 0;
    if (!took && right) menu_close();            /* right click away from everything: close */
}

static LRESULT CALLBACK game_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (s_active) {
        int x = (short)LOWORD(l), y = (short)HIWORD(l);
        switch (m) {
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) { SetCursor(LoadCursorA(NULL, IDC_ARROW)); return TRUE; }
            break;
        case WM_MOUSEMOVE:
            mouse_move(x, y);
            return 0;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN:
            if (s_page.listen && s_mode == MODE_SETTINGS) {   /* a mouse button is the new key */
                hear(m == WM_LBUTTONDOWN ? 0x01 : m == WM_RBUTTONDOWN ? 0x02 : m == WM_MBUTTONDOWN ? 0x04
                           : HIWORD(w) == XBUTTON1 ? 0x05 : 0x06);
                return m == WM_XBUTTONDOWN ? TRUE : 0;
            }
            if (m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN) mouse_click(x, y, m == WM_RBUTTONDOWN);
            return m == WM_XBUTTONDOWN ? TRUE : 0;
        case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: case WM_XBUTTONUP:
        case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK:
            return m == WM_XBUTTONUP ? TRUE : 0;
        case WM_MOUSEWHEEL: {
            int d = GET_WHEEL_DELTA_WPARAM(w);
            if (s_page.listen && s_mode == MODE_SETTINGS) { hear(d > 0 ? 0x0E : 0x0F); return 0; }
            if (s_mode == MODE_SETTINGS) menu_key(d > 0 ? VK_UP : VK_DOWN, 0);
            return 0;
        }
        }
    }
    return CallWindowProcA(s_game_proc, h, m, w, l);
}

static void menu_open(HWND game, int mode)
{
    s_game = game;
    if (!s_ov) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = ov_wndproc;
        wc.hInstance = GetModuleHandleA(NULL);
        wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
        wc.lpszClassName = "CounterStrikeXBMenu";
        RegisterClassA(&wc);
        s_ov = CreateWindowExA(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT,
                               wc.lpszClassName, "", WS_POPUP, 0, 0, 1, 1, game, NULL, wc.hInstance, NULL);
        if (!s_ov) return;
    }
    s_mode = mode; s_quit_sel = 0;
    if (mode == MODE_SETTINGS) page_open();
    if (!s_active) {
        xbox_InputKeysClear();                   /* nothing the game saw held stays held */
        xbox_InputSetHold(1);
        mouse_take(game);
        s_pad_seen = 0; s_pad_release = 0;
        InterlockedExchange(&s_active, 1);
        SetTimer(s_ov, 1, 16, NULL);
    }
    draw();
    ShowWindow(s_ov, SW_SHOWNOACTIVATE);
}

static void menu_close(void)
{
    if (!s_active) return;
    s_page.listen = 0;
    mouse_give_back();
    ShowWindow(s_ov, SW_HIDE);                   /* the timer runs on until the pad is given back */
    xbox_InputKeysClear();
    InterlockedExchange(&s_active, 0);
    s_pad_release = 1;                           /* the pad stays held until its buttons are let go */
}

static void quit_game(void)
{
    menu_close();
    if (s_game) PostMessageA(s_game, WM_CLOSE, 0, 0);   /* the window's own exit path */
}

/* The page's two buttons; quitting takes a second press. */
static const char *const PAGE_BUTTON[2] = { "Back to the game", "Quit Counter-Strike" };
static void unarm(void) { s_armed = 0; s_page.button[1] = PAGE_BUTTON[1]; }
static void page_press(CsPage *p, int b)
{
    if (b == 0) menu_close();
    else if (s_armed) quit_game();
    else { s_armed = 1; p->button[1] = "Press again to quit"; }
}
/* keymap.ini written, and the toolkit reads it again now. */
static void page_keys(CsPage *p)
{
    if (!cs_keys_save(p->keys)) cs_page_say(p, "keymap.ini could not be saved.");
    xbox_InputKeyboardReload();
    cs_prompt_keys_changed();
    cs_voice_apply();                            /* the talk key */
}
static void page_open(void)
{
    CsPage *p = &s_page;
    p->set = &g_cs_settings; p->keys = &s_keys;
#ifndef _WIN32
    { extern int port_touch_screen(void); p->touch = port_touch_screen(); }
#endif
    p->count = page_count; p->get = page_get; p->put = page_put; p->text = page_text; p->act = page_act;
    p->keys_changed = page_keys; p->press = page_press;
    p->button[0] = PAGE_BUTTON[0]; p->buttons = 2;
    unarm();
    cs_keys_load(&s_keys);
    cs_page_open(p);
}
static void hear(int vk) { if (cs_page_key(&s_page, vk, 0)) draw(); }

/* A key for an open menu. */
static void menu_key(WPARAM w, int repeat)
{
    if (s_mode == MODE_SETTINGS && s_page.listen) {       /* every key is the new key */
        if (!repeat) hear((int)w);
        return;
    }
    if (s_mode == MODE_SETTINGS && s_page.sub) {          /* a page of its own: letters are letters there */
        if (cs_page_key(&s_page, (int)w, repeat) && s_active) draw();
        return;
    }
    switch (w == VK_RETURN || w == VK_SPACE || w == VK_TAB ? -1 : xbox_InputKeyFaceButton((int)w)) {
    case 0: w = VK_RETURN; break;                    /* the player's A key confirms */
    case 1: if (!repeat) menu_close(); return;       /* and their B key closes */
    }
    if (s_mode == MODE_SETTINGS) {
        int sel = s_page.sel, tab = s_page.tab;
        if (!cs_page_key(&s_page, (int)w, repeat) || !s_active) return;
        if (sel != s_page.sel || tab != s_page.tab) unarm();
        draw();
        return;
    }
    if (w == VK_LEFT || w == VK_RIGHT || w == VK_TAB) {
        s_quit_sel = w == VK_LEFT ? 0 : w == VK_RIGHT ? 1 : !s_quit_sel;
        draw();
    } else if (s_mode == MODE_LIVE) {
        if (!repeat && (w == VK_RETURN || w == VK_SPACE)) {
            if (s_quit_sel == 0) {                   /* OFF: mouse aim off and back to 4:3, saved; ON keeps them */
                g_cs_settings.mouse_aim = 0;
                g_cs_settings.widescreen = 0;
                apply_all();
                cs_settings_save(&g_cs_settings);
            }
            menu_close();
        }
    } else if (!repeat && (w == VK_RETURN || w == VK_SPACE)) {
        if (s_quit_sel) quit_game(); else menu_close();
    } else if (!repeat && w == 'Y') quit_game();
    else if (!repeat && w == 'N') menu_close();
}

/* The toolkit's key filter (window thread): 1 keeps the key from the game. */
static int key_filter(void *hwnd, unsigned msg, uintptr_t w, intptr_t l)
{
    int down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
    int repeat = (l & (1L << 30)) != 0;
    if (s_active && s_page.listen && w != VK_F1) {      /* a slot waits: the key is the new key (Esc cancels) */
        if (down && !repeat) hear((int)w);
        return 1;
    }
    if (w == VK_F1) {
        if (down && !repeat) {
            if (!s_active) menu_open((HWND)hwnd, MODE_SETTINGS);
            else if (s_mode == MODE_SETTINGS) menu_close();
            else { s_mode = MODE_SETTINGS; page_open(); draw(); }
        }
        return 1;
    }
    if (w == VK_FPS_WINDOW) { if (down) fps_window((HWND)hwnd); return 1; }
    if (w == VK_LIVE_NOTICE) {                   /* cs_overlay_live_refused, posted */
        if (down && !s_active) menu_open((HWND)hwnd, MODE_LIVE);
        return 1;
    }
    if (w == VK_ESCAPE) {
        if (down && !repeat) {
            if (s_active && s_mode == MODE_SETTINGS && s_page.sub) menu_key(VK_ESCAPE, 0);
            else if (s_active) menu_close();
            else menu_open((HWND)hwnd, MODE_QUIT);
        }
        return 1;
    }
    if (!s_active) return 0;
    if (down) menu_key((WPARAM)w, repeat);
    return 1;                                    /* while a menu is open, every key is the menu's */
}

/* Controller 1 drives an open menu like the keyboard: D-pad or left stick,
 * A confirms, B or START closes. Buttons held when it opened are not presses. */
static void pad_tick(void)
{
    XINPUT_STATE st;
    WORD b, press;
    DWORD now = GetTickCount();
    if (s_page.listen) {                         /* the mouse is game_proc's; B on the pad cancels */
        if (xbox_InputHostPad(0, &st) == ERROR_SUCCESS) {
            WORD pb = st.Gamepad.wButtons, pp = (WORD)(pb & ~s_pad_prev);
            s_pad_prev = pb;
            if (pp & XINPUT_GAMEPAD_B) hear(VK_ESCAPE);
        }
        return;
    }
    if (xbox_InputHostPad(0, &st) != ERROR_SUCCESS) { s_pad_prev = 0; s_pad_seen = 1; return; }
    b = st.Gamepad.wButtons;
    if (st.Gamepad.sThumbLY > 16000) b |= XINPUT_GAMEPAD_DPAD_UP;
    if (st.Gamepad.sThumbLY < -16000) b |= XINPUT_GAMEPAD_DPAD_DOWN;
    if (st.Gamepad.sThumbLX < -16000) b |= XINPUT_GAMEPAD_DPAD_LEFT;
    if (st.Gamepad.sThumbLX > 16000) b |= XINPUT_GAMEPAD_DPAD_RIGHT;
    if (!s_pad_seen) { s_pad_prev = b; s_pad_seen = 1; return; }
    press = (WORD)(b & ~s_pad_prev);
    s_pad_prev = b;
    if (s_mode == MODE_SETTINGS && s_page.sub && (press & XINPUT_GAMEPAD_B)) { menu_key(VK_ESCAPE, 0); return; }
    if (press & (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_START)) { menu_close(); return; }
    if (s_mode == MODE_SETTINGS && (press & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER))) {
        unarm();
        cs_page_tab(&s_page, press & XINPUT_GAMEPAD_LEFT_SHOULDER ? -1 : 1);
        draw();
        return;
    }
    if (s_mode == MODE_SETTINGS && s_page.tab == CS_TAB_KEYS_PAGE && (press & XINPUT_GAMEPAD_X)) {   /* X clears */
        menu_key(VK_DELETE, 0);
        return;
    }
    if (press & XINPUT_GAMEPAD_A) { menu_key(VK_RETURN, 0); if (!s_active) return; }
    {
        WORD dirs = (WORD)(b & 0x000F), fire = 0;
        if (press & 0x000F) { fire = (WORD)(press & 0x000F); s_pad_repeat = now + 350; }
        else if (dirs && now >= s_pad_repeat) { fire = dirs; s_pad_repeat = now + 110; }
        if (fire & XINPUT_GAMEPAD_DPAD_UP) menu_key(VK_UP, 0);
        else if (fire & XINPUT_GAMEPAD_DPAD_DOWN) menu_key(VK_DOWN, 0);
        else if (fire & XINPUT_GAMEPAD_DPAD_LEFT) menu_key(VK_LEFT, 0);
        else if (fire & XINPUT_GAMEPAD_DPAD_RIGHT) menu_key(VK_RIGHT, 0);
    }
}

/* Port 0 on its way to the game (the game's input thread): BACK held and START
 * pressed opens the settings menu. Both buttons are taken out of what the game
 * sees until they are let go, so the game's own pause menu does not open too.
 * The menu itself opens on the window thread, through the F1 key's own path. */
static void pad_filter(CsPadState *s)
{
    static int chord, start_was;
    cs_bot_pad(s);
    cs_pad_filter((unsigned char *)s->bAnalogButtons);
    if (!s_active) {
        /* Mouse aim on, outside play (menus, intros): left click is START (it
         * passes the title screen and the prompts), right click B, instead of
         * the triggers they are in a match. */
        int c = cs_mouse_menu_clicks();
        if (c & 1) { s->wButtons |= PAD_START; s->bAnalogButtons[7] = 0; s->dwPacketNumber++; }
        if (c & 2) { s->bAnalogButtons[1] = 255; s->bAnalogButtons[6] = 0; s->dwPacketNumber++; }
    }
    WORD b = s->wButtons;
    int start = (b & PAD_START) != 0, back = (b & PAD_BACK) != 0;
    if (chord) {
        if (!start && !back) chord = 0;
        s->wButtons &= (WORD)~(PAD_START | PAD_BACK);
    } else if (back && start && !start_was && !s_active) {
        HWND h = (HWND)xbox_FramebufferWindowHwnd();
        chord = 1;
        s->wButtons &= (WORD)~(PAD_START | PAD_BACK);
        if (h) {
            PostMessageA(h, WM_KEYDOWN, VK_F1, 1);
            PostMessageA(h, WM_KEYUP, VK_F1, (LPARAM)(1u | 3u << 30));
        }
    }
    start_was = start;
}

/* Xbox Live was refused because mouse aim is on (cs_mouse.c, on the NIC's
 * thread): a notice like the quit prompt naming the setting, with a button
 * that turns it off. Opened on the window thread through a posted key, as
 * BACK+START opens the settings. */
void cs_overlay_live_refused(void)
{
    HWND h = (HWND)xbox_FramebufferWindowHwnd();
    if (h && !s_active) {
        PostMessageA(h, WM_KEYDOWN, VK_LIVE_NOTICE, 1);
        PostMessageA(h, WM_KEYUP, VK_LIVE_NOTICE, (LPARAM)(1u | 3u << 30));
    }
}

volatile unsigned cs_frames_shown;
void cs_overlay_start(void)
{
    apu_output_volume = g_cs_settings.volume;
    cs_overlay_fps(g_cs_settings.show_fps);
}

void cs_overlay_init(void)
{
    cs_pad_init();
    xbox_FramebufferSetKeyFilter(key_filter);
    xbox_InputSetPort0Filter((void (*)(XBOX_INPUT_STATE *))pad_filter);
}
