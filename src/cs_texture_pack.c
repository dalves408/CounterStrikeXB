/* cs_texture_pack.c - the hi-res texture pack: which replacement a texture has, read in the background. */
#include <windows.h>
#include "cs_texture_pack.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#define PACK_PATH 2048
#define PACK_MAX_ENTRIES 32768
#define PACK_MAX_DIMENSION 8192
#define DDS_HEADER_BYTES 148

typedef struct {
    uint64_t hash;
    unsigned format, width, height;
    char file[320];
} PackEntry;

static PackEntry *entries;
static size_t count;
static char root[PACK_PATH];             /* UTF-8 */
static int initialized;
static unsigned loaded, rejected;

static int compare_entry(const void *first, const void *second)
{
    const PackEntry *a = first, *b = second;
    if (a->format != b->format) return (a->format > b->format) ? 1 : -1;
    if (a->width != b->width) return (a->width > b->width) ? 1 : -1;
    if (a->height != b->height) return (a->height > b->height) ? 1 : -1;
    return (a->hash > b->hash) - (a->hash < b->hash);
}

static int safe_file(const char *path)
{
    size_t length = strlen(path);
    if (length < 5 || path[0] == '/' || strstr(path, "..") ||
        strcmp(path + length - 4, ".dds") != 0) return 0;
    return strspn(path, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"
                        "._{}+-/") == length;
}

/* A file of the pack, by its name there (UTF-8, '/' between folders). */
static FILE *pack_open(const char *name)
{
    char path[PACK_PATH + 400];
    if (snprintf(path, sizeof path, "%s/%s", root, name) >= (int)sizeof path) return NULL;
#ifdef _WIN32
    {
        WCHAR wide[PACK_PATH + 400];
        return MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, PACK_PATH + 400) ? _wfopen(wide, L"rb") : NULL;
    }
#else
    return fopen(path, "rb");
#endif
}

/* The pack's folder: RECOMP_CS_TEXTURE_PACK ("0": none), else the one RecompLauncher's setup step put in its data folder, else
 * texture_pack beside the game. */
static int find_root(void)
{
#ifdef _WIN32
    WCHAR w[PACK_PATH], *slash;
    DWORD n = GetEnvironmentVariableW(L"RECOMP_CS_TEXTURE_PACK", w, PACK_PATH);
    if (n >= PACK_PATH || (n && wcscmp(w, L"0") == 0)) return 0;
    if (!n && (n = GetEnvironmentVariableW(L"RECOMPLAUNCHER_DATA", w, PACK_PATH)) != 0) {
        if (n >= PACK_PATH || wcscat_s(w, PACK_PATH, L"\\texture_pack") || GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES) n = 0;
    }
    if (!n) {
        n = GetModuleFileNameW(NULL, w, PACK_PATH);
        if (!n || n >= PACK_PATH || !(slash = wcsrchr(w, L'\\')) ||
            wcscpy_s(slash + 1, PACK_PATH - (size_t)(slash + 1 - w), L"texture_pack")) return 0;
    }
    return WideCharToMultiByte(CP_UTF8, 0, w, -1, root, sizeof root, NULL, NULL) != 0;
#else
    const char *e = getenv("RECOMP_CS_TEXTURE_PACK");
    char *slash;
    if (e && *e) return strcmp(e, "0") != 0 && snprintf(root, sizeof root, "%s", e) < (int)sizeof root;
    if ((e = getenv("RECOMPLAUNCHER_DATA")) != NULL && *e && snprintf(root, sizeof root, "%s/texture_pack", e) < (int)sizeof root && !access(root, R_OK)) return 1;
    if (!GetModuleFileNameA(NULL, root, sizeof root - 16)) return 0;
    for (slash = root; *slash; slash++) if (*slash == '\\') *slash = '/';
    if (!(slash = strrchr(root, '/'))) return 0;
    strcpy(slash + 1, "texture_pack");
    return 1;
#endif
}

static void initialize(void)
{
    char row[512];
    FILE *file;
    PackEntry *pack;
    size_t used = 0;

    initialized = 1;
    if (!find_root() || !(file = pack_open("index.tsv"))) return;

    if (!fgets(row, sizeof row, file) ||
        (strcmp(row, "CSXB-DDS-1\n") && strcmp(row, "CSXB-DDS-1\r\n"))) {
        fclose(file);
        fprintf(stderr, "[CS DDS] Unsupported texture index format\n");
        return;
    }
    pack = malloc(PACK_MAX_ENTRIES * sizeof *pack);
    if (!pack) { fclose(file); return; }
    while (fgets(row, sizeof row, file)) {
        PackEntry *entry;
        unsigned long long hash;
        char extra;
        if (used == PACK_MAX_ENTRIES || !strchr(row, '\n')) break;
        entry = &pack[used];
        if (sscanf(row, "%x %u %u %16llx %319s %c", &entry->format,
                   &entry->width, &entry->height, &hash, entry->file, &extra) != 5 ||
            entry->format > CS_PACK_DECODED_BGRA || !entry->width || !entry->height ||
            entry->width > PACK_MAX_DIMENSION / 4 || entry->height > PACK_MAX_DIMENSION / 4 ||
            !safe_file(entry->file)) break;
        entry->hash = hash;
        ++used;
    }
    if (!feof(file) || ferror(file)) {
        fprintf(stderr, "[CS DDS] Invalid texture index\n");
        free(pack);
        fclose(file);
        return;
    }
    fclose(file);
    if (!used) { free(pack); return; }
    qsort(pack, used, sizeof *pack, compare_entry);
    for (size_t i = 1; i < used; ++i) {
        if (!compare_entry(&pack[i - 1], &pack[i])) {
            fprintf(stderr, "[CS DDS] Duplicate texture key in index\n");
            free(pack);
            return;
        }
    }
    entries = pack;
    count = used;
    fprintf(stderr, "[CS DDS] Indexed %zu replacement keys\n", count);
}

int cs_pack_enabled(void)
{
    if (!initialized) initialize();
    return count != 0;
}

/* Match the CRC-32/Adler-32 pair emitted by index_texture_pack.py. This runs
 * when a guest texture enters or changes in the renderer's existing cache. */
static uint64_t content_key(const uint8_t *data, size_t length)
{
    static uint32_t table[256];
    static int ready;
    uint32_t crc = 0xffffffffu, a = 1, b = 0;
    if (!ready) {
        for (unsigned i = 0; i < 256; ++i) {
            uint32_t value = i;
            for (unsigned n = 0; n < 8; ++n)
                value = (value >> 1) ^ (0xedb88320u & (0u - (value & 1)));
            table[i] = value;
        }
        ready = 1;
    }
    while (length) {
        /* 5552 is the largest chunk that keeps the Adler sums in uint32_t. */
        size_t chunk = length < 5552 ? length : 5552;
        for (size_t i = 0; i < chunk; ++i) {
            uint8_t value = *data++;
            crc = (crc >> 8) ^ table[(crc ^ value) & 255];
            a += value;
            b += a;
        }
        a %= 65521;
        b %= 65521;
        length -= chunk;
    }
    return ((uint64_t)(crc ^ 0xffffffffu) << 32) | ((uint64_t)b << 16) | a;
}

static uint32_t read32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int load_bc7(const PackEntry *entry, CsPackImage *im)
{
    FILE *file;
    uint8_t header[DDS_HEADER_BYTES];
    unsigned w, h, expected_mips = 1;
    size_t size = 0;

    memset(im, 0, sizeof *im);
    if (!(file = pack_open(entry->file))) return 0;
    if (fread(header, 1, sizeof header, file) != sizeof header ||
        memcmp(header, "DDS ", 4) || read32(header + 4) != 124 ||
        read32(header + 76) != 32 || memcmp(header + 84, "DX10", 4) ||
        read32(header + 128) != 98 /* DXGI_FORMAT_BC7_UNORM */ ||
        read32(header + 132) != 3 /* a 2D texture */ ||
        read32(header + 136) != 0 || read32(header + 140) != 1) {
        fclose(file);
        return 0;
    }
    w = im->width = read32(header + 16);
    h = im->height = read32(header + 12);
    im->levels = read32(header + 28);
    if (w != entry->width * 4 || h != entry->height * 4) { fclose(file); return 0; }
    for (unsigned longest = w > h ? w : h; longest > 1; longest >>= 1) ++expected_mips;
    if (im->levels != expected_mips || im->levels > CS_PACK_MAX_MIPS) { fclose(file); return 0; }
    for (unsigned i = 0; i < im->levels; ++i) {
        im->offset[i] = size;
        im->pitch[i] = ((w + 3) / 4) * 16;
        size += (size_t)im->pitch[i] * ((h + 3) / 4);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    im->bytes = size;
    if (!(im->data = malloc(size))) { fclose(file); return 0; }
    if (fread(im->data, 1, size, file) != size || fgetc(file) != EOF || ferror(file)) {
        free(im->data);
        im->data = NULL;
        fclose(file);
        return 0;
    }
    fclose(file);
    return 1;
}

int cs_pack_source_format(unsigned color)
{
    switch (color) {
    case 0x06: case 0x07: case 0x0c: case 0x0e: case 0x0f: case 0x3a: case 0x3c: return 1;
    default: return 0;
    }
}

/* ---- background loading ------------------------------------------------------
 * A replacement is several MB read from disk; loading it on the renderer's
 * thread the first time a texture shows up was a hitch each time, mid-match.
 * Now the renderer asks for it (cs_pack_request), keeps drawing the original,
 * and swaps the replacement in once this thread has it (cs_pack_take). A
 * renderer that can (Direct3D 11) has its texture made here too. */
typedef struct {
    volatile LONG state;            /* JOB_IDLE / QUEUED / READY / FAILED */
    CsPackImage im;
} PackJob;
enum { JOB_IDLE, JOB_QUEUED, JOB_READY, JOB_FAILED };
#define JOB_QUEUE 4096
static PackJob *jobs;
static int job_queue[JOB_QUEUE];
static unsigned job_head, job_tail;
static CRITICAL_SECTION job_lock;
static HANDLE job_wake;
static void *(*job_make)(const CsPackImage *);
static void (*job_free)(void *);

void cs_pack_maker(void *(*make)(const CsPackImage *), void (*drop)(void *)) { job_make = make; job_free = drop; }

static DWORD WINAPI job_thread(LPVOID unused)
{
    (void)unused;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        int id = -1;
        EnterCriticalSection(&job_lock);
        if (job_head != job_tail) id = job_queue[job_tail++ % JOB_QUEUE];
        LeaveCriticalSection(&job_lock);
        if (id < 0) { WaitForSingleObject(job_wake, INFINITE); continue; }
        {
            PackJob *j = &jobs[id];
            CsPackImage im;
            int ok = load_bc7(&entries[id], &im);
            if (ok && job_make) {
                im.made = job_make(&im);
                free(im.data);
                im.data = NULL;
                ok = im.made != NULL;
            }
            if (ok) {
                j->im = im;
                InterlockedExchange(&j->state, JOB_READY);
                if (loaded++ < 16 || getenv("RECOMP_CS_TEXTURE_PACK_LOG"))
                    fprintf(stderr, "[CS DDS] Loaded %s (%ux%u -> %ux%u)\n", entries[id].file,
                            entries[id].width, entries[id].height, entries[id].width * 4, entries[id].height * 4);
            } else {
                InterlockedExchange(&j->state, JOB_FAILED);
                if (rejected++ < 8) fprintf(stderr, "[CS DDS] Using original for %s\n", entries[id].file);
            }
        }
    }
}

int cs_pack_request(unsigned format, unsigned width, unsigned height, const void *pixels, size_t length)
{
    PackEntry key = {0};
    const PackEntry *entry;
    int id;
    if (!cs_pack_enabled()) return 0;
    key.format = format;
    key.width = width;
    key.height = height;
    key.hash = content_key(pixels, length);
    entry = bsearch(&key, entries, count, sizeof *entries, compare_entry);
    if (!entry) return 0;
    if (!jobs) {
        HANDLE t;
        jobs = (PackJob *)calloc(count, sizeof *jobs);
        if (!jobs) return 0;
        InitializeCriticalSection(&job_lock);
        job_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
        t = CreateThread(NULL, 0, job_thread, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    id = (int)(entry - entries);
    if (InterlockedCompareExchange(&jobs[id].state, JOB_QUEUED, JOB_IDLE) == JOB_IDLE) {
        EnterCriticalSection(&job_lock);
        if (job_head - job_tail < JOB_QUEUE) job_queue[job_head++ % JOB_QUEUE] = id;
        else InterlockedExchange(&jobs[id].state, JOB_IDLE);     /* full: asked again at a later bind */
        LeaveCriticalSection(&job_lock);
        SetEvent(job_wake);
    }
    return id + 1;
}

int cs_pack_take(int request, size_t byte_limit, CsPackImage *out)
{
    PackJob *j;
    if (request <= 0 || !jobs || request > (int)count) return -1;
    j = &jobs[request - 1];
    switch (j->state) {
    case JOB_QUEUED: return 0;
    case JOB_READY:
        if (j->im.bytes > byte_limit) return -1;       /* stays loaded until the budget allows it */
        *out = j->im;
        memset(&j->im, 0, sizeof j->im);
        InterlockedExchange(&j->state, JOB_IDLE);
        return 1;
    case JOB_IDLE: return -1;                           /* taken by another texture with the same content */
    default: return -1;
    }
}

void cs_pack_drop(void)
{
    unsigned i;
    if (!jobs) return;
    for (i = 0; i < count; i++)
        if (jobs[i].state == JOB_READY) {
            free(jobs[i].im.data);
            if (jobs[i].im.made && job_free) job_free(jobs[i].im.made);
            memset(&jobs[i].im, 0, sizeof jobs[i].im);
            InterlockedExchange(&jobs[i].state, JOB_IDLE);
        }
}
