/* firstrun_posix.c - the first start on Linux and Android: the game files are copied out of the player's own disc image.
 * What installer/cs_import.c and the installer do on Windows, in the game's own window: an .iso or .xiso beside the game
 * (or in "Game Files" there) is taken by itself, else the player picks one. Only the files in installer/manifest.h are
 * written, once default.xbe is the version this build was made from, into a folder beside game_files that is moved into
 * place at the end. Then default.xbe becomes the title update's (cs_tu.xbepatch, scripts/tu_patch.py make --zlib). Read
 * through SDL, which also reads what Android's file picker gives. (From the Marvel vs. Capcom 2 port.) */
#include <windows.h>
#include <SDL3/SDL.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "cs_ui.h"
#include "cs_lang.h"
#include "cs_vk.h"
#include "cs_d3d11.h"
#include "manifest.h"
#include "sha256.h"
#include "setup.h"

#define SECTOR 2048ull
enum { ASK, BUSY, FAILED, READY, GONE };
static volatile int s_state = ASK;
static volatile unsigned long long s_done;
static char s_src[1100], s_err[300], s_dest[1100], s_stage[1100];
static SDL_IOStream *s_img;
static unsigned long long s_base;
static unsigned char s_have[MANIFEST_COUNT];
static int s_only_xbe, s_bad, s_just_check;
static unsigned long long find_in(const char *dir, char *out, size_t n);
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static char s_pick[1100];
extern HWND xbox_fb_window(void);
static HWND s_w;
volatile int port_first_run_open;                       /* no touch controls over this page (touch.c) */
static CsUiFonts s_f;
static RECT s_btn[4];                                   /* choose, quit; on Android with an SD card: here, the card */
static int s_hot = 0;
#ifdef __ANDROID__
/* ---- where the game files go: the app's folder on this device, or its folder on the SD card ----
 * Only they: saves, settings and the shader cache stay here. on_sd.txt says they were put on a card, for the day it is
 * not in; move.txt asks the next start to move them. */
#include <sys/statvfs.h>
extern const char *port_android_sd(void);
static int s_where, s_move, s_lost;                     /* 1: the SD card */
static char s_here[1100], s_from[1100];
static void note_path(const char *name, char *p, size_t n) { snprintf(p, n, "%s/%s", getenv("CS_DATA_DIR"), name); }
static int noted(const char *name) { char p[1200]; note_path(name, p, sizeof p); return !access(p, F_OK); }
static void note(const char *name, int on) { char p[1200]; FILE *f; note_path(name, p, sizeof p); if (!on) unlink(p); else if ((f = (fopen)(p, "w"))) { (fputs)("1\n", f); fclose(f); } }
static double room(int sd)                              /* free, in GB as shops count */
{
    struct statvfs v;
    const char *d = sd ? port_android_sd() : getenv("CS_DATA_DIR");
    return d && !statvfs(d, &v) ? (double)v.f_bavail * (double)v.f_frsize / 1e9 : 0;
}
static void aim(int sd)
{
    s_where = sd && port_android_sd();
    if (s_where) snprintf(s_dest, sizeof s_dest, "%s/game_files", port_android_sd()); else snprintf(s_dest, sizeof s_dest, "%s", s_here);
}
static int on_card(const char *game) { const char *sd = port_android_sd(); return sd && !strncmp(game, sd, strlen(sd)); }
int port_move_asked(const char *game)
{
    if (!noted("move.txt")) return 0;
    note("move.txt", 0);                                /* once: a start that fails does not try for ever */
    if (!port_android_sd()) return 0;
    s_move = 1; s_where = !on_card(game);
    snprintf(s_from, sizeof s_from, "%s", game);
    return 1;
}
void port_move_ask(char *out, unsigned n)               /* F1 */
{
    extern const char *port_game_dir(void);
    extern int cs_launch_menus(void), cs_launch_match(void);
    static DWORD asked;
    const char *g = port_game_dir();
    int to = !(g && on_card(g));
    if (!port_android_sd() || !g) { snprintf(out, n, "There is no SD card in this device."); return; }
    if (cs_launch_match()) { snprintf(out, n, "Leave the match first, then choose this from the game's menu."); return; }
    if (room(to) < MANIFEST_BYTES / 1e9 + 0.1) { snprintf(out, n, T("There is not enough room %s: the game needs 1.7 GB, and %.1f GB is free."), T(to ? "on the SD card" : "on this device"), room(to)); return; }
    if (!asked || GetTickCount() - asked > 15000) {
        asked = GetTickCount();
        snprintf(out, n, T("The game restarts and moves its files %s, which takes a few minutes. Press again to start."), T(to ? "to the SD card" : "back to this device"));
        return;
    }
    note("move.txt", 1);
    if (!cs_launch_menus()) { note("move.txt", 0); snprintf(out, n, "The game could not restart."); }
}
#endif

/* ---- the title update ---------------------------------------------------------------------------- */

static unsigned rd32(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }
static unsigned char *whole(const char *path, size_t *n) { return (unsigned char *)SDL_LoadFile(path, n); }
static int is_sha(const unsigned char *d, size_t n, const unsigned char want[32])
{
    Sha sha = SHA_START; char hex[65], ok[65]; int i;
    sha_add(&sha, d, n); sha_hex(&sha, hex);
    for (i = 0; i < 32; i++) sprintf(ok + i * 2, "%02x", want[i]);
    return !strcmp(hex, ok);
}
/* The patch: beside the program, or in the AppImage's usr/share. */
static unsigned char *patch_load(size_t *n)
{
    char p[1200], *s; const char *a = getenv("APPDIR"); unsigned char *d = NULL;
    if (a) { snprintf(p, sizeof p, "%s/usr/share/counterstrikexb/cs_tu.xbepatch", a); d = whole(p, n); }
#ifdef __ANDROID__
    d = whole("cs_tu.xbepatch", n);              /* in the app itself: SDL looks there for a bare name */
#endif
    if (!d) { GetModuleFileNameA(NULL, p, sizeof p - 20); for (s = p; *s; s++) if (*s == '\\') *s = '/'; if ((s = strrchr(p, '/')) != NULL) strcpy(s + 1, "cs_tu.xbepatch"); d = whole(p, n); }
    return d;
}
/* 0 done (or already the update's), 7 not */
static int title_update(const char *dir)
{
    char xbe[1300], tmp[1300];
    size_t pn = 0, sn = 0; unsigned char *pt, *src, *pay = NULL, *dst = NULL;
    unsigned block, ssize, dsize, plen, nblk, b, i; uLongf got; int r = 7; FILE *f;
    snprintf(xbe, sizeof xbe, "%s/default.xbe", dir); snprintf(tmp, sizeof tmp, "%s/default.xbe.new", dir);
    pt = patch_load(&pn); src = whole(xbe, &sn);
    if (!pt || !src || pn < 88 || memcmp(pt, "CSTU", 4)) goto out;
    block = rd32(pt + 8); ssize = rd32(pt + 12); dsize = rd32(pt + 48); plen = rd32(pt + 84);
    if (sn == dsize && is_sha(src, sn, pt + 52)) { r = 0; goto out; }
    if (rd32(pt + 4) != 2 || !block || plen > pn - 88 || dsize > (64u << 20) || sn != ssize || !is_sha(src, sn, pt + 16)) goto out;
    nblk = (dsize + block - 1) / block; got = nblk * 4 + dsize;
    pay = malloc(got); dst = malloc(dsize);
    if (!pay || !dst || uncompress(pay, &got, pt + 88, plen) != Z_OK || got != nblk * 4 + dsize) goto out;
    for (b = 0; b < nblk; b++) {
        int off = (int)rd32(pay + 4 * b); unsigned t = b * block, n = dsize - t < block ? dsize - t : block;
        if (off >= 0 && ((unsigned)off > ssize || n > ssize - (unsigned)off)) goto out;
        for (i = 0; i < n; i++) dst[t + i] = (unsigned char)(pay[nblk * 4 + t + i] + (off >= 0 ? src[off + i] : 0));
    }
    if (!is_sha(dst, dsize, pt + 52) || !(f = fopen(tmp, "wb"))) goto out;
    i = fwrite(dst, 1, dsize, f) == dsize; if (fclose(f)) i = 0;
    if (i && MoveFileExA(tmp, xbe, MOVEFILE_REPLACE_EXISTING)) r = 0; else DeleteFileA(tmp);
out:
    free(pay); free(dst); SDL_free(pt); SDL_free(src);
    return r;
}

/* ---- the disc ------------------------------------------------------------------------------------ */

static int find(const char *rel) { int i; for (i = 0; i < MANIFEST_COUNT; i++) if (!_stricmp(MANIFEST[i].path, rel)) return i; return -1; }
static int img_read(unsigned long long off, void *b, size_t n) { return SDL_SeekIO(s_img, (Sint64)off, SDL_IO_SEEK_SET) >= 0 && SDL_ReadIO(s_img, b, n) == n; }

static int write_file(int i, unsigned long long at, unsigned long long left, Sha *sha)
{
    static unsigned char buf[1 << 20];
    char p[1400], *q;
    FILE *f;
    snprintf(p, sizeof p, "%s/%s", s_stage, MANIFEST[i].path);
    for (q = p + strlen(s_stage) + 1; (q = strchr(q, '/')) != NULL; q++) { *q = 0; CreateDirectoryA(p, NULL); *q = '/'; }
    if (!(f = fopen(p, "wb"))) return 6;
    while (left) {
        size_t n = left < sizeof buf ? (size_t)left : sizeof buf;
        if (!img_read(at, buf, n)) { fclose(f); return 5; }
#ifndef __ANDROID__
        if (setup_stopped()) { fclose(f); return 8; }
#endif
        if (fwrite(buf, 1, n, f) != n) { fclose(f); return 6; }
        if (sha) sha_add(sha, buf, n);
        left -= n; at += n;
        if (!s_only_xbe) s_done += n;
    }
    return fclose(f) ? 6 : 0;
}

/* The directory is a binary tree of entries: left and right in units of 4 bytes. */
static void walk(unsigned long long sector, unsigned size, const char *prefix, int depth)
{
    struct { unsigned pos; int state; } st[512];
    unsigned char *d;
    int sp = 1;
    if (s_bad || !size || size > (16u << 20) || depth > 8) return;
    if (!(d = malloc(size)) || !img_read(s_base + sector * SECTOR, d, size)) { free(d); s_bad = 3; return; }
    st[0].pos = 0; st[0].state = 0;
    while (sp && !s_bad) {
        unsigned pos = st[sp - 1].pos, l, r;
        const unsigned char *e = d + pos;
        if (pos + 14 > size || pos + 14 + e[13] > size) { sp--; continue; }
        l = e[0] | (unsigned)e[1] << 8; r = e[2] | (unsigned)e[3] << 8;
        if (l == 0xFFFF) { sp--; continue; }
        if (st[sp - 1].state == 0) { st[sp - 1].state = 1; if (l && sp < 512) { st[sp].pos = l * 4; st[sp++].state = 0; } continue; }
        {
            unsigned sec = e[4] | (unsigned)e[5] << 8 | (unsigned)e[6] << 16 | (unsigned)e[7] << 24, sz = e[8] | (unsigned)e[9] << 8 | (unsigned)e[10] << 16 | (unsigned)e[11] << 24;
            char rel[700];
            int i;
            snprintf(rel, sizeof rel, "%s%.*s%s", prefix, (int)e[13], (const char *)e + 14, (e[12] & 0x10) ? "/" : "");
            if (e[12] & 0x10) walk(sec, sz, rel, depth + 1);
            else if ((i = find(rel)) >= 0 && !s_have[i] && (!s_only_xbe || !_stricmp(rel, "default.xbe"))) {
                Sha sha = SHA_START;
                char hex[65], ok[65];
                int k;
                if (sz != MANIFEST[i].size) s_bad = s_only_xbe ? 4 : 5;
                else s_bad = write_file(i, s_base + (unsigned long long)sec * SECTOR, sz, s_only_xbe ? &sha : NULL);
                if (!s_bad && s_only_xbe) {
                    sha_hex(&sha, hex);
                    for (k = 0; k < 32; k++) sprintf(ok + k * 2, "%02x", XBE_SHA256[k]);
                    if (strcmp(hex, ok)) s_bad = 4;
                }
                if (!s_bad) s_have[i] = 1;
            }
        }
        sp--;
        if (r && sp < 512) { st[sp].pos = r * 4; st[sp++].state = 0; }
    }
    free(d);
}

/* An extracted copy: the folder with default.xbe in it, or the one above it. */
static int import_folder(const char *src)
{
    char root[1200], p[1500], b[1500];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int i, k, found = 0;
    snprintf(root, sizeof root, "%s", src);
    snprintf(p, sizeof p, "%s/default.xbe", root);
    found = GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
    snprintf(p, sizeof p, "%s\\*", src);
    if (!found && (h = FindFirstFileA(p, &fd)) != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
            snprintf(root, sizeof root, "%s/%s", src, fd.cFileName);
            snprintf(p, sizeof p, "%s/default.xbe", root);
            found = GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
        } while (!found && FindNextFileA(h, &fd));
        FindClose(h);
    }
    if (!found) return 4;
    for (k = 0; k < (s_just_check ? 1 : 2); k++) for (i = 0; i < MANIFEST_COUNT; i++) {      /* the version first */
        Sha sha = SHA_START;
        char hex[65], ok[65];
        int r, n;
        Sint64 size;
        if (!k == !!_stricmp(MANIFEST[i].path, "default.xbe")) continue;
        snprintf(p, sizeof p, "%s/%s", root, MANIFEST[i].path);
        if (!(s_img = SDL_IOFromFile(port_path(p, b, sizeof b), "rb"))) { fprintf(stderr, "[SETUP] missing %s\n", MANIFEST[i].path); return 5; }
        size = SDL_GetIOSize(s_img);            /* default.xbe: whatever it is, its sum decides */
        r = size == (Sint64)MANIFEST[i].size || (!k && size > 0 && size < (64 << 20)) ? write_file(i, 0, (unsigned long long)size, k ? NULL : &sha) : k ? 5 : 4;
        SDL_CloseIO(s_img);
        if (r) return r;
        if (k) continue;
        sha_hex(&sha, hex);
        for (n = 0; n < 32; n++) sprintf(ok + n * 2, "%02x", XBE_SHA256[n]);
        if (strcmp(hex, ok)) {                  /* the title update's own, in a folder set up before */
            size_t pn = 0; unsigned char *pt = patch_load(&pn);
            r = !pt || pn < 88 || memcmp(pt, "CSTU", 4);
            for (n = 0; !r && n < 32; n++) sprintf(ok + n * 2, "%02x", pt[52 + n]);
            SDL_free(pt);
            if (r || strcmp(hex, ok)) return 4;
        }
    }
    return 0;
}

static int import(const char *src)
{
    static const unsigned long long AT[] = { 0, 0x18300000ull, 0x0FD90000ull, 0x02080000ull };     /* where a disc image's game part begins */
    unsigned char v[28];
    int i, r = 3;
    s_done = 0; s_bad = 0;
    memset(s_have, 0, sizeof s_have);
    snprintf(s_stage, sizeof s_stage, "%s.stage", s_dest);
    port_rmtree(s_stage);
    { DWORD a = GetFileAttributesA(src);
      if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) {
        if (!CreateDirectoryA(s_stage, NULL)) return 6;
        r = import_folder(src);
        goto copied;
      } }
    if (!(s_img = SDL_IOFromFile(src, "rb"))) return 2;
    if (!CreateDirectoryA(s_stage, NULL)) { SDL_CloseIO(s_img); return 6; }
    for (i = 0; i < 4; i++) if (img_read(AT[i] + 32 * SECTOR, v, 28) && !memcmp(v, "MICROSOFT*XBOX*MEDIA", 20)) break;
    if (i < 4) {
        unsigned sec = v[20] | (unsigned)v[21] << 8 | (unsigned)v[22] << 16 | (unsigned)v[23] << 24, sz = v[24] | (unsigned)v[25] << 8 | (unsigned)v[26] << 16 | (unsigned)v[27] << 24;
        s_base = AT[i];
        s_only_xbe = 1; walk(sec, sz, "", 0);           /* the version first */
        if (!s_bad && !s_have[find("default.xbe")]) s_bad = 4;
        s_only_xbe = 0;
        s_have[find("default.xbe")] = 0;
        if (!s_bad && !s_just_check) walk(sec, sz, "", 0);
        for (i = 0; !s_bad && !s_just_check && i < MANIFEST_COUNT; i++) if (!s_have[i]) { fprintf(stderr, "[SETUP] missing %s\n", MANIFEST[i].path); s_bad = 5; }
        r = s_bad;
    }
    SDL_CloseIO(s_img);
copied:
    if (s_just_check) return r;
    for (i = 0; !r && i < (int)(sizeof MANIFEST_EMPTY_DIRS / sizeof *MANIFEST_EMPTY_DIRS); i++) {     /* folders the game looks in */
        char p[1400], *q;
        snprintf(p, sizeof p, "%s/%s/", s_stage, MANIFEST_EMPTY_DIRS[i]);
        for (q = p + strlen(s_stage) + 1; (q = strchr(q, '/')) != NULL; q++) { *q = 0; CreateDirectoryA(p, NULL); *q = '/'; }
    }
    if (!r) r = title_update(s_stage);
    if (!r) {
        char old[1200];
        snprintf(old, sizeof old, "%s.old", s_dest);
        port_rmtree(old);
        if (GetFileAttributesA(s_dest) != INVALID_FILE_ATTRIBUTES) MoveFileExA(s_dest, old, 0);
        if (!MoveFileExA(s_stage, s_dest, 0)) { MoveFileExA(old, s_dest, 0); r = 6; } else port_rmtree(old);
    }
    if (r) port_rmtree(s_stage);
    return r;
}

static const char *const WHY[] = { "", "", "The disc image could not be opened.", "This is not an Xbox disc image.",
    "This is not the supported version of Counter-Strike (Xbox, USA).", "The disc image is damaged or incomplete.",
    "The game files could not be written. Is the drive full?", "The title update could not be applied.", "Stopped." };
/* ---- for Setup (setup.c) ---- */
const char *port_import_why(int r) { return r > 0 && r < 9 ? WHY[r] : ""; }
double port_import_done(void) { return (double)s_done / (double)MANIFEST_BYTES; }
int port_import(const char *src, const char *dest)
{
    if (dest != s_dest) snprintf(s_dest, sizeof s_dest, "%s", dest);
    return import(src);
}
unsigned long long port_find_disc(const char *dir, char *out, size_t n) { return find_in(dir, out, n); }
/* Is it the game this build was made from? default.xbe alone is read, into the temporary folder. */
int port_import_check(const char *src)
{
    char t[] = "/tmp/cs-setup-XXXXXX";
    int r;
    if (!mkdtemp(t)) return 6;
    s_just_check = 1;
    snprintf(s_dest, sizeof s_dest, "%s/check", t);
    r = import(src);
    s_just_check = 0;
    port_rmtree(t);
    return r;
}
int port_import_complete(const char *dest)
{
    char p[1400], keep[1100];
    int i, r = 1;
    snprintf(keep, sizeof keep, "%s", s_dest);
    if (dest != s_dest) snprintf(s_dest, sizeof s_dest, "%s", dest);
    for (i = 0; r && i < MANIFEST_COUNT; i++) {
        SDL_PathInfo a;
        snprintf(p, sizeof p, "%s/%s", s_dest, MANIFEST[i].path);
        if (!SDL_GetPathInfo(p, &a) || a.type != SDL_PATHTYPE_FILE || (a.size != MANIFEST[i].size && _stricmp(MANIFEST[i].path, "default.xbe"))) r = 0;
    }
    if (r) r = !title_update(s_dest);       /* its sums say whether default.xbe is the disc's or the update's */
    snprintf(s_dest, sizeof s_dest, "%s", keep);
    return r;
}

static void *copy_thread(void *u)
{
    int r = import(s_src);
    (void)u;
    fprintf(stderr, "[SETUP] game files: %s\n", r ? WHY[r] : "copied");
    snprintf(s_err, sizeof s_err, "%s", WHY[r]);
    s_state = r ? FAILED : READY;
    return NULL;
}

#ifndef __ANDROID__
/* --prepare [--game=<disc image or folder>] --out=<folder>: RecompLauncher's setup step, as cs_import.exe on Windows. It
 * runs again for every release: complete files stay, and --game= is left out when the player no longer has the copy. */
static volatile int s_result = -1;
static void *prepare_thread(void *u) { (void)u; s_result = import(s_src); return NULL; }
static void prepare_say(double at, const char *what) { printf("progress %.4f %s\n", at, what); }
/* The launcher's tick "Hi-res textures" (--fetch-hd-textures): the pack goes in the data folder, which updates leave alone,
 * and what this step put there goes again with the tick off. */
#define BY_LAUNCHER "texture_pack/recomplauncher.txt"
static int prepare_textures(const char *data, int want, double lo)
{
    char p[1300], down[1200];
    const char *why;
    FILE *f;
    snprintf(down, sizeof down, "%s/texture_download", data);
    snprintf(p, sizeof p, "%s/" BY_LAUNCHER, data);
    if (!want) {
        port_rmtree(down);
        if (!access(p, F_OK)) { snprintf(p, sizeof p, "%s/texture_pack", data); port_rmtree(p); }
        return 0;
    }
    SDL_CreateDirectory(data);
    why = texpack_install(data, data, down, prepare_say, lo, 0.99);
    if (!why && (!(f = (fopen)(p, "w")) || fputs("Put here by the game's setup step. It is removed when Hi-res textures is turned off in RecompLauncher.\n", f) < 0 || fclose(f)))
        why = "The texture pack could not be written.";
    if (why) { printf("%s\nThe game itself is ready. Set up again to try once more, or turn Hi-res textures off and set up again to play without them.\n", why); return 10; }
    port_rmtree(down);
    return 0;
}
int port_prepare(int argc, char **argv)
{
    const char *out = NULL, *src = NULL, *data = getenv("RECOMPLAUNCHER_DATA");
    int hd = 0, todo;
    char parent[1100], *s;
    pthread_t t;
    int i;
    setvbuf(stdout, NULL, _IOLBF, 0);
    for (i = 2; i < argc; i++) {
        if (!strncmp(argv[i], "--game=", 7)) src = argv[i] + 7;
        else if (!strncmp(argv[i], "--out=", 6)) out = argv[i] + 6;
        else if (!strcmp(argv[i], "--fetch-hd-textures")) hd = 1;
    }
    if (data && !*data) data = NULL;
    if (hd && !data) { puts("RECOMPLAUNCHER_DATA is missing."); return 6; }
    if (!out || !*out) { puts("--out=<folder> is missing."); return 6; }
    snprintf(s_dest, sizeof s_dest, "%s", out);
    while (strlen(s_dest) > 1 && s_dest[strlen(s_dest) - 1] == '/') s_dest[strlen(s_dest) - 1] = 0;
    todo = hd && !texpack_installed(data);
    if (data && !hd) prepare_textures(data, 0, 0);
    if (port_import_complete(s_dest)) {
        if (!todo) { puts("progress 1 Already built"); return 0; }
        if (!(i = prepare_textures(data, 1, 0.02))) puts("progress 1 The hi-res textures are ready");
        return i;
    }
    if (!src || !*src) { puts("The game files are not complete. Choose your disc image or folder again."); return 2; }
    snprintf(parent, sizeof parent, "%s", s_dest);
    if ((s = strrchr(parent, '/')) != NULL && s > parent) { *s = 0; SDL_CreateDirectory(parent); }
    puts("progress 0.02 Checking your copy of the game");
    snprintf(s_src, sizeof s_src, "%s", src);
    if (pthread_create(&t, NULL, prepare_thread, NULL)) return 6;
    while (s_result < 0) { SDL_Delay(250); printf("progress %.3f Copying the game files\n", 0.05 + (todo ? 0.2 : 0.9) * (double)s_done / (double)MANIFEST_BYTES); }
    pthread_join(t, NULL);
    if (!s_result && todo && (i = prepare_textures(data, 1, 0.25))) return i;
    if (!s_result) { puts("progress 1 The game files are ready"); return 0; }
    if (s_result < 6) printf("wrong-input game %s\n", WHY[s_result]);
    puts(WHY[s_result]);
    return s_result;
}
#endif

static void start(const char *src)
{
    pthread_t t;
#ifdef __ANDROID__
    if (room(s_where) < MANIFEST_BYTES / 1e9 + 0.1) {
        snprintf(s_err, sizeof s_err, "There is not enough room %s: the game needs 1.7 GB, and %.1f GB is free.", s_where ? "on the SD card" : "on this device", room(s_where));
        s_state = FAILED;
        return;
    }
#endif
    snprintf(s_src, sizeof s_src, "%s", src);
    s_done = 0; s_state = BUSY;
    if (pthread_create(&t, NULL, copy_thread, NULL)) { s_state = FAILED; return; }
    pthread_detach(t);
}

/* The largest .iso or .xiso in a folder (a full image beats a stray small one). */
static unsigned long long find_in(const char *dir, char *out, size_t n)
{
    unsigned long long best = 0;
    WIN32_FIND_DATAA fd;
    char pat[1100];
    HANDLE h;
    snprintf(pat, sizeof pat, "%s\\*", dir);
    if ((h = FindFirstFileA(pat, &fd)) == INVALID_HANDLE_VALUE) return 0;
    do {
        unsigned long long z = (unsigned long long)fd.nFileSizeHigh << 32 | fd.nFileSizeLow;
        const char *e = strrchr(fd.cFileName, '.');
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !e || (_stricmp(e, ".iso") && _stricmp(e, ".xiso")) || z <= best) continue;
        best = z; snprintf(out, n, "%s/%s", dir, fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return best;
}

/* ---- the page ------------------------------------------------------------------------------------ */

static void SDLCALL picked(void *u, const char *const *files, int filter)
{
    (void)u; (void)filter;
    if (!files) { fprintf(stderr, "[SETUP] no file picker: %s\n", SDL_GetError()); snprintf(s_err, sizeof s_err, "This system has no file picker. Put the disc image beside the game and start it again."); if (s_state != BUSY) s_state = FAILED; return; }
    if (!files[0]) return;
    pthread_mutex_lock(&s_mx); snprintf(s_pick, sizeof s_pick, "%s", files[0]); pthread_mutex_unlock(&s_mx);
}
static void choose(void)                    /* on the window's thread, as SDL wants it */
{
    static const SDL_DialogFileFilter k[] = { { "Xbox disc image", "iso;xiso" }, { "All files", "*" } };
#ifdef __ANDROID__
    SDL_ShowOpenFileDialog(picked, NULL, NULL, NULL, 0, NULL, false);
#else
    SDL_ShowOpenFileDialog(picked, NULL, NULL, k, 2, NULL, false);
#endif
}
static int s_last = 1;                      /* the buttons there are: 0 to this */
static void press(int b)
{
    if (s_state != ASK && s_state != FAILED) return;
#ifdef __ANDROID__
    if (b >= 2) { aim(b - 2); s_state = ASK; s_err[0] = 0; InvalidateRect(s_w, NULL, FALSE); return; }
    if (b == 0 && s_move) { start(s_from); return; }
#endif
    if (b == 0) choose(); else s_state = GONE;
}
/* Arrows and the pad: the two at the top, the two below them. */
static void step(int dx, int dy)
{
    int h = s_hot < 0 ? 0 : s_hot;
    if (dy < 0 && s_last > 1) h |= 2;
    if (dy > 0) h &= 1;
    if (dx) h = (h & 2) | (dx > 0);
    if (h > s_last) return;
    s_hot = h; InvalidateRect(s_w, NULL, FALSE);
}

static void paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT r, t;
    char line[1300];
    const char *name;
    int w, m, y;
#define PX(v) csui_px(&s_f, v)
    GetClientRect(h, &r);
    w = r.right; m = PX(60);
    csui_background(dc, &r);
    csui_dial(dc, &s_f, &r, 0); csui_dial(dc, &s_f, &r, 1);
    SetRect(&t, 0, PX(40), w, PX(100));
    csui_title(dc, &s_f, &t, "Welcome");
    y = r.bottom * 30 / 100;
    SetRect(&t, m, y, w - m, y + PX(90));
    csui_text(dc, s_f.head, CSUI_WHITE, &t,
#ifdef __ANDROID__
              s_move ? s_state != BUSY ? "The game files were not moved." : s_where ? "Moving the game files to the SD card." : "Moving the game files to this device." :
              s_lost && s_state != BUSY ? "The game files are on an SD card that is not in this device. Put it back and start the game again, or choose your disc image to install the game once more." :
#endif
              s_state == BUSY ? "Copying the game files from your disc. This happens only once."
              : "Counter-Strike needs the files from your own copy of the Xbox disc (USA). Choose your disc image (.iso or .xiso). This happens only once.", DT_LEFT | DT_WORDBREAK);
    y += PX(110);
    if (s_state == BUSY) {
        RECT in;
        SetRect(&t, m, y, w - m, y + PX(34));
        csui_slant(dc, &t, PX(10), CSUI_NAVY, CSUI_EDGE);
        in = t; InflateRect(&in, -PX(12), -PX(6)); in.right = in.left + (int)((in.right - in.left) * (double)s_done / (double)MANIFEST_BYTES);
        if (in.right > in.left) { HBRUSH b = CreateSolidBrush(CSUI_GOLD); FillRect(dc, &in, b); DeleteObject(b); }
        snprintf(line, sizeof line, "%d%%", (int)(s_done * 100 / MANIFEST_BYTES));
        SetRect(&t, m, y + PX(42), w - m, y + PX(72));
        csui_text(dc, s_f.body, CSUI_WHITE, &t, line, DT_RIGHT | DT_SINGLELINE);
        name = strrchr(s_src, '/'); t.right -= PX(70);
        if (strncmp(s_src, "content:", 8)) csui_text(dc, s_f.fine, CSUI_DIM, &t, name ? name + 1 : s_src, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else {
        int bw = PX(300), g = PX(24), k = (w - 2 * bw - g) / 2;
        if (k < m) { k = m; bw = (w - 2 * m - g) / 2; }
        SetRect(&t, m, y, w - m, y + PX(60));
        if (s_last > 1) SetRect(&t, m, r.bottom * 30 / 100 + PX(250), w - m, r.bottom * 30 / 100 + PX(320));
        if (s_state == FAILED) csui_text(dc, s_f.body, CSUI_GOLD, &t, s_err, DT_LEFT | DT_WORDBREAK);
#ifdef __ANDROID__
        if (s_last > 1) {
            int i;
            y = r.bottom * 30 / 100 + PX(104);
            SetRect(&t, m, y, w - m, y + PX(26));
            csui_text(dc, s_f.body, CSUI_TEXT, &t, "Install the game on:", DT_LEFT | DT_SINGLELINE);
            for (i = 0; i < 2; i++) {
                RECT *b = &s_btn[2 + i], d;
                SetRect(b, k + i * (bw + g), y + PX(30), k + i * (bw + g) + bw, y + PX(74));
                csui_slant(dc, b, PX(10), s_hot == 2 + i ? CSUI_NAVY_LIT : CSUI_NAVY, s_hot == 2 + i || s_where == i ? CSUI_GOLD : CSUI_EDGE);
                SetRect(&d, b->left + PX(18), b->top + PX(14), b->left + PX(34), b->top + PX(30));      /* the chosen one is filled */
                csui_slant(dc, &d, 0, s_where == i ? CSUI_GOLD : CSUI_NAVY, CSUI_GOLD);
                snprintf(line, sizeof line, "%s (%.0f GB free)", i ? "SD card" : "This device", room(i));
                d = *b; d.left += PX(46);
                csui_text(dc, s_f.value, CSUI_WHITE, &d, line, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
            y += PX(28);
        }
#endif
        y += PX(70);
        SetRect(&s_btn[0], k, y, k + bw, y + PX(48));
        SetRect(&s_btn[1], k + bw + g, y, k + 2 * bw + g, y + PX(48));
        csui_button(dc, &s_f, &s_btn[0], 
#ifdef __ANDROID__
                    s_move ? "Try again" :
#endif
                    "Choose disc image", s_hot == 0);
        csui_button(dc, &s_f, &s_btn[1],
#ifdef __ANDROID__
                    s_move ? "Leave them there" :
#endif
                    "Quit", s_hot == 1);
    }
    EndPaint(h, &ps);
}

static LRESULT CALLBACK page_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
    int i, hot = -1;
    switch (m) {
    case WM_PAINT: paint(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_TIMER: {
        static int pad = 1, drawn = -1;
        int now;
        static RECT was;
        struct { DWORD n; WORD b; BYTE rest[10]; } x;
        extern DWORD xbox_InputHostPad(DWORD port, void *state);
        RECT r;
        GetClientRect(xbox_fb_window(), &r);
        if (memcmp(&r, &was, sizeof r)) {
            float k = (float)r.right / 960.0f, k2 = (float)r.bottom / 640.0f;
            was = r; drawn = -1;
            csui_fonts_free(&s_f); csui_fonts_make(&s_f, k < k2 ? k : k2);
            MoveWindow(h, 0, 0, r.right, r.bottom, TRUE);
        }
        memset(&x, 0, sizeof x);
        if (!xbox_InputHostPad(0, &x)) {
            int on = x.b & 0x300F;
            if (on && !pad) { if (on & 0x1000) press(s_hot < 0 ? 0 : s_hot); else if (on & 0x2000) press(1); else step(on & 8 ? 1 : on & 4 ? -1 : 0, on & 2 ? 1 : on & 1 ? -1 : 0); }
            pad = on;
        }
        /* drawn again only when something on it changed: the whole page in software is a core's work at 20 a second */
        now = s_state * 10000 + (s_state == BUSY ? (int)(s_done * 1000 / MANIFEST_BYTES) : (int)strlen(s_err));
        if (now != drawn) { drawn = now; InvalidateRect(h, NULL, FALSE); }
        return 0; }
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
        for (i = 0; i <= s_last; i++) if (PtInRect(&s_btn[i], p)) hot = i;
        if (hot >= 0 && hot != s_hot) { s_hot = hot; InvalidateRect(h, NULL, FALSE); }
        if (m == WM_LBUTTONDOWN && hot >= 0) press(hot);
        return 0;
    case WM_KEYDOWN:
        if (w == VK_RETURN) press(s_hot < 0 ? 0 : s_hot); else if (w >= VK_LEFT && w <= VK_DOWN) step(w == VK_RIGHT ? 1 : w == VK_LEFT ? -1 : 0, w == VK_DOWN ? 1 : w == VK_UP ? -1 : 0); else if (w == VK_ESCAPE) press(1);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static int beside(char *dir, size_t n)       /* the AppImage's own folder */
{
    char *e;
    snprintf(dir, n, "%s", getenv("APPIMAGE"));
    if (!(e = strrchr(dir, '/')) || e == dir) return 0;
    *e = 0;
    return 1;
}

/* On the game's thread. 1: the files are there; 0: the player gave up. */
int port_first_run(char *game, size_t n)
{
    WNDCLASSA wc;
    char base[1100], dir[1200], src[1200], *s;
    int ok;
    port_path(game, s_dest, sizeof s_dest);
    snprintf(base, sizeof base, "%s", s_dest);
    if ((s = strrchr(base, '/')) != NULL) *s = 0;
    csui_fonts_make(&s_f, 1.0f);
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = page_proc; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "CsFirstRun";
    RegisterClassA(&wc);
    s_w = CreateWindowExA(0, wc.lpszClassName, "", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, xbox_fb_window(), NULL, wc.hInstance, NULL);
    port_first_run_open = 1;
    cs_d3d11_init();
    SetTimer(s_w, 1, 50, NULL);
    SetFocus(s_w);
    snprintf(dir, sizeof dir, "%s/Game Files", base);
#ifdef __ANDROID__
    snprintf(s_here, sizeof s_here, "%s/game_files", getenv("CS_DATA_DIR"));
    s_lost = !s_move && noted("on_sd.txt");
    if (s_move) { aim(s_where); start(s_from); }
    else {
        s_last = port_android_sd() ? 3 : 1;
        aim(s_last == 3 && room(0) < MANIFEST_BYTES / 1e9 + 1);     /* this device, unless it would be full then */
    }
    if (s_state == ASK && !s_lost) { char up[1100]; snprintf(up, sizeof up, "%s", base); if ((s = strrchr(up, '/')) != NULL) *s = 0;     /* the app's own folder, above */
      if (find_in(up, src, sizeof src)) start(src); }
    if (s_state != ASK || s_lost || s_move) ; else
#endif
    if (find_in(dir, src, sizeof src) || find_in(base, src, sizeof src) || (getenv("APPIMAGE") && beside(dir, sizeof dir) && find_in(dir, src, sizeof src))) start(src);
    while (s_state != READY && s_state != GONE) {
        char p[1100];
        Sleep(30);
        cs_vk_present_page();
        pthread_mutex_lock(&s_mx); snprintf(p, sizeof p, "%s", s_pick); s_pick[0] = 0; pthread_mutex_unlock(&s_mx);
        if (p[0] && s_state != BUSY) start(p);
    }
    ok = s_state == READY;
#ifdef __ANDROID__
    if (ok) {
        note("on_sd.txt", s_where);
        if (s_move) { fprintf(stderr, "[SETUP] moved to %s\n", s_dest); port_rmtree(s_from); }
        snprintf(game, n, "%s", s_dest);
    } else if (s_move) ok = 1;              /* they are still where they were */
#else
    (void)n;
#endif
    KillTimer(s_w, 1);
    DestroyWindow(s_w);
    port_first_run_open = 0;
    return ok;
}
