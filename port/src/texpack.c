/* texpack.c - the hi-res texture pack, for Setup on Linux and for RecompLauncher's setup step on both systems
 * (--fetch-hd-textures; on Windows in cs_import.exe): its parts from a folder of the player's, or downloaded with the system's
 * curl (what came stays, so a broken download goes on where it was), each checked against its pinned SHA-256, unpacked
 * and moved into place as texture_pack. The parts are 7z archives of solid LZMA2 blocks (scripts/build_texture_payload.py);
 * a block is decoded as a stream straight into its files. LZMA SDK: third_party/lzma (public domain). From the Halo 2
 * recompilation's installer. */
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <io.h>
#define mkdir(p, mode) _mkdir(p)
#define unlink _unlink
#define fseeko _fseeki64
#define off_t long long
#define usleep(us) Sleep((us) / 1000)
typedef struct _stati64 Stat;
#define stat_of _stati64
static int move(const char *a, const char *b)   /* a virus scanner may hold a file that was just written */
{
    int i;
    for (i = 0; i < 20; i++) { if (MoveFileExA(a, b, 0)) return 0; Sleep(250); }
    return 1;
}
#else
#include <signal.h>
#include <spawn.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>
typedef struct stat Stat;
#define stat_of stat
#define move rename
extern char **environ;
#endif
#include "7z.h"
#include "7zAlloc.h"
#include "7zCrc.h"
#include "7zFile.h"
#include "Lzma2Dec.h"
#include "sha256.h"
#include "setup.h"
#include "texture_parts.h"

extern int port_rmtree(const char *p);
#define PARTS ((int)(sizeof TEXTURE_PART / sizeof *TEXTURE_PART))
#define IN_BUF (1 << 20)
#define OUT_BUF (4 << 20)
static const ISzAlloc A = { SzAlloc, SzFree };
static const char *s_err;
static setup_say s_say;
static double s_lo, s_hi;                       /* this step's part of the whole progress */
static unsigned long long s_of, s_got;
static void tick(const char *what) { s_say(s_lo + (s_hi - s_lo) * (s_of ? (double)s_got / (double)s_of : 0), what); }

/* ---- unpacking ---- */
typedef struct { const CSzArEx *db; const char *dest; UInt32 file, end; FILE *f; UInt64 left; UInt32 crc; } Writer;

static int name_of(const CSzArEx *db, UInt32 i, const char *dest, char *out, size_t cap)
{
    UInt16 n[512];
    char *p;
    size_t k, o;
    if (SzArEx_GetFileNameUtf16(db, i, NULL) > 512) return 0;
    SzArEx_GetFileNameUtf16(db, i, n);
    o = (size_t)snprintf(out, cap, "%s/", dest);
    for (k = 0; n[k] && o + 1 < cap; k++) { char c = n[k] == '\\' ? '/' : (char)n[k]; if (n[k] > 126 || n[k] < 32) return 0; out[o++] = c; }
    out[o] = 0;
    p = out + strlen(dest) + 1;
    if (!*p || *p == '/' || !strncmp(p, "../", 3) || strstr(p, "/../") || (strlen(p) >= 3 && !strcmp(p + strlen(p) - 3, "/.."))) return 0;
    for (p = strchr(p, '/'); p; p = strchr(p + 1, '/')) { *p = 0; mkdir(out, 0755); *p = '/'; }
    return 1;
}
static int next_file(Writer *w)
{
    char p[2048];
    for (; w->file < w->end; w->file++) {
        if (!name_of(w->db, w->file, w->dest, p, sizeof p)) { s_err = "The texture pack holds an unsafe file name."; return 0; }
        if (SzArEx_IsDir(w->db, w->file)) { mkdir(p, 0755); continue; }
        if (!(w->f = (fopen)(p, "wb"))) { s_err = "A texture file could not be written."; return 0; }
        w->left = SzArEx_GetFileSize(w->db, w->file); w->crc = CRC_INIT_VAL;
        if (w->left) return 1;
        fclose(w->f); w->f = NULL;
    }
    return 1;
}
static int put(Writer *w, const Byte *p, size_t n)
{
    while (n) {
        size_t k;
        if (!w->f && (!next_file(w) || !w->f)) { if (!s_err) s_err = "The texture pack holds more data than its files."; return 0; }
        k = w->left < n ? (size_t)w->left : n;
        if (fwrite(p, 1, k, w->f) != k) { s_err = "A texture file could not be written. Is the drive full?"; return 0; }
        w->crc = CrcUpdate(w->crc, p, k); w->left -= k; p += k; n -= k; s_got += k;
        if (w->left) continue;
        k = (size_t)fclose(w->f); w->f = NULL;
        if (k) { s_err = "A texture file could not be written. Is the drive full?"; return 0; }
        if (SzBitWithVals_Check(&w->db->CRCs, w->file) && CRC_GET_DIGEST(w->crc) != w->db->CRCs.Vals[w->file]) { s_err = "A texture file failed its check."; return 0; }
        w->file++;
    }
    return 1;
}
static int block(const CSzArEx *db, UInt32 f, FILE *arc, const char *dest, Byte *in, Byte *out)
{
    const CSzAr *p = &db->db;
    const Byte *data = p->CodersData + p->FoCodersOffsets[f];
    CSzData sd = { data, p->FoCodersOffsets[f + 1] - p->FoCodersOffsets[f] };
    CSzFolder fo;
    CLzma2Dec dec;
    Writer w;
    UInt64 at = p->PackPositions[p->FoStartPackStreamIndex[f]], pack = p->PackPositions[p->FoStartPackStreamIndex[f] + 1] - at, left = SzAr_GetFolderUnpackSize(p, f);
    SizeT ip = 0, il = 0;
    int ok = 0;
    if (SzGetNextFolderItem(&fo, &sd) != SZ_OK || fo.NumCoders != 1 || fo.NumPackStreams != 1 || fo.Coders[0].MethodID != 0x21 || fo.Coders[0].PropsSize != 1) { s_err = "The texture pack uses a compression this program does not read."; return 0; }
    memset(&w, 0, sizeof w); w.db = db; w.dest = dest; w.file = db->FolderToFile[f]; w.end = db->FolderToFile[f + 1];
    if (fseeko(arc, (off_t)(db->dataPos + at), SEEK_SET)) { s_err = "The texture archive could not be read."; return 0; }
    Lzma2Dec_Construct(&dec);
    if (Lzma2Dec_Allocate(&dec, data[fo.Coders[0].PropsOffset], &A) != SZ_OK) { s_err = "Not enough memory to unpack the texture pack."; return 0; }
    Lzma2Dec_Init(&dec);
    while (left) {
        SizeT ol = left < OUT_BUF ? (SizeT)left : OUT_BUF, used;
        ELzmaStatus st;
        if (setup_stopped()) { s_err = "Stopped."; goto out; }
        if (ip == il && pack) { il = fread(in, 1, pack < IN_BUF ? (size_t)pack : IN_BUF, arc); ip = 0; pack -= il; if (!il) { s_err = "The texture archive could not be read."; goto out; } }
        used = il - ip;
        if (Lzma2Dec_DecodeToBuf(&dec, out, &ol, in + ip, &used, LZMA_FINISH_ANY, &st) != SZ_OK || (!ol && !used && ip == il && !pack)) { s_err = "The texture archive is damaged."; goto out; }
        ip += used; left -= ol;
        if (ol && !put(&w, out, ol)) goto out;
        tick("Unpacking the hi-res textures");
    }
    ok = !w.f && next_file(&w) && !w.f && w.file == w.end;
    if (!ok && !s_err) s_err = "The texture archive is cut short.";
out:
    if (w.f) fclose(w.f);
    Lzma2Dec_Free(&dec, &A);
    return ok;
}
static int unpack(const char *arc, const char *dest)
{
    CFileInStream in;
    CLookToRead2 look;
    CSzArEx db;
    FILE *f = (fopen)(arc, "rb");
    Byte *ib = (Byte *)malloc(IN_BUF), *ob = (Byte *)malloc(OUT_BUF);
    UInt32 i;
    int ok = 0;
    CrcGenerateTable();
    if (InFile_Open(&in.file, arc)) { if (f) fclose(f); free(ib); free(ob); s_err = "The texture archive could not be opened."; return 0; }
    FileInStream_CreateVTable(&in); LookToRead2_CreateVTable(&look, False);
    look.buf = (Byte *)malloc(1 << 18); look.bufSize = 1 << 18; look.realStream = &in.vt; LookToRead2_INIT(&look);
    SzArEx_Init(&db);
    if (!f || !ib || !ob || !look.buf || SzArEx_Open(&db, &look.vt, &A, &A) != SZ_OK) s_err = "The texture archive is damaged.";
    else { for (i = 0, ok = 1; ok && i < db.db.NumFolders; i++) ok = block(&db, i, f, dest, ib, ob); }
    SzArEx_Free(&db, &A);
    free(look.buf); free(ib); free(ob); File_Close(&in.file); if (f) fclose(f);
    return ok;
}

/* ---- the parts ---- */
static unsigned long long size_of(const char *p) { Stat s; return stat_of(p, &s) ? 0 : (unsigned long long)s.st_size; }
static int right(const char *p, int i)
{
    static unsigned char b[1 << 20];
    Sha sha = SHA_START; char hex[65]; size_t k; FILE *f;
    if (size_of(p) != TEXTURE_PART[i].bytes || !(f = (fopen)(p, "rb"))) return 0;
    while ((k = fread(b, 1, sizeof b, f)) > 0) { if (setup_stopped()) { fclose(f); return 0; } sha_add(&sha, b, k); }
    fclose(f); sha_hex(&sha, hex);
    return !strcmp(hex, TEXTURE_PART[i].sha256);
}
#ifdef _WIN32
static int fetch(int i, const char *to)         /* curl.exe is part of Windows 10 and 11 */
{
    char exe[MAX_PATH], line[1600];
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    unsigned long long base = s_got;
    UINT n = GetSystemDirectoryA(exe, sizeof exe - 16);
    if (!n || n >= sizeof exe - 16) return 0;
    strcat(exe, "\\curl.exe");
    snprintf(line, sizeof line, "curl -q -fL -C - --connect-timeout 30 --speed-limit 1000 --speed-time 60 --retry 5 --retry-delay 3 -s -S -o \"%s\" \"%s%s\"", to, TEXTURE_URL, TEXTURE_PART[i].name);
    if (!CreateProcessA(exe, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) { s_err = "The texture pack needs Windows' own curl.exe to be downloaded."; return 0; }
    CloseHandle(pi.hThread);
    while (WaitForSingleObject(pi.hProcess, 300) == WAIT_TIMEOUT) { s_got = base + size_of(to); tick("Downloading the hi-res textures"); }
    GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess);
    s_got = base;
    if (code) { s_err = "The hi-res textures could not be downloaded. What has come is kept: the next try goes on from there."; return 0; }
    return 1;
}
static unsigned long long room(const char *dir) { ULARGE_INTEGER f; return GetDiskFreeSpaceExA(dir, &f, NULL, NULL) ? f.QuadPart : ~0ull; }
#else
static unsigned long long room(const char *dir) { struct statvfs v; return statvfs(dir, &v) ? ~0ull : (unsigned long long)v.f_bavail * v.f_frsize; }
static int fetch(int i, const char *to)
{
    char url[600];
    char *v[] = { "curl", "-q", "-fL", "-C", "-", "--connect-timeout", "30", "--speed-limit", "1000", "--speed-time", "60", "--retry", "5", "--retry-delay", "3", "-s", "-S", "-o", (char *)to, url, NULL };
    pid_t pid;
    int st;
    unsigned long long base = s_got;
    snprintf(url, sizeof url, "%s%s", TEXTURE_URL, TEXTURE_PART[i].name);
    if (posix_spawnp(&pid, "curl", NULL, NULL, v, environ)) { s_err = "The texture pack needs the program \"curl\" to be downloaded."; return 0; }
    while (waitpid(pid, &st, WNOHANG) == 0) {
        if (setup_stopped()) { kill(pid, SIGTERM); waitpid(pid, &st, 0); s_err = "Stopped."; return 0; }
        s_got = base + size_of(to); tick("Downloading the hi-res textures"); usleep(300000);
    }
    s_got = base;
    if (!WIFEXITED(st) || WEXITSTATUS(st)) { s_err = "The hi-res textures could not be downloaded. What has come is kept: the next try goes on from there."; return 0; }
    return 1;
}
#endif

int texpack_installed(const char *base)
{
    char p[1300], h[80] = ""; FILE *f;
    snprintf(p, sizeof p, "%s/texture_pack/cs-addon-complete.txt", base);
    if ((f = (fopen)(p, "r"))) { if (!fgets(h, sizeof h, f)) h[0] = 0; fclose(f); }
    return !strncmp(h, TEXTURE_MANIFEST, 64);
}

/* base: where texture_pack goes; beside: a folder that may hold the parts already; down: where downloads are kept until they
 * are unpacked. NULL, or why not. */
const char *texpack_install(const char *base, const char *beside, const char *down, setup_say say, double lo, double hi)
{
    char part[PARTS][1300], own[PARTS], stage[1200], p[1400], q[1400];
    unsigned long long need = TEXTURE_UNPACKED + (100ull << 20), have;
    int i;
    FILE *f;
    s_err = NULL; s_say = say; s_lo = lo; s_hi = lo + (hi - lo) * 0.6; s_of = TEXTURE_BYTES; s_got = 0;
    snprintf(stage, sizeof stage, "%s/texture_pack.stage", base);
    port_rmtree(stage);
    mkdir(down, 0755);
    for (i = 0; i < PARTS; i++) {
        snprintf(p, sizeof p, "%s/%s", beside, TEXTURE_PART[i].name);
        if (size_of(p) == TEXTURE_PART[i].bytes) continue;
        snprintf(p, sizeof p, "%s/%s", down, TEXTURE_PART[i].name);
        have = size_of(p);
        if (have < TEXTURE_PART[i].bytes) need += TEXTURE_PART[i].bytes - have;
    }
    if (room(base) < need) {
        static char msg[160];
        snprintf(msg, sizeof msg, "There is not enough room for the hi-res textures: %.1f GB must be free while they are put in.", (double)need / 1e9);
        return msg;
    }
    for (i = 0; i < PARTS; i++) {
        snprintf(part[i], sizeof part[i], "%s/%s", beside, TEXTURE_PART[i].name); own[i] = 0;
        tick("Checking the hi-res textures");
        if (!right(part[i], i)) {
            snprintf(part[i], sizeof part[i], "%s/%s", down, TEXTURE_PART[i].name); own[i] = 1;
            if (size_of(part[i]) > TEXTURE_PART[i].bytes) unlink(part[i]);
            if (!right(part[i], i)) {
                if (size_of(part[i]) == TEXTURE_PART[i].bytes) unlink(part[i]);
                if (setup_stopped()) return "Stopped.";
                if (!fetch(i, part[i])) return s_err;
                tick("Checking the hi-res textures");
                if (!right(part[i], i)) { unlink(part[i]); return setup_stopped() ? "Stopped." : "A part of the texture pack is not as it should be. Try again."; }
            }
        }
        s_got += TEXTURE_PART[i].bytes;
    }
    s_lo = s_hi; s_hi = hi; s_of = TEXTURE_UNPACKED; s_got = 0;
    mkdir(stage, 0755);
    for (i = 0; i < PARTS; i++) {
        if (!unpack(part[i], stage)) { port_rmtree(stage); return s_err; }
        if (own[i]) unlink(part[i]);            /* its files are there now: the archive is not kept */
    }
    snprintf(p, sizeof p, "%s/texture_pack/cs-addon-complete.txt", stage);
    if (!(f = (fopen)(p, "w")) || fputs(TEXTURE_MANIFEST, f) < 0 || fclose(f)) { port_rmtree(stage); return "The texture pack could not be written."; }
    snprintf(p, sizeof p, "%s/texture_pack", base); port_rmtree(p);
    snprintf(q, sizeof q, "%s/texture_pack", stage);
    if (move(q, p)) { port_rmtree(stage); return "The texture pack could not be put in place."; }
    port_rmtree(stage);
    return NULL;
}
