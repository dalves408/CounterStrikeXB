/* steam.c - the game in Steam's library, as a non-Steam game (for a Steam Deck's Game Mode): Setup's option. Steam keeps
 * those in userdata/<account>/config/shortcuts.vdf, a tree in Valve's binary form, reads it at its start and writes it at
 * its end; so Steam is closed first, and started again. Everything already in the file stays as it was, and the file
 * from before is kept as shortcuts.vdf.cs-backup. From the Halo 2 recompilation's Setup. */
#include <windows.h>
#include <dirent.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <zlib.h>
#include "setup.h"

typedef struct { uint8_t *p; size_t n, cap; } Buf;
static void add(Buf *b, const void *p, size_t n)
{
    if (b->n + n > b->cap) { b->cap = (b->n + n) * 2 + 256; b->p = (uint8_t *)realloc(b->p, b->cap); if (!b->p) abort(); }
    memcpy(b->p + b->n, p, n); b->n += n;
}
static void str(Buf *b, const char *k, const char *v) { add(b, "\1", 1); add(b, k, strlen(k) + 1); add(b, v, strlen(v) + 1); }
static void num(Buf *b, const char *k, uint32_t v) { add(b, "\2", 1); add(b, k, strlen(k) + 1); add(b, &v, 4); }

/* Past one value of type t at o, or 0 when the file is not what it should be. */
static size_t skip(const uint8_t *d, size_t n, size_t o, int t)
{
    const uint8_t *e;
    if (t == 1) { e = o < n ? memchr(d + o, 0, n - o) : NULL; return e ? (size_t)(e - d) + 1 : 0; }
    if (t == 2 || t == 3) return o + 4 <= n ? o + 4 : 0;
    if (t == 7) return o + 8 <= n ? o + 8 : 0;
    if (t) return 0;
    while (o < n && d[o] != 8) {
        t = d[o++];
        e = o < n ? memchr(d + o, 0, n - o) : NULL;
        if (!e || !(o = skip(d, n, (size_t)(e - d) + 1, t))) return 0;
    }
    return o < n ? o + 1 : 0;
}
/* Is this shortcut (its fields from o) the game's? */
static int ours(const uint8_t *d, size_t n, size_t o, const char *exe)
{
    int name = 0, same = 0, app = 0;
    while (o < n && d[o] != 8) {
        int t = d[o++];
        const char *k = (const char *)d + o, *v;
        const uint8_t *e = memchr(d + o, 0, n - o);
        if (!e) return 0;
        o = (size_t)(e - d) + 1; v = (const char *)d + o;
        if (!(o = skip(d, n, o, t))) return 0;
        if (t == 1 && !strcasecmp(k, "exe")) { same = !strcmp(v, exe); app = strstr(v, "CounterStrikeXB") != NULL; }
        if (t == 1 && !strcasecmp(k, "appname")) name = !strcmp(v, "Counter-Strike XB");
    }
    return same || (name && app);
}

static int add_to(const char *cfg, const char *program, const char *icon)
{
    char f[1400], q[1500], exe[1200], dir[1200], pic[1400] = "", *s;
    uint8_t *d = NULL;
    size_t n = 0, o;
    Buf b = { 0 };
    FILE *h;
    struct stat st;
    uint32_t id;
    int count = 0, ok;
    snprintf(f, sizeof f, "%s/shortcuts.vdf", cfg);
    snprintf(exe, sizeof exe, "\"%s\"", program);
    snprintf(dir, sizeof dir, "\"%s", program); if ((s = strrchr(dir, '/')) != NULL) strcpy(s + 1, "\"");
    id = (uint32_t)crc32(crc32(0, (const Bytef *)exe, (uInt)strlen(exe)), (const Bytef *)"Counter-Strike XB", 17) | 0x80000000u;
    if (!stat(f, &st) && st.st_size > 0 && (h = (fopen)(f, "rb"))) {
        d = (uint8_t *)malloc((size_t)st.st_size);
        n = d ? fread(d, 1, (size_t)st.st_size, h) : 0;
        fclose(h);
        /* "shortcuts" at the top, then its entries */
        if (n < 13 || d[0] || strcasecmp((const char *)d + 1, "shortcuts") || !skip(d, n, 11, 0)) { free(d); fprintf(stderr, "[SETUP] Steam's shortcuts.vdf is not as expected: left alone\n"); return 0; }
        snprintf(q, sizeof q, "%s.cs-backup", f);
        if (stat(q, &st) && (h = (fopen)(q, "wb"))) { fwrite(d, 1, n, h); fclose(h); }
    }
    if (icon) {                                     /* its picture, where Steam keeps them */
        char c[4096]; size_t k; FILE *in, *out;
        snprintf(pic, sizeof pic, "%s/grid", cfg); mkdir(pic, 0755);
        snprintf(pic, sizeof pic, "%s/grid/%u_icon.png", cfg, id);
        if ((in = (fopen)(icon, "rb"))) { if ((out = (fopen)(pic, "wb"))) { while ((k = fread(c, 1, sizeof c, in)) > 0) fwrite(c, 1, k, out); fclose(out); } fclose(in); }
    }
    add(&b, "\0shortcuts", 11);
    for (o = 11; d && o < n && d[o] != 8; ) {       /* what is there, but not the game's own from before */
        const uint8_t *e = memchr(d + o + 1, 0, n - o - 1);
        size_t in = e ? (size_t)(e - d) + 1 : 0, end = in ? skip(d, n, in, d[o]) : 0;
        if (!end) break;
        if (d[o] || !ours(d, n, in, exe)) { char k[16]; snprintf(k, sizeof k, "%d", count++); add(&b, d + o, 1); add(&b, k, strlen(k) + 1); add(&b, d + in, end - in); }
        o = end;
    }
    { char k[16]; snprintf(k, sizeof k, "%d", count); add(&b, "", 1); add(&b, k, strlen(k) + 1); }
    num(&b, "appid", id); str(&b, "AppName", "Counter-Strike XB"); str(&b, "Exe", exe); str(&b, "StartDir", dir); str(&b, "icon", pic);
    str(&b, "ShortcutPath", ""); str(&b, "LaunchOptions", ""); num(&b, "IsHidden", 0); num(&b, "AllowDesktopConfig", 1); num(&b, "AllowOverlay", 1);
    num(&b, "OpenVR", 0); num(&b, "Devkit", 0); str(&b, "DevkitGameID", ""); num(&b, "DevkitOverrideAppID", 0); num(&b, "LastPlayTime", 0); str(&b, "FlatpakAppID", "");
    add(&b, "\0tags", 6); add(&b, "\10\10\10\10", 4);     /* no tags; the end of them, of this entry, of the entries, of the file */
    free(d);
    snprintf(q, sizeof q, "%s.tmp", f);
    ok = (h = (fopen)(q, "wb")) != NULL && fwrite(b.p, 1, b.n, h) == b.n;
    if (h && fclose(h)) ok = 0;
    if (ok) ok = !rename(q, f); else unlink(q);
    free(b.p);
    return ok;
}

static int users(char out[][1200], int max)          /* each account's config folder, of each Steam there is */
{
    static const char *const R[] = { ".local/share/Steam", ".steam/steam", ".steam/root", ".var/app/com.valvesoftware.Steam/.local/share/Steam" };
    char p[1100], real[4][PATH_MAX];
    int i, k, n = 0, seen = 0;
    for (i = 0; i < 4; i++) {
        DIR *d; struct dirent *e; struct stat st;
        snprintf(p, sizeof p, "%s/%s/userdata", getenv("HOME") ? getenv("HOME") : "", R[i]);
        if (!realpath(p, real[seen])) continue;
        for (k = 0; k < seen && strcmp(real[k], real[seen]); k++) ;
        if (k < seen || !(d = opendir(p))) continue;
        while ((e = readdir(d)) && n < max) {
            if (e->d_name[strspn(e->d_name, "0123456789")] || !strcmp(e->d_name, "0")) continue;
            snprintf(out[n], sizeof out[n], "%s/%s/config", real[seen], e->d_name);
            if (!stat(out[n], &st) && S_ISDIR(st.st_mode)) n++;
        }
        closedir(d); seen++;
    }
    return n;
}
int steam_here(void) { char u[8][1200]; return users(u, 8) > 0; }

static int run(const char *cmd) { int r = system(cmd); return WIFEXITED(r) ? WEXITSTATUS(r) : -1; }
int steam_add(const char *program, const char *icon)
{
    char u[8][1200];
    const char *desk = getenv("XDG_CURRENT_DESKTOP");
    int i, n = users(u, 8), done = 0, was, game = getenv("GAMESCOPE_WAYLAND_DISPLAY") != NULL || (desk && strcasestr(desk, "gamescope"));
    if (!n) return 0;
    was = !run("pgrep -x steam > /dev/null 2>&1");
    if (was && !game) {
        run("steam -shutdown > /dev/null 2>&1");
        for (i = 0; i < 60 && !run("pgrep -x steam > /dev/null 2>&1"); i++) usleep(500000);
    }
    for (i = 0; i < n; i++) done += add_to(u[i], program, icon);
    if (was && !game) run("(setsid steam > /dev/null 2>&1 &)");
    return done;
}
