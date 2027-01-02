/* setup.c - Setup on Linux: the AppImage, opened where no game is, puts one in a folder the player chooses. The same steps
 * as the Windows Setup, in the same look: what is there already, where, the player's own disc, the options, the work, and
 * done. The folder then holds the AppImage and CounterStrikeXB/ (the game files, settings, saves and logs): deleting it
 * removes the game. Works with the mouse, the keyboard, a touch screen or a controller, and needs no graphics driver.
 * Without a window: --install <folder> (port_setup_headless).
 * Under RecompLauncher it never opens: the launcher sets the game up itself (recomplauncher.json, --prepare). */
#include <windows.h>
#include <SDL3/SDL.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include "cs_ui.h"
#include "manifest.h"
#include "port.h"
#include "setup.h"

#define IMAGE "CounterStrikeXB-x86_64.AppImage"    /* its name once installed: the shortcuts' */
#define NEED (MANIFEST_BYTES + (100ull << 20))

static char s_dir[1024], s_src[1100], s_note[400];
static int s_menu = 1, s_desk, s_steam, s_tex, s_have;    /* s_have: complete game files are in s_dir */
static atomic_int s_stop, s_busy, s_result;              /* s_result: 1 done, 2 not */
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static char s_what[200], s_fail[400], s_extra[400];
static double s_at;
int setup_stopped(void) { return s_stop; }

/* ---- the work ---- */
static void say(double done, const char *what)
{
    pthread_mutex_lock(&s_mx);
    if (done >= 0) s_at = done;
    snprintf(s_what, sizeof s_what, "%s", what);
    pthread_mutex_unlock(&s_mx);
}
extern int port_unpacked(void);                     /* proc.c */
static const char *own_image(void) { const char *a = getenv("APPIMAGE"); return a && *a ? a : NULL; }
static void base_of(const char *dir, char *out, size_t n) { snprintf(out, n, "%s/CounterStrikeXB", dir); }
static int game_in(const char *dir) { char b[1100], g[1200]; base_of(dir, b, sizeof b); snprintf(g, sizeof g, "%s/game_files", b); return port_import_complete(g); }

static int mkdirs(const char *dir)
{
    char p[1100], *s;
    snprintf(p, sizeof p, "%s", dir);
    for (s = p + 1; (s = strchr(s, '/')) != NULL; s++) { *s = 0; mkdir(p, 0755); *s = '/'; }
    mkdir(p, 0755);
    return !access(p, W_OK);
}
static int copy(const char *from, const char *to, int mode)      /* whole, or not at all */
{
    static char b[1 << 20];
    char t[1300];
    FILE *i = (fopen)(from, "rb"), *o;
    size_t k;
    int ok = 1;
    snprintf(t, sizeof t, "%s.new", to);
    if (!i) return 0;
    if (!(o = (fopen)(t, "wb"))) { fclose(i); return 0; }
    while (ok && (k = fread(b, 1, sizeof b, i)) > 0) ok = fwrite(b, 1, k, o) == k;
    fclose(i);
    if (fclose(o)) ok = 0;
    chmod(t, (mode_t)mode);
    if (ok) ok = !rename(t, to);
    if (!ok) unlink(t);
    return ok;
}
/* NULL when the folder will do. */
static const char *check_dir(const char *dir, int have)
{
    struct statvfs v;
    if (!mkdirs(dir)) return "That folder cannot be written to. Choose one in your home folder.";
    if (statvfs(dir, &v)) return NULL;
    if (!have && (unsigned long long)v.f_bavail * v.f_frsize < NEED) return "There is not enough free space there: the game files need 1.7 GB.";
    if (s_tex && (unsigned long long)v.f_bavail * v.f_frsize < 9400000000ull + (have ? 0 : NEED)) return "There is not enough free space there for the texture pack: it needs 9.4 GB while it is installed.";
    return NULL;
}

static void menu_folder(char *p, size_t n)
{
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (x && *x == '/') snprintf(p, n, "%s/applications", x); else snprintf(p, n, "%s/.local/share/applications", h ? h : ".");
}
static int entry(const char *path, const char *name, const char *comment, const char *program, const char *arg)
{
    FILE *f = (fopen)(path, "w");
    const char *s;
    if (!f) return 0;
    fprintf(f, "[Desktop Entry]\nType=Application\nName=%s\nComment=%s\nExec=%s\"", name, comment, port_unpacked() ? "env APPIMAGE_EXTRACT_AND_RUN=1 " : "");       /* no FUSE here: the shortcut has to say so */
    for (s = program; *s; s++) { if (strchr("\\\"`$", *s)) fputs(*s == '\\' ? "\\\\\\" : "\\\\", f); if (*s == '%') fputc('%', f); fputc(*s, f); }
    fprintf(f, "\"%s\nIcon=counterstrikexb\nTerminal=false\nCategories=Game;\nStartupWMClass=counterstrikexb\n", arg);
    if (fclose(f)) return 0;
    chmod(path, 0755);                              /* a desktop starts only an executable one */
    return 1;
}
static int icon_from(char *p, size_t n) { const char *a = getenv("APPDIR"); snprintf(p, n, "%s/counterstrikexb.png", a ? a : "."); return !access(p, R_OK); }
static void menu_entries(const char *program)
{
    char d[1100], p[1200], ic[1200];
    menu_folder(d, sizeof d); mkdirs(d);
    snprintf(p, sizeof p, "%s/counterstrikexb.desktop", d);
    entry(p, "Counter-Strike XB", "Counter-Strike for the Xbox, from your own disc", program, "");
    snprintf(p, sizeof p, "%s/counterstrikexb-settings.desktop", d);
    entry(p, "Counter-Strike XB Settings", "The game's picture, sound and controls", program, " --settings");
    snprintf(p, sizeof p, "%s", d); strcpy(strrchr(p, '/'), "/icons/hicolor/256x256/apps"); mkdirs(p);
    strncat(p, "/counterstrikexb.png", sizeof p - strlen(p) - 1);
    if (icon_from(ic, sizeof ic)) copy(ic, p, 0644);
    snprintf(p, sizeof p, "command -v update-desktop-database > /dev/null 2>&1 && update-desktop-database \"$CS_MENU\" > /dev/null 2>&1");
    setenv("CS_MENU", d, 1); if (system(p)) {} unsetenv("CS_MENU");
}
static void desktop_icon(const char *program)
{
    char d[1000] = "", p[1200];
    FILE *f = popen("xdg-user-dir DESKTOP 2>/dev/null", "r");
    if (f) { if (!fgets(d, sizeof d, f)) d[0] = 0; pclose(f); d[strcspn(d, "\n")] = 0; }
    if (!d[0]) snprintf(d, sizeof d, "%s/Desktop", getenv("HOME") ? getenv("HOME") : ".");
    if (access(d, W_OK)) return;
    snprintf(p, sizeof p, "%s/Counter-Strike XB.desktop", d);
    entry(p, "Counter-Strike XB", "Counter-Strike for the Xbox, from your own disc", program, "");
}

static void *copy_watch(void *u) { while (s_busy == 2) { say(0.02 + (s_tex ? 0.28 : 0.93) * port_import_done(), "Copying the game files from your disc"); usleep(200000); } return u; }
static const char *work(void)                   /* NULL, or why not */
{
    char base[1100], g[1200], prog[1200], real1[PATH_MAX], real2[PATH_MAX];
    const char *why, *img = own_image();
    pthread_t t;
    int r;
    base_of(s_dir, base, sizeof base);
    snprintf(g, sizeof g, "%s/game_files", base);
    snprintf(prog, sizeof prog, "%s/%s", s_dir, IMAGE);
    s_extra[0] = 0;
    say(0.01, "Preparing the folder");
    if ((why = check_dir(s_dir, s_have))) return why;
    mkdir(base, 0755);
    if (img && !(realpath(img, real1) && realpath(prog, real2) && !strcmp(real1, real2)) && !copy(img, prog, 0755)) return "The program could not be copied there. Is the drive full?";
    if (!port_import_complete(g)) {
        s_busy = 2;
        r = !pthread_create(&t, NULL, copy_watch, NULL);
        { int k = port_import(s_src, g); s_busy = 1; if (r) pthread_join(t, NULL); if (k) return port_import_why(k); }
    }
    if (s_stop) return "Stopped.";
    if (s_tex && !texpack_installed(base)) {
        char beside[1100]; const char *s;
        snprintf(beside, sizeof beside, "%s", img ? img : "./x"); *strrchr(beside, '/') = 0;
        s = texpack_install(base, beside, base, say, 0.30, 0.95);
        if (s) snprintf(s_extra, sizeof s_extra, "%s The game itself is installed.", s);
    }
    say(0.96, "Adding the shortcuts");
    if (!img) return NULL;                          /* not from an AppImage (a developer's build): nothing to point at */
    if (s_menu) menu_entries(prog);
    if (s_desk) desktop_icon(prog);
    if (s_steam) { char ic[1200]; say(0.97, "Adding the game to Steam (Steam closes for a moment)"); if (!steam_add(prog, icon_from(ic, sizeof ic) ? ic : NULL)) snprintf(s_extra + strlen(s_extra), sizeof s_extra - strlen(s_extra), " Steam's library could not be changed."); }
    say(1, "Done");
    return NULL;
}
static void *worker(void *u)
{
    const char *w = work();
    pthread_mutex_lock(&s_mx); snprintf(s_fail, sizeof s_fail, "%s", w ? w : ""); pthread_mutex_unlock(&s_mx);
    if (w) fprintf(stderr, "[SETUP] %s\n", w);
    s_result = w ? 2 : 1; s_busy = 0;
    return u;
}

/* ---- where things are at first ---- */
static void first_guesses(void)
{
    char p[1200], l[1400], *s, *q;
    const char *img = own_image(), *h = getenv("HOME");
    FILE *f;
    /* an install from before: the menu entry says where */
    menu_folder(p, sizeof p); strncat(p, "/counterstrikexb.desktop", sizeof p - strlen(p) - 1);
    if (!s_dir[0] && (f = (fopen)(p, "r"))) {
        while (fgets(l, sizeof l, f)) if (!strncmp(l, "Exec=", 5) && (q = strchr(l, '"')) != NULL && (s = strrchr(l, '"')) > q) { memmove(l + 6, q + 1, strlen(q)); s -= q + 1 - (l + 6); *s = 0; if ((s = strrchr(l, '/')) && !strchr(l, '\\')) { *s = 0; if (!access(l + 6, W_OK)) snprintf(s_dir, sizeof s_dir, "%s", l + 6); } }
        fclose(f);
        if (s_dir[0] && !game_in(s_dir)) s_dir[0] = 0;
    }
    if (!s_dir[0] && img) { snprintf(p, sizeof p, "%s", img); *strrchr(p, '/') = 0; if (game_in(p)) snprintf(s_dir, sizeof s_dir, "%s", p); }
    if (!s_dir[0]) snprintf(s_dir, sizeof s_dir, "%s/Games/Counter-Strike XB", h ? h : ".");
    s_have = game_in(s_dir);
    if (!s_src[0]) {                                /* a disc image beside the AppImage, here, or among the downloads */
        char d[3][1100]; int i;
        snprintf(d[0], sizeof d[0], "%s", img ? img : "./x"); *strrchr(d[0], '/') = 0;
        strcpy(d[1], ".");
        snprintf(d[2], sizeof d[2], "%s/Downloads", h ? h : ".");
        for (i = 0; i < 3 && !s_src[0]; i++) if (!port_find_disc(d[i], s_src, sizeof s_src) || port_import_check(s_src)) s_src[0] = 0;
    }
    s_steam = 0;
}

/* ---- the pages ---- */
enum { WELCOME, WHERE, DISC, OPTIONS, WORK, DONE };
enum { NONE, NEXT, BACK, CLOSE, PICK_DIR, PICK_FILE, PICK_FOLDER, OPT_MENU, OPT_DESK, OPT_STEAM, OPT_TEX, PLAY };
typedef struct { int id; RECT r; const char *text, *value; } Thing;
static int s_page, s_sel = -1;
static Thing s_t[12]; static int s_nt;
static HWND s_w;
static CsUiFonts s_f;
static char s_pick[1100]; static int s_pick_for;
static int s_play;

static void thing(int id, int x, int y, int w, int h, const char *text, const char *value)
{
    Thing *t;
    if (s_nt >= 12) return;
    t = &s_t[s_nt++]; t->id = id; t->text = text; t->value = value;
    SetRect(&t->r, csui_px(&s_f, x), csui_px(&s_f, y), csui_px(&s_f, x + w), csui_px(&s_f, y + h));
}
static void words(HDC dc, HFONT f, COLORREF c, int x, int y, int w, int h, int ox, int oy, const char *t)
{
    RECT r;
    SetRect(&r, ox + csui_px(&s_f, x), oy + csui_px(&s_f, y), ox + csui_px(&s_f, x + w), oy + csui_px(&s_f, y + h));
    csui_text(dc, f, c, &r, t, DT_LEFT | DT_WORDBREAK);
}
static const char *onoff(int v) { return v ? "Yes" : "No"; }

static void paint(HWND h)
{
    static const char *const TITLE[] = { "Welcome", "Where to install", "Your copy of the game", "Options", "Installing", "Ready" };
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT all, band, r;
    int ox, oy, i;
    char t[1700];
    GetClientRect(h, &all);
    csui_fonts_free(&s_f);
    csui_fonts_make(&s_f, csui_fit(all.right, all.bottom, &ox, &oy));
    csui_background(dc, &all);
    csui_dial(dc, &s_f, &all, 0); csui_dial(dc, &s_f, &all, 1);
    SetRect(&band, 0, oy + csui_px(&s_f, 24), all.right, oy + csui_px(&s_f, 92));
    csui_title(dc, &s_f, &band, TITLE[s_page]);
    s_nt = 0;
#define W(f, c, y, h, text) words(dc, s_f.f, c, 60, y, 840, h, ox, oy, text)
    switch (s_page) {
    case WELCOME:
        W(head, CSUI_WHITE, 130, 60, "Counter-Strike for the Xbox, made to run on Linux.");
        if (s_have) { snprintf(t, sizeof t, "The game is already installed in %s. Setup can update or repair it: the program is replaced, and your game files, settings and saves stay. You do not need your disc.", s_dir); W(body, CSUI_TEXT, 200, 120, t); }
        else W(body, CSUI_TEXT, 200, 120, "The game's own files are not included. You need your own copy of the Xbox disc (USA): a disc image (.iso or .xiso) or a folder with its files.");
        W(fine, CSUI_DIM, 330, 80, "Nothing here needs an administrator. Everything goes in one folder; deleting it removes the game.");
        thing(NEXT, 690, 560, 180, 42, s_have ? "Update" : "Next", NULL); thing(CLOSE, 90, 560, 180, 42, "Quit", NULL);
        break;
    case WHERE:
        W(body, CSUI_TEXT, 130, 60, "The game, its settings, saves and logs go in this folder:");
        SetRect(&r, ox + csui_px(&s_f, 60), oy + csui_px(&s_f, 180), ox + csui_px(&s_f, 900), oy + csui_px(&s_f, 224));
        csui_slant(dc, &r, 0, CSUI_NAVY, CSUI_EDGE); InflateRect(&r, -csui_px(&s_f, 12), 0);
        csui_text(dc, s_f.body, CSUI_WHITE, &r, s_dir, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (s_have) W(body, CSUI_GOLD, 310, 60, "The game is already there. Its files, settings and saves are kept, and you do not need your disc.");
        else W(fine, CSUI_DIM, 310, 60, "It needs about 1.7 GB of free space, and 6.3 GB more with the hi-res texture pack.");
        thing(PICK_DIR, 60, 244, 260, 42, "Choose another folder", NULL);
        thing(NEXT, 690, 560, 180, 42, "Next", NULL); thing(BACK, 490, 560, 180, 42, "Back", NULL); thing(CLOSE, 90, 560, 180, 42, "Quit", NULL);
        break;
    case DISC:
        W(body, CSUI_TEXT, 130, 60, "Choose your disc image (.iso or .xiso), or the folder that holds the disc's files (the one with default.xbe).");
        SetRect(&r, ox + csui_px(&s_f, 60), oy + csui_px(&s_f, 200), ox + csui_px(&s_f, 900), oy + csui_px(&s_f, 244));
        csui_slant(dc, &r, 0, CSUI_NAVY, CSUI_EDGE); InflateRect(&r, -csui_px(&s_f, 12), 0);
        csui_text(dc, s_f.body, s_src[0] ? CSUI_WHITE : CSUI_DIM, &r, s_src[0] ? s_src : "Nothing chosen yet", DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        W(fine, CSUI_DIM, 330, 80, "Only the files the game uses are copied, about 1.6 GB, and your copy is left as it is. A disc image beside the AppImage or in Downloads is found by itself.");
        thing(PICK_FILE, 60, 264, 260, 42, "Disc image...", NULL); thing(PICK_FOLDER, 340, 264, 260, 42, "Folder...", NULL);
        thing(NEXT, 690, 560, 180, 42, "Next", NULL); thing(BACK, 490, 560, 180, 42, "Back", NULL); thing(CLOSE, 90, 560, 180, 42, "Quit", NULL);
        break;
    case OPTIONS:
        thing(OPT_MENU, 60, 130, 700, 38, "Add the game to the application menu", onoff(s_menu));
        thing(OPT_DESK, 60, 178, 700, 38, "Put an icon on the desktop", onoff(s_desk));
        if (steam_here()) thing(OPT_STEAM, 60, 226, 700, 38, "Add the game to Steam (Non-Steam games)", onoff(s_steam));
        thing(OPT_TEX, 60, 290, 700, 38, "Install the hi-res texture pack", onoff(s_tex));
        W(fine, CSUI_DIM, 340, 90, "The texture pack is a 2.9 GB download and 6.3 GB on disk. texture-01.bin to texture-04.bin beside the AppImage are used instead of a download. "
                                   "It can be turned off in the game (F1). With Steam, Steam closes for a moment to show the game.");
        thing(NEXT, 690, 560, 180, 42, s_have ? "Update" : "Install", NULL); thing(BACK, 490, 560, 180, 42, "Back", NULL); thing(CLOSE, 90, 560, 180, 42, "Quit", NULL);
        break;
    case WORK: {
        RECT in; double at;
        pthread_mutex_lock(&s_mx); snprintf(t, sizeof t, "%s", s_what); at = s_at; pthread_mutex_unlock(&s_mx);
        W(head, CSUI_WHITE, 160, 60, t);
        SetRect(&r, ox + csui_px(&s_f, 60), oy + csui_px(&s_f, 240), ox + csui_px(&s_f, 900), oy + csui_px(&s_f, 274));
        csui_slant(dc, &r, csui_px(&s_f, 10), CSUI_NAVY, CSUI_EDGE);
        in = r; InflateRect(&in, -csui_px(&s_f, 12), -csui_px(&s_f, 6)); in.right = in.left + (int)((in.right - in.left) * (at > 1 ? 1 : at));
        if (in.right > in.left) { HBRUSH b = CreateSolidBrush(CSUI_GOLD); FillRect(dc, &in, b); DeleteObject(b); }
        snprintf(t, sizeof t, "%d%%", (int)(at * 100)); W(body, CSUI_TEXT, 286, 30, t);
        thing(CLOSE, 90, 560, 180, 42, s_stop ? "Stopping..." : "Cancel", NULL);
        break; }
    case DONE:
        W(head, CSUI_WHITE, 140, 60, "Counter-Strike is installed.");
        snprintf(t, sizeof t, "It is in %s. While you play, F1 (or Back and Start on a controller) opens the settings%s.", s_dir, s_menu ? "; the application menu has them too" : "");
        W(body, CSUI_TEXT, 210, 90, t);
        if (s_extra[0]) W(body, CSUI_GOLD, 310, 90, s_extra);
        thing(PLAY, 690, 560, 180, 42, "Play", NULL); thing(CLOSE, 90, 560, 180, 42, "Close", NULL);
        break;
    }
    if (s_note[0]) W(body, CSUI_GOLD, 440, 90, s_note);
    if (s_sel < 0 || s_sel >= s_nt) for (s_sel = 0, i = 0; i < s_nt; i++) if (s_t[i].id == NEXT || s_t[i].id == PLAY) s_sel = i;
    for (i = 0; i < s_nt; i++) {
        OffsetRect(&s_t[i].r, ox, oy);
        if (s_t[i].value) csui_option(dc, &s_f, &s_t[i].r, s_t[i].text, s_t[i].value, i == s_sel, NULL, NULL);
        else csui_button(dc, &s_f, &s_t[i].r, s_t[i].text, i == s_sel);
    }
    EndPaint(h, &ps);
}

static void SDLCALL picked(void *u, const char *const *files, int filter)
{
    (void)filter;
    pthread_mutex_lock(&s_mx);
    if (files && files[0]) { snprintf(s_pick, sizeof s_pick, "%s", files[0]); s_pick_for = (int)(intptr_t)u; }
    else if (!files) { s_pick_for = -1; fprintf(stderr, "[SETUP] no file picker: %s\n", SDL_GetError()); }
    pthread_mutex_unlock(&s_mx);
}
static void go(int page)
{
    s_page = page; s_note[0] = 0; s_sel = -1;
    if (page == WORK) {
        pthread_t t;
        s_busy = 1; s_stop = 0; s_result = 0; s_at = 0;
        if (pthread_create(&t, NULL, worker, NULL)) { s_page = OPTIONS; s_busy = 0; } else pthread_detach(t);
    }
    InvalidateRect(s_w, NULL, FALSE);
}
static void quit(void) { if (s_busy) { s_stop = 1; InvalidateRect(s_w, NULL, FALSE); } else PostQuitMessage(0); }
static void press(int id)
{
    static const SDL_DialogFileFilter F[] = { { "Xbox disc image", "iso;xiso;ISO;XISO" }, { "All files", "*" } };
    const char *why;
    int r;
    s_note[0] = 0;
    switch (id) {
    case CLOSE: quit(); break;
    case BACK: go(s_page == OPTIONS && s_have ? WHERE : s_page - 1); break;
    case PICK_DIR: SDL_ShowOpenFolderDialog(picked, (void *)(intptr_t)PICK_DIR, NULL, NULL, false); break;
    case PICK_FILE: SDL_ShowOpenFileDialog(picked, (void *)(intptr_t)PICK_FILE, NULL, F, 2, NULL, false); break;
    case PICK_FOLDER: SDL_ShowOpenFolderDialog(picked, (void *)(intptr_t)PICK_FOLDER, NULL, NULL, false); break;
    case OPT_MENU: s_menu = !s_menu; break;
    case OPT_DESK: s_desk = !s_desk; break;
    case OPT_STEAM: s_steam = !s_steam; break;
    case OPT_TEX: s_tex = !s_tex; break;
    case PLAY: s_play = 1; PostQuitMessage(0); break;
    case NEXT:
        if (s_page == WHERE && (why = check_dir(s_dir, s_have))) snprintf(s_note, sizeof s_note, "%s", why);
        else if (s_page == DISC && !s_src[0]) snprintf(s_note, sizeof s_note, "Choose your disc image or folder first.");
        else if (s_page == DISC && (r = port_import_check(s_src))) snprintf(s_note, sizeof s_note, "%s", port_import_why(r));
        else go(s_page == WHERE && s_have ? OPTIONS : s_page + 1);
        break;
    }
    InvalidateRect(s_w, NULL, FALSE);
}
static int over(int x, int y) { POINT p = { x, y }; int i; for (i = 0; i < s_nt; i++) if (PtInRect(&s_t[i].r, p)) return i; return -1; }
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    int i;
    switch (m) {
    case WM_CREATE: s_w = h; SetTimer(h, 1, 100, NULL); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: paint(h); return 0;
    case WM_SIZE: InvalidateRect(h, NULL, FALSE); return 0;
    case WM_TIMER: {
        char p[1100]; int f; static double drawn;
        pthread_mutex_lock(&s_mx); f = s_pick_for; s_pick_for = 0; snprintf(p, sizeof p, "%s", s_pick); pthread_mutex_unlock(&s_mx);
        if (f == -1) snprintf(s_note, sizeof s_note, "This system has no file picker (zenity or a desktop portal). Put the disc image beside the AppImage and start it again.");
        else if (f == PICK_DIR) {
            const char *n = strrchr(p, '/');        /* a folder of its own, unless it is that already */
            if (game_in(p) || (n && strcasestr(n, "counter"))) snprintf(s_dir, sizeof s_dir, "%s", p); else snprintf(s_dir, sizeof s_dir, "%s/Counter-Strike XB", strcmp(p, "/") ? p : "");
            s_have = game_in(s_dir);
        } else if (f) { int r = port_import_check(p); if (r) snprintf(s_note, sizeof s_note, "%s", port_import_why(r)); else { snprintf(s_src, sizeof s_src, "%s", p); s_note[0] = 0; } }
        if (f) InvalidateRect(h, NULL, FALSE);
        if (s_page == WORK) {
            if (s_result) { int ok = s_result == 1; char e[400]; snprintf(e, sizeof e, "%s", s_fail); go(ok ? DONE : OPTIONS); if (!ok) snprintf(s_note, sizeof s_note, "%s", e); s_have = game_in(s_dir); }
            else if (s_at != drawn) { drawn = s_at; InvalidateRect(h, NULL, FALSE); }
        }
        return 0; }
    case WM_MOUSEMOVE: if ((i = over(GET_X_LPARAM(l), GET_Y_LPARAM(l))) >= 0 && i != s_sel) { s_sel = i; InvalidateRect(h, NULL, FALSE); } return 0;
    case WM_LBUTTONDOWN: if ((i = over(GET_X_LPARAM(l), GET_Y_LPARAM(l))) >= 0) { s_sel = i; press(s_t[i].id); } return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { if (s_page == WELCOME || s_page == WORK || s_page == DONE) quit(); else press(BACK); }
        else if (!s_nt) ;
        else if (w == VK_DOWN || w == VK_RIGHT || w == VK_TAB) { s_sel = (s_sel + 1) % s_nt; InvalidateRect(h, NULL, FALSE); }
        else if (w == VK_UP || w == VK_LEFT) { s_sel = (s_sel + s_nt - 1) % s_nt; InvalidateRect(h, NULL, FALSE); }
        else if (w == VK_RETURN || w == VK_SPACE) press(s_t[s_sel].id);
        return 0;
    case WM_CLOSE: quit(); return 0;
    }
    return DefWindowProcA(h, m, w, l);
}
static int run(void)
{
    WNDCLASSA c; MSG m;
    memset(&c, 0, sizeof c); c.lpfnWndProc = proc; c.lpszClassName = "CsSetup"; RegisterClassA(&c);
    csui_light(SDL_GetSystemTheme() != SDL_SYSTEM_THEME_DARK);
    first_guesses();
    CreateWindowExA(0, "CsSetup", "Counter-Strike XB Setup", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 960, 640, NULL, NULL, NULL, NULL);
    while (GetMessageA(&m, NULL, 0, 0)) ;
    return 0;
}

/* The window's thread, once it is closed. */
void port_plain_end(void)
{
    char prog[1200];
    if (!s_play) return;
    snprintf(prog, sizeof prog, "%s/%s", s_dir, IMAGE);
    if (access(prog, X_OK)) {                       /* a developer's build: this program, on that folder */
        char b[1100];
        base_of(s_dir, b, sizeof b); setenv("CS_DATA_DIR", b, 1);
        strcpy(prog, "/proc/self/exe");
    } else { if (port_unpacked()) setenv("APPIMAGE_EXTRACT_AND_RUN", "1", 1); unsetenv("APPIMAGE"); unsetenv("APPDIR"); unsetenv("ARGV0"); unsetenv("OWD"); if (chdir(s_dir)) {} }
    execl(prog, prog, "--play", (char *)NULL);
    fprintf(stderr, "[SETUP] %s could not be started\n", prog);
}
int port_setup(void) { return port_plain_main(run, "Counter-Strike XB Setup"); }

/* --install <folder> [--iso <disc image or folder>] [--no-menu] [--desktop] [--steam] [--textures] */
static void line(double at, const char *what)
{
    static char was[200]; static int pc = -1;
    if (at < 0) at = s_at;
    if (!strcmp(was, what) && (int)(at * 20) == pc) return;
    snprintf(was, sizeof was, "%s", what); pc = (int)(at * 20);
    printf("%3d%%  %s\n", (int)(at * 100), what); fflush(stdout);
}
static void *lines(void *u) { while (s_busy) { char t[200]; double at; pthread_mutex_lock(&s_mx); snprintf(t, sizeof t, "%s", s_what); at = s_at; pthread_mutex_unlock(&s_mx); if (t[0]) line(at, t); usleep(250000); } return u; }
static void on_stop(int s) { (void)s; s_stop = 1; }
int port_setup_headless(int argc, char **argv)
{
    pthread_t t;
    int i, r;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *v = strchr(a, '=');
        v = v ? v + 1 : i + 1 < argc ? argv[i + 1] : NULL;
        if (!strncmp(a, "--install", 9) && v) { if (*v == '/') snprintf(s_dir, sizeof s_dir, "%s", v); else { char c[900]; snprintf(s_dir, sizeof s_dir, "%s/%s", getcwd(c, sizeof c) ? c : ".", v); } }
        else if (!strncmp(a, "--iso", 5) && v) snprintf(s_src, sizeof s_src, "%s", v);
        else if (!strcmp(a, "--no-menu")) s_menu = 0;
        else if (!strcmp(a, "--desktop")) s_desk = 1;
        else if (!strcmp(a, "--steam")) s_steam = 2;
        else if (!strcmp(a, "--textures")) s_tex = 1;
    }
    r = s_steam;
    while (strlen(s_dir) > 1 && s_dir[strlen(s_dir) - 1] == '/') s_dir[strlen(s_dir) - 1] = 0;
    first_guesses();
    s_steam = r != 0;
    if (!s_have && !s_src[0]) { fprintf(stderr, "No disc image of Counter-Strike (Xbox, USA) was found. Name it with --iso <image or folder>.\n"); return 2; }
    if (!s_have && (r = port_import_check(s_src))) { fprintf(stderr, "%s\n", port_import_why(r)); return r; }
    signal(SIGINT, on_stop); signal(SIGTERM, on_stop);
    s_busy = 1;
    if (!pthread_create(&t, NULL, lines, NULL)) pthread_detach(t);
    worker(NULL);
    if (s_result != 1) { fprintf(stderr, "%s\n", s_fail); return 1; }
    printf("Installed in %s\n%s%s", s_dir, s_extra, s_extra[0] ? "\n" : "");
    return 0;
}
