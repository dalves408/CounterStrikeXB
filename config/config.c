/* config.exe -- Counter-Strike's settings program, next to the game (on Linux: the AppImage with --settings).
 *
 * The same page as the F1 menu (src/cs_page.c, src/cs_options.json), saved in settings.ini and keymap.ini in the
 * player's folder (src/cs_settings.c, src/cs_keys.c). Nothing is written until Save.
 *
 * The mouse: pointing selects, left click changes or presses (or the "<" and ">" step a setting), right click steps
 * back or clears a key, the wheel moves the selection. The keyboard: arrows choose and change, Enter presses, Tab or
 * Page Up/Down switch tabs, Delete clears a key. To change a key, click its slot (or Enter), then press the key, mouse
 * button or wheel; Esc cancels. Esc, F1 and F11 belong to the game's own menus and fullscreen. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cs_page.h"
#include "cs_borders.h"
#include "cs_ui.h"
#include "cs_lang.h"

static HWND s_main;
static float s_scale = 1.0f;
static CsSettings s_set;
static CsKeyMap s_keys;
static CsPage s_page;                           /* the page itself: src/cs_page.c */
static int s_dirty;
enum { B_RESET, B_REPORT, B_SAVE, B_CLOSE, B_COUNT };

static void redraw(void) { InvalidateRect(s_main, NULL, FALSE); }
static void status(const char *t) { cs_page_say(&s_page, t); redraw(); }

static int rate_top(void)
{
    static int top;
    if (!top) top = cs_settings_rate_max(NULL, NULL, NULL);
    return top;
}
static int page_count(CsPage *p, const CsOption *o) { (void)p; return cs_option_is(o, "frame-rate") ? cs_settings_rate_choices(rate_top()) : o->n; }
static int page_get(CsPage *p, const CsOption *o)
{
    int v = cs_option_value(p->set, o);
    return cs_option_index(o, cs_option_is(o, "frame-rate") ? cs_settings_rate_effective(v, rate_top()) : v);
}
static const char *page_text(CsPage *p, const CsOption *o, int k)
{
    static char buf[48];
    float a;
    if (!cs_option_is(o, "widescreen") || o->choice[k].value != 1) return NULL;
    a = cs_settings_wide_aspect(p->set, NULL);
    snprintf(buf, sizeof buf, T("Your screen (%s)"), cs_settings_aspect_name(a));
    return buf;
}
static void dirty(void) { s_dirty = 1; s_page.button[B_SAVE] = "Save *"; }
#ifdef _WIN32
static void title(void)                         /* the window's, in the language chosen */
{
    WCHAR w[80];
    if (MultiByteToWideChar(CP_UTF8, 0, T("Counter-Strike - Settings"), -1, w, 80)) SendMessageW(s_main, WM_SETTEXT, 0, (LPARAM)w);
}
#else
static void title(void) { }
#endif
static void page_put(CsPage *p, const CsOption *o, int k)
{
    cs_option_put(p->set, o, o->choice[k].value);
    dirty();
    if (cs_option_is(o, "language")) { cs_lang_set(p->set->language); title(); }
}
static void page_keys(CsPage *p) { (void)p; dirty(); }
static void page_act(CsPage *p, const CsOption *o)
{
    CsSettings d;
#ifndef _WIN32
    extern void port_live_open(CsPage *p, int in_game);
    if (cs_option_is(o, "xbox-live")) port_live_open(p, 0);
#endif
    if (cs_option_is(o, "border-own")) { cs_borders_open(p->status, sizeof p->status); return; }
    if (!cs_option_is(o, "pad-reset")) return;
    cs_settings_defaults(&d);
    memcpy(p->set->pad, d.pad, sizeof d.pad);
    dirty();
    cs_page_say(p, "The buttons are the Xbox's again. Save keeps it.");
}

static void do_reset(void)                      /* this tab's settings */
{
    CsSettings d;
    int i;
    if (s_page.tab == CS_TAB_KEYS_PAGE) cs_keys_defaults(&s_keys);
    else {
        cs_settings_defaults(&d);
        for (i = 0; i < s_page.rows; i++) if (s_page.row[i]->n) cs_option_put(&s_set, s_page.row[i], cs_option_value(&d, s_page.row[i]));
    }
    dirty();
    status("This page is as it was at first. Save keeps it.");
}

static int do_save(void)
{
    if (!cs_settings_save(&s_set) || !cs_keys_save(&s_keys)) {
        csui_message(s_main, "The settings could not be saved.", MB_ICONERROR);
        return 0;
    }
    s_dirty = 0;
    s_page.button[B_SAVE] = "Save";
    status("Saved. A game that is running takes the new settings now; keys at its next start.");
    return 1;
}

#ifdef _WIN32
#include "report.inc"

#else
static void do_report(HWND h)                   /* the logs folder, in the system's file manager */
{
    char p[1100];
    extern int port_open_folder(const char *path);
    (void)h;
    if (cs_settings_path("logs", p, sizeof p, 1) && port_open_folder(p)) status("The newest cs-....log in this folder says what happened. Attach it to an issue at github.com/dalves408/CounterStrikeXB.");
    else status("The folder with the logs could not be opened.");
}
#endif

static void page_press(CsPage *p, int b)
{
    (void)p;
    switch (b) {
    case B_RESET: do_reset(); break;
    case B_REPORT: do_report(s_main); break;
    case B_SAVE: do_save(); break;
    case B_CLOSE: PostMessageA(s_main, WM_CLOSE, 0, 0); break;
    }
}
static void page_open(void)
{
    static const char *const B[B_COUNT] = { "Reset this page", "Report a problem", "Save", "Close" };
    int i;
    s_page.set = &s_set; s_page.keys = &s_keys;
    s_page.count = page_count; s_page.get = page_get; s_page.put = page_put; s_page.text = page_text; s_page.act = page_act;
    s_page.keys_changed = page_keys; s_page.press = page_press;
    for (i = 0; i < B_COUNT; i++) s_page.button[i] = B[i];
    s_page.buttons = B_COUNT;
    cs_page_open(&s_page);
}

/* After whatever happened: the mouse is held while a slot waits for a key (a click anywhere is the new key). */
static void after(int again)
{
    if (s_page.listen && GetCapture() != s_main) SetCapture(s_main);
    else if (!s_page.listen && GetCapture() == s_main) ReleaseCapture();
    if (again) redraw();
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE:
        s_main = h;
        SetTimer(h, 1, 100, NULL);
        return 0;
    case WM_TIMER:
        if (cs_page_tick(&s_page)) redraw();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT cr;
        HDC dc = BeginPaint(h, &ps), mem;
        HBITMAP bm, old;
        GetClientRect(h, &cr);
        mem = CreateCompatibleDC(dc);
        bm = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        old = (HBITMAP)SelectObject(mem, bm);
        cs_page_draw(&s_page, mem, cr.right, cr.bottom);
        BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bm);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
        int repeat = (l & (1L << 30)) != 0;
        if (s_page.listen) { after(cs_page_key(&s_page, (int)w, repeat)); return 0; }
        if (m != WM_KEYDOWN) break;
        if (w == VK_ESCAPE && !s_page.sub) { if (!repeat) PostMessageA(h, WM_CLOSE, 0, 0); return 0; }
        after(cs_page_key(&s_page, w == VK_BACK ? VK_DELETE : (int)w, repeat));
        return 0; }
    case WM_KEYUP: case WM_SYSKEYUP:
        if (s_page.listen) return 0;
        break;
    case WM_MOUSEMOVE:
        after(cs_page_point(&s_page, GET_X_LPARAM(l), GET_Y_LPARAM(l)));
        return 0;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN:
        if (s_page.listen)                      /* a mouse button as the key (keymap.ini mouse1..mouse5) */
            after(cs_page_key(&s_page, m == WM_LBUTTONDOWN ? 0x01 : m == WM_RBUTTONDOWN ? 0x02 : m == WM_MBUTTONDOWN ? 0x04
                              : HIWORD(w) == XBUTTON1 ? 0x05 : 0x06, 0));
        else if (m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN)
            after(cs_page_click(&s_page, GET_X_LPARAM(l), GET_Y_LPARAM(l), m == WM_RBUTTONDOWN));
        return m == WM_XBUTTONDOWN ? TRUE : 0;
    case WM_MOUSEWHEEL:
        if (s_page.listen) after(cs_page_key(&s_page, GET_WHEEL_DELTA_WPARAM(w) > 0 ? 0x0E : 0x0F, 0));
        else after(cs_page_key(&s_page, GET_WHEEL_DELTA_WPARAM(w) > 0 ? VK_UP : VK_DOWN, 0));
        return 0;
#ifdef _WIN32
    case WM_CAPTURECHANGED:
        if (s_page.listen && (HWND)l != h) { s_page.listen = 0; status("Cancelled."); }
        break;
#endif
    case WM_SIZE:
        redraw();
        return 0;
    case WM_CLOSE:
        if (s_dirty) {
            int r = csui_message(h, "Save your changes before closing?", MB_YESNOCANCEL | MB_ICONQUESTION);
            if (r == IDCANCEL) return 0;
            if (r == IDYES && !do_save()) return 0;
        }
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

#ifndef _WIN32
#include <SDL3/SDL.h>
/* The program's part on Linux: a page of the port's plain window (port/src/window.c). */
int port_config_main(void)
{
    WNDCLASSA wc;
    MSG msg;
    csui_light(SDL_GetSystemTheme() != SDL_SYSTEM_THEME_DARK);
    cs_settings_load(&s_set);
    cs_lang_set(s_set.language);
    cs_keys_load(&s_keys);
    page_open();
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.lpszClassName = "CounterStrikeXBConfig";
    RegisterClassA(&wc);
    CreateWindowExA(0, wc.lpszClassName, T("Counter-Strike XB Settings"), WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 960, 640, NULL, NULL, NULL, NULL);
    while (GetMessageA(&msg, NULL, 0, 0) > 0) ;
    return 0;
}
#else
int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASSA wc;
    MSG msg;
    RECT r, work;
    HMODULE u32 = GetModuleHandleA("user32.dll");
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    UINT dpi = 96;
    (void)prev; (void)cmd;

    {   /* sharp text on high-DPI screens: draw at the screen's own scale */
        typedef BOOL (WINAPI *SetCtx)(HANDLE);
        SetCtx set = u32 ? (SetCtx)(void (*)(void))GetProcAddress(u32, "SetProcessDpiAwarenessContext") : NULL;
        if (!set || !set((HANDLE)-4)) SetProcessDPIAware();      /* -4: per-monitor v2 */
    }
    {
        HDC dc = GetDC(NULL);
        dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(NULL, dc);
    }
    s_scale = dpi / 96.0f;
    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0)) SetRect(&work, 0, 0, 1280, 720);
    if (960 * s_scale > (work.right - work.left) * 0.95f) s_scale = (work.right - work.left) * 0.95f / 960.0f;
    if (640 * s_scale > (work.bottom - work.top) * 0.90f) s_scale = (work.bottom - work.top) * 0.90f / 640.0f;

    cs_settings_load(&s_set);
    cs_keys_load(&s_keys);
    page_open();
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hIcon = LoadIconA(inst, MAKEINTRESOURCEA(1));     /* the game's icon (resources/config.rc) */
    wc.lpszClassName = "CounterStrikeXBConfig";
    RegisterClassA(&wc);
    SetRect(&r, 0, 0, (int)(960 * s_scale), (int)(640 * s_scale));
    AdjustWindowRect(&r, style, FALSE);
    CreateWindowExA(0, wc.lpszClassName, "Counter-Strike - Settings", style,
                    work.left + ((work.right - work.left) - (r.right - r.left)) / 2,
                    work.top + ((work.bottom - work.top) - (r.bottom - r.top)) / 2,
                    r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    cs_lang_set(s_set.language);
    title();
    ShowWindow(s_main, show);
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return (int)msg.wParam;
}
#endif
