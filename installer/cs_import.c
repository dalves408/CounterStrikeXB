/* cs_import: copies Counter-Strike's data files out of the player's own copy of the disc.
 * (Modelled on the Marvel vs. Capcom 2 recompilation's importer.)
 *
 *   cs_import <source> <dest_dir>
 *   cs_import --prepare [--game=<source>] --out=<dest_dir>   (RecompLauncher setup: see below)
 *
 * <source> is an Xbox disc image (.iso: a full Redump image or a plain XISO) or a
 * folder holding the game's files (the disc's root, with default.xbe). Only the files
 * listed in manifest.h are written to <dest_dir>, after default.xbe matches the
 * version this build was made from (Counter-Strike, USA, the disc in Redump 35835). Progress goes to stdout as "PROGRESS done total".
 *
 * --prepare is the RecompLauncher "prepare" step (recomplauncher.json): no window, progress as
 * "progress <0..1> <text>" lines, exit 0 only when <dest_dir> holds a complete, verified copy. The files
 * are written to a staging folder beside <dest_dir> and swapped in at the end, so a failed or
 * interrupted run never leaves a half-written game folder (an existing one is kept until then). It runs again for
 * every release: complete files stay as they are, and --game= is left out when the player no longer has the copy.
 * A wrong copy is also told as "wrong-input game <why>", so the launcher asks for another.
 *
 * The game is translated from the title update (cert version 257), so after the copy default.xbe is
 * turned into the update's with cs_tu.xbepatch, found beside this program (tu_apply.c).
 *
 * Exit codes: 0 ok, 2 source not found, 3 not an Xbox disc image, 4 wrong game or
 * version (default.xbe differs), 5 files missing or the wrong size, 6 cannot write,
 * 7 the title update patch is missing or could not be applied. */
#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "manifest.h"
#include "tu_apply.h"
#include "setup.h"            /* the texture pack: port/src/texpack.c */

#define SECTOR 2048ull
static const unsigned long long XDVDFS_OFFSETS[] = { 0, 0x18300000ull, 0x0FD90000ull, 0x02080000ull };

static unsigned long long g_done;
static unsigned g_found;
static int g_found_flag[MANIFEST_COUNT];
static WCHAR g_dest[MAX_PATH];
static HANDLE g_img = INVALID_HANDLE_VALUE;
static unsigned long long g_base;
static int g_err;
static int g_hash_only;      /* 1 while extracting only default.xbe to hash it */
static double g_share = 0.9; /* of the launcher's progress bar: less when the textures follow */
static int g_sdk;            /* --prepare: progress in the launcher's "progress <fraction> <text>" form */

static int manifest_find(const char *rel)
{
    int i;
    for (i = 0; i < MANIFEST_COUNT; i++)
        if (_stricmp(MANIFEST[i].path, rel) == 0)
            return i;
    return -1;
}

static void progress(void)
{
    if (g_sdk)
        printf("progress %.4f Copying game files\n", 0.05 + g_share * (double)g_done / (double)MANIFEST_BYTES);
    else
        printf("PROGRESS %llu %llu\n", g_done, (unsigned long long)MANIFEST_BYTES);
    fflush(stdout);
}

static int make_dirs_for(const WCHAR *file)
{
    WCHAR dir[MAX_PATH], *sl;
    wcscpy_s(dir, MAX_PATH, file);
    sl = wcsrchr(dir, L'\\');
    if (!sl) return 1;
    *sl = 0;
    return SHCreateDirectoryExW(NULL, dir, NULL) == ERROR_SUCCESS ||
           GetFileAttributesW(dir) != INVALID_FILE_ATTRIBUTES;
}

static void dest_path(const char *rel, WCHAR *out)
{
    WCHAR w[MAX_PATH];
    WCHAR *p;
    MultiByteToWideChar(CP_ACP, 0, rel, -1, w, MAX_PATH);
    for (p = w; *p; p++) if (*p == L'/') *p = L'\\';
    swprintf_s(out, MAX_PATH, L"%s\\%s", g_dest, w);
}

static int sha256_file(HANDLE h, unsigned char out[32])
{
    BCRYPT_ALG_HANDLE alg;
    BCRYPT_HASH_HANDLE hh;
    static unsigned char buf[1 << 20];
    DWORD n;
    int ok = 0;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0)) return 0;
    if (!BCryptCreateHash(alg, &hh, NULL, 0, NULL, 0, 0)) {
        SetFilePointer(h, 0, NULL, FILE_BEGIN);
        while (ReadFile(h, buf, sizeof buf, &n, NULL) && n)
            BCryptHashData(hh, buf, n, 0);
        ok = !BCryptFinishHash(hh, out, 32, 0);
        BCryptDestroyHash(hh);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

static int xbe_ok(const WCHAR *path)
{
    unsigned char h[32];
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    int ok;
    if (f == INVALID_HANDLE_VALUE) return 0;
    ok = sha256_file(f, h) && memcmp(h, XBE_SHA256, 32) == 0;
    CloseHandle(f);
    return ok;
}

/* The title update's own default.xbe, in a folder set up before: its size and sum are in the patch (scripts/tu_patch.py). */
static int xbe_updated(const WCHAR *path, unsigned long long *size)
{
    WCHAR patch[MAX_PATH], *sl;
    unsigned char head[88], sum[32];
    DWORD got = 0;
    int ok = 0;
    HANDLE f;
    GetModuleFileNameW(NULL, patch, MAX_PATH);
    if ((sl = wcsrchr(patch, L'\\')) != NULL) sl[1] = 0;
    wcscat_s(patch, MAX_PATH, L"cs_tu.xbepatch");
    f = CreateFileW(patch, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    ok = ReadFile(f, head, sizeof head, &got, NULL) && got == sizeof head && !memcmp(head, "CSTU", 4);
    CloseHandle(f);
    if (!ok || (f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL)) == INVALID_HANDLE_VALUE) return 0;
    ok = sha256_file(f, sum) && !memcmp(sum, head + 52, 32);
    CloseHandle(f);
    *size = head[48] | (unsigned)head[49] << 8 | (unsigned)head[50] << 16 | (unsigned long long)head[51] << 24;
    return ok;
}
static unsigned long long g_xbe_size;       /* not 0: the source's default.xbe is the update's, this long */

/* copy len bytes from `in` (already positioned) to a new file at dest */
static int write_out(const char *rel, HANDLE in, unsigned long long len, int count_progress)
{
    static unsigned char buf[1 << 20];
    WCHAR dst[MAX_PATH];
    HANDLE out;
    unsigned long long left = len;
    DWORD n, w;
    dest_path(rel, dst);
    if (!make_dirs_for(dst)) return 0;
    out = CreateFileW(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (out == INVALID_HANDLE_VALUE) return 0;
    while (left) {
        DWORD want = left > sizeof buf ? (DWORD)sizeof buf : (DWORD)left;
        if (!ReadFile(in, buf, want, &n, NULL) || n == 0) break;
        if (!WriteFile(out, buf, n, &w, NULL) || w != n) { CloseHandle(out); return 0; }
        left -= n;
        if (count_progress) { g_done += n; progress(); }
    }
    CloseHandle(out);
    return left == 0;
}

/* ---- disc image (XDVDFS) -------------------------------------------------- */
static int img_read(unsigned long long off, void *buf, DWORD n)
{
    LARGE_INTEGER p;
    DWORD got;
    p.QuadPart = (LONGLONG)off;
    return SetFilePointerEx(g_img, p, NULL, FILE_BEGIN) && ReadFile(g_img, buf, n, &got, NULL) && got == n;
}

static void walk(unsigned long long dir_sector, unsigned dir_size, unsigned off, const char *prefix)
{
    unsigned char *d;
    unsigned char *e;
    unsigned left, right, sector, size, attr, nl;
    char name[256], rel[600];
    if (g_err || dir_size == 0) return;
    d = (unsigned char *)malloc(dir_size);
    if (!d || !img_read(g_base + dir_sector * SECTOR, d, dir_size)) { free(d); g_err = 3; return; }
    {
        /* iterative-free tree walk: the directory is a binary tree of entries */
        struct { unsigned pos; int state; } st[512];
        int sp = 0;
        st[0].pos = off; st[0].state = 0; sp = 1;
        while (sp && !g_err) {
            unsigned pos = st[sp - 1].pos;
            int s = st[sp - 1].state;
            if (pos + 14 > dir_size) { sp--; continue; }
            e = d + pos;
            left = e[0] | (e[1] << 8);
            right = e[2] | (e[3] << 8);
            if (left == 0xFFFF) { sp--; continue; }
            if (s == 0) {
                st[sp - 1].state = 1;
                if (left && sp < 512) { st[sp].pos = left * 4; st[sp].state = 0; sp++; }
                continue;
            }
            if (s == 1) {
                st[sp - 1].state = 2;
                sector = e[4] | (e[5] << 8) | (e[6] << 16) | ((unsigned)e[7] << 24);
                size = e[8] | (e[9] << 8) | (e[10] << 16) | ((unsigned)e[11] << 24);
                attr = e[12];
                nl = e[13];
                memcpy(name, e + 14, nl);
                name[nl] = 0;
                snprintf(rel, sizeof rel, "%s%s", prefix, name);
                if (attr & 0x10) {
                    char sub[600];
                    snprintf(sub, sizeof sub, "%s/", rel);
                    walk(sector, size, 0, sub);
                } else {
                    int mi = manifest_find(rel);
                    if (mi >= 0 && (!g_hash_only || _stricmp(rel, "default.xbe") == 0)) {
                        LARGE_INTEGER p;
                        p.QuadPart = (LONGLONG)(g_base + (unsigned long long)sector * SECTOR);
                        SetFilePointerEx(g_img, p, NULL, FILE_BEGIN);
                        if (size != MANIFEST[mi].size) { g_err = 5; }
                        else if (!write_out(rel, g_img, size, !g_hash_only)) { g_err = 6; }
                        else if (!g_hash_only && !g_found_flag[mi]) { g_found_flag[mi] = 1; g_found++; }
                        else if (g_hash_only) g_found_flag[mi] = 1;
                    }
                }
                continue;
            }
            /* s == 2: right subtree */
            sp--;
            if (right && sp < 511) { st[sp].pos = right * 4; st[sp].state = 0; sp++; }
        }
    }
    free(d);
}

static int find_xdvdfs(unsigned long long *root_sector, unsigned *root_size)
{
    unsigned char v[24];
    size_t i;
    for (i = 0; i < sizeof XDVDFS_OFFSETS / sizeof *XDVDFS_OFFSETS; i++) {
        if (img_read(XDVDFS_OFFSETS[i] + 32 * SECTOR, v, 24) && memcmp(v, "MICROSOFT*XBOX*MEDIA", 20) == 0) {
            g_base = XDVDFS_OFFSETS[i];
            *root_sector = v[20] | (v[21] << 8) | (v[22] << 16) | ((unsigned)v[23] << 24);
            if (!img_read(g_base + 32 * SECTOR + 24, root_size, 4)) return 0;
            return 1;
        }
    }
    return 0;
}

/* ---- folder --------------------------------------------------------------- */
static int copy_folder(const WCHAR *root)
{
    int i;
    for (i = 0; i < MANIFEST_COUNT; i++) {
        WCHAR src[MAX_PATH], rel[MAX_PATH], *p;
        HANDLE in;
        LARGE_INTEGER sz;
        MultiByteToWideChar(CP_ACP, 0, MANIFEST[i].path, -1, rel, MAX_PATH);
        for (p = rel; *p; p++) if (*p == L'/') *p = L'\\';
        swprintf_s(src, MAX_PATH, L"%s\\%s", root, rel);
        in = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (in == INVALID_HANDLE_VALUE) continue;
        if (GetFileSizeEx(in, &sz) && (unsigned long long)sz.QuadPart == (g_xbe_size && !_stricmp(MANIFEST[i].path, "default.xbe") ? g_xbe_size : MANIFEST[i].size)) {
            if (!write_out(MANIFEST[i].path, in, (unsigned long long)sz.QuadPart, 1)) { CloseHandle(in); return 6; }
            g_found_flag[i] = 1; g_found++;
        }
        CloseHandle(in);
    }
    return 0;
}

/* the folder that holds default.xbe: the folder itself or one of its children */
static int find_root(const WCHAR *dir, WCHAR *root)
{
    WCHAR pat[MAX_PATH], t[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    swprintf_s(t, MAX_PATH, L"%s\\default.xbe", dir);
    if (GetFileAttributesW(t) != INVALID_FILE_ATTRIBUTES) { wcscpy_s(root, MAX_PATH, dir); return 1; }
    swprintf_s(pat, MAX_PATH, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.') {
            swprintf_s(t, MAX_PATH, L"%s\\%s\\default.xbe", dir, fd.cFileName);
            if (GetFileAttributesW(t) != INVALID_FILE_ATTRIBUTES) {
                swprintf_s(root, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
                FindClose(h);
                return 1;
            }
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return 0;
}

static int run_import(const WCHAR *source, const WCHAR *destination)
{
    DWORD attr;
    WCHAR root[MAX_PATH], t[MAX_PATH];
    int i, missing = 0;

    g_done = 0; g_found = 0; g_err = 0; g_hash_only = 0; g_base = 0;
    memset(g_found_flag, 0, sizeof g_found_flag);
    if (g_img != INVALID_HANDLE_VALUE) { CloseHandle(g_img); g_img = INVALID_HANDLE_VALUE; }
    /* absolute: SHCreateDirectoryEx (make_dirs_for) takes no relative path */
    if (!GetFullPathNameW(destination, MAX_PATH, g_dest, NULL))
        wcscpy_s(g_dest, MAX_PATH, destination);
    {
        size_t n = wcslen(g_dest);
        while (n > 3 && (g_dest[n - 1] == L'\\' || g_dest[n - 1] == L'/')) g_dest[--n] = 0;
    }
    attr = GetFileAttributesW(source);
    if (attr == INVALID_FILE_ATTRIBUTES) { printf("ERROR The disc image or folder was not found.\n"); return 2; }

    if (attr & FILE_ATTRIBUTE_DIRECTORY) {
        int r;
        if (!find_root(source, root)) { printf("ERROR default.xbe was not found in that folder.\n"); return 4; }
        swprintf_s(t, MAX_PATH, L"%s\\default.xbe", root);
        g_xbe_size = 0;
        if (!xbe_ok(t) && !xbe_updated(t, &g_xbe_size)) { printf("ERROR This is not the supported version of Counter-Strike (default.xbe differs).\n"); return 4; }
        r = copy_folder(root);
        if (r) { printf("ERROR Could not write to the install folder.\n"); return r; }
    } else {
        unsigned long long rs;
        unsigned rsz;
        g_img = CreateFileW(source, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (g_img == INVALID_HANDLE_VALUE) { printf("ERROR The disc image could not be opened.\n"); return 2; }
        if (!find_xdvdfs(&rs, &rsz)) { printf("ERROR This is not an Xbox disc image.\n"); return 3; }
        /* pass 1: default.xbe only, to check the version before copying the rest */
        g_hash_only = 1;
        walk(rs, rsz, 0, "");
        if (g_err == 6) { printf("ERROR Could not write to the install folder.\n"); return 6; }
        swprintf_s(t, MAX_PATH, L"%s\\default.xbe", g_dest);
        if (!g_found_flag[manifest_find("default.xbe")] || !xbe_ok(t)) {
            DeleteFileW(t);
            printf("ERROR This is not the supported version of Counter-Strike (default.xbe differs).\n");
            return 4;
        }
        g_err = 0; g_hash_only = 0;
        memset(g_found_flag, 0, sizeof g_found_flag);
        walk(rs, rsz, 0, "");
        if (g_err == 6) { printf("ERROR Could not write to the install folder.\n"); return 6; }
        if (g_err) { printf("ERROR The disc image is damaged or incomplete.\n"); return 5; }
        CloseHandle(g_img);
        g_img = INVALID_HANDLE_VALUE;
    }
    for (i = 0; i < MANIFEST_COUNT; i++)
        if (!g_found_flag[i]) { if (missing++ < 5) printf("MISSING %s\n", MANIFEST[i].path); }
    if (missing) { printf("ERROR %d game files are missing or the wrong size (bad or incomplete dump).\n", missing); return 5; }
    /* Empty folders the game looks in: nothing above creates them, and the disc image may not list them. */
    for (i = 0; i < MANIFEST_EMPTY_COUNT; i++) {
        WCHAR p[MAX_PATH];
        dest_path(MANIFEST_EMPTY_DIRS[i], p);
        if (SHCreateDirectoryExW(NULL, p, NULL) != ERROR_SUCCESS && GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) {
            printf("ERROR Could not write to the install folder.\n");
            return 6;
        }
    }
    {   /* the title update */
        WCHAR xbe[MAX_PATH], patch[MAX_PATH], *sl;
        int r;
        dest_path("default.xbe", xbe);
        GetModuleFileNameW(NULL, patch, MAX_PATH);
        sl = wcsrchr(patch, L'\\');
        if (sl) *(sl + 1) = 0;
        wcscat_s(patch, MAX_PATH, L"cs_tu.xbepatch");
        r = tu_apply_file(xbe, patch);
        if (r < 0) { printf("ERROR The title update could not be applied: %s.\n", tu_error_text(r)); return 7; }
    }
    printf("OK %u files\n", g_found);
    return 0;
}

/* Delete a folder tree (path without a trailing backslash). */
static void remove_tree(const WCHAR *dir)
{
    WCHAR buf[MAX_PATH + 2];
    SHFILEOPSTRUCTW op;
    size_t n = wcslen(dir);
    if (n == 0 || n >= MAX_PATH) return;
    memcpy(buf, dir, (n + 1) * sizeof(WCHAR));
    buf[n + 1] = 0;
    memset(&op, 0, sizeof op);
    op.wFunc = FO_DELETE; op.pFrom = buf;
    op.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    SHFileOperationW(&op);
}

static const char *why(int r)
{
    static const char *const T[8] = { "", "", "The disc image or folder could not be opened.", "That is not an Xbox disc image.",
        "That is not the supported version of Counter-Strike (Xbox, USA).", "The disc image is damaged or incomplete.",
        "The game files could not be written. Is the drive full?", "The title update could not be applied." };
    return r >= 0 && r < 8 ? T[r] : "";
}

/* Every file there with its size, and default.xbe the update's (or made so from the disc's). */
static int complete(const WCHAR *dir)
{
    WCHAR p[MAX_PATH], patch[MAX_PATH], *sl;
    int i;
    wcscpy_s(g_dest, MAX_PATH, dir);
    for (i = 0; i < MANIFEST_COUNT; i++) {
        WIN32_FILE_ATTRIBUTE_DATA a;
        dest_path(MANIFEST[i].path, p);
        if (!GetFileAttributesExW(p, GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
        if (((unsigned long long)a.nFileSizeHigh << 32 | a.nFileSizeLow) != MANIFEST[i].size &&
            _stricmp(MANIFEST[i].path, "default.xbe")) return 0;
    }
    dest_path("default.xbe", p);
    GetModuleFileNameW(NULL, patch, MAX_PATH);
    if ((sl = wcsrchr(patch, L'\\')) != NULL) sl[1] = 0;
    wcscat_s(patch, MAX_PATH, L"cs_tu.xbepatch");
    return tu_apply_file(p, patch) >= 0;
}

/* The launcher's tick "Hi-res textures" (--fetch-hd-textures): the pack goes in the data folder, which updates leave alone,
 * and what this step put there goes again with the tick off. port/src/texpack.c works in the current folder here: its names
 * are ASCII, the folder's may not be. */
int setup_stopped(void) { return 0; }                   /* the launcher ends the step and all it started */
int port_rmtree(const char *p)
{
    WCHAR w[MAX_PATH], full[MAX_PATH];
    DWORD n;
    if (!MultiByteToWideChar(CP_UTF8, 0, p, -1, w, MAX_PATH) || !(n = GetFullPathNameW(w, MAX_PATH, full, NULL)) || n >= MAX_PATH) return 1;
    if (GetFileAttributesW(full) != INVALID_FILE_ATTRIBUTES) remove_tree(full);
    return 0;
}
static void sdk_say(double at, const char *what) { printf("progress %.4f %s\n", at, what); fflush(stdout); }
static int sdk_textures(int want, double lo)
{
    static const char MARK[] = "texture_pack/recomplauncher.txt";
    const char *bad;
    FILE *f = NULL;
    if (!want) {
        port_rmtree("texture_download");
        if (GetFileAttributesA(MARK) != INVALID_FILE_ATTRIBUTES) port_rmtree("texture_pack");
        return 0;
    }
    bad = texpack_install(".", ".", "texture_download", sdk_say, lo, 0.99);
    if (!bad) {
        if (fopen_s(&f, MARK, "w") || fputs("Put here by the game's setup step. It is removed when Hi-res textures is turned off in RecompLauncher.\n", f) < 0) bad = "The texture pack could not be written.";
        if (f && fclose(f)) bad = "The texture pack could not be written.";
    }
    if (bad) { printf("%s\nThe game itself is ready. Set up again to try once more, or turn Hi-res textures off and set up again to play without them.\n", bad); return 10; }
    port_rmtree("texture_download");
    return 0;
}

static int sdk_prepare(const WCHAR *source, const WCHAR *destination, int hd)
{
    WCHAR dest[MAX_PATH], stage[MAX_PATH], backup[MAX_PATH], parent[MAX_PATH], data[MAX_PATH], from[MAX_PATH], *sl;
    DWORD n = GetFullPathNameW(destination, MAX_PATH, dest, NULL), attr;
    int r, had_old = 0, todo = 0;

    g_sdk = 1;
    while (n > 3 && (dest[n - 1] == L'\\' || dest[n - 1] == L'/')) dest[--n] = 0;
    if (!n || n >= MAX_PATH - 64) { printf("ERROR The game folder path is not usable.\n"); return 6; }
    swprintf_s(stage, MAX_PATH, L"%s.stage-%lu", dest, (unsigned long)GetCurrentProcessId());
    swprintf_s(backup, MAX_PATH, L"%s.old-%lu", dest, (unsigned long)GetCurrentProcessId());
    wcscpy_s(parent, MAX_PATH, dest);
    sl = wcsrchr(parent, L'\\');
    if (sl) { *sl = 0; SHCreateDirectoryExW(NULL, parent, NULL); }
    if (source && *source) {                         /* whole, before the current folder changes */
        DWORD k = GetFullPathNameW(source, MAX_PATH, from, NULL);
        if (k && k < MAX_PATH) source = from;
    }
    n = GetEnvironmentVariableW(L"RECOMPLAUNCHER_DATA", data, MAX_PATH);
    if (n >= MAX_PATH) n = 0;
    if (n && hd) SHCreateDirectoryExW(NULL, data, NULL);
    if (n && SetCurrentDirectoryW(data)) {
        if (hd) todo = !texpack_installed("."); else sdk_textures(0, 0);
    } else if (hd) { puts("RECOMPLAUNCHER_DATA is missing."); return 6; }
    if (todo) g_share = 0.2;
    if (complete(dest)) {
        if (!todo) { puts("progress 1 Already built"); return 0; }
        if ((r = sdk_textures(1, 0.02)) == 0) puts("progress 1 The hi-res textures are ready");
        return r;
    }
    if (!source || !*source) { puts("The game files are not complete. Choose your disc image or folder again."); return 2; }
    puts("progress 0.02 Checking your copy of the game");
    fflush(stdout);
    remove_tree(stage);                              /* left over from an interrupted run */
    r = run_import(source, stage);
    if (r) {
        remove_tree(stage);
        if (r < 6) printf("wrong-input game %s\n", why(r));
        puts(why(r));
        return r;
    }
    attr = GetFileAttributesW(dest);
    if (attr != INVALID_FILE_ATTRIBUTES) {
        if (!(attr & FILE_ATTRIBUTE_DIRECTORY) || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
            printf("ERROR The game folder is not a plain folder.\n"); remove_tree(stage); return 6;
        }
        if (!MoveFileW(dest, backup)) { printf("ERROR Could not replace the old game files.\n"); remove_tree(stage); return 6; }
        had_old = 1;
    }
    if (!MoveFileW(stage, dest)) {
        printf("ERROR Could not put the game files in place.\n");
        if (had_old) MoveFileW(backup, dest);
        remove_tree(stage);
        return 6;
    }
    if (had_old) remove_tree(backup);
    if (todo && (r = sdk_textures(1, 0.25)) != 0) return r;
    puts("progress 1 Game files are ready");
    fflush(stdout);
    return 0;
}

int wmain(int argc, wchar_t **argv)
{
    if (argc >= 2 && !wcscmp(argv[1], L"--prepare")) {
        const WCHAR *src = NULL, *out = NULL;
        int i, hd = 0;
        for (i = 2; i < argc; i++) {
            if (!wcsncmp(argv[i], L"--game=", 7)) src = argv[i] + 7;
            else if (!wcsncmp(argv[i], L"--out=", 6)) out = argv[i] + 6;
            else if (!wcscmp(argv[i], L"--fetch-hd-textures")) hd = 1;
        }
        if (!out || !*out) { puts("--out=<folder> is missing."); return 6; }
        return sdk_prepare(src, out, hd);
    }
    if (argc < 3) { printf("usage: cs_import <iso or folder> <dest folder> | --prepare [--game=<iso or folder>] --out=<dest folder>\n"); return 2; }
    return run_import(argv[1], argv[2]);
}
