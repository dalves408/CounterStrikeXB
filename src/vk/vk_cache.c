/* vk_cache.c - compiled shaders on disk, so a shader is translated once and not at every start of the game (it starts
 * again for each map). One file, <data>/vk_shaders.bin: records of a 32-byte key (a hash of the source) and the
 * compiled bytes, only ever added to; a record cut short by a crash ends the file. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vk_core.h"
#include "vk_host.h"

#define FILE_MAGIC "CSVKSH01"                    /* new when vk_hlsl.cpp's output changes */
typedef struct { unsigned char key[32]; uint32_t size, check; } Rec;
typedef struct { unsigned char key[32]; uint32_t size; void *bytes; } Ent;
static Ent *s_e;
static size_t s_n, s_cap;
static int s_open;
static char s_path[1024];
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;

static uint64_t fnv(uint64_t h, const void *p, size_t n)
{
    const unsigned char *b = (const unsigned char *)p;
    while (n--) h = (h ^ *b++) * 1099511628211ull;
    return h;
}
static uint32_t check(const void *p, size_t n) { uint64_t h = fnv(1469598103934665603ull, p, n); return (uint32_t)(h ^ h >> 32); }

static int keep(const unsigned char key[32], const void *bytes, uint32_t size)
{
    void *c = malloc(size);
    if (!c) return 0;
    if (s_n == s_cap) {
        size_t cap = s_cap ? s_cap * 2 : 128;
        Ent *e = (Ent *)realloc(s_e, cap * sizeof *e);
        if (!e) { free(c); return 0; }
        s_e = e; s_cap = cap;
    }
    memcpy(c, bytes, size);
    memcpy(s_e[s_n].key, key, 32); s_e[s_n].size = size; s_e[s_n].bytes = c;
    s_n++;
    return 1;
}
static void load(void)                           /* under the lock */
{
    const char *d = vkr_data_dir();
    char m[8];
    FILE *f;
    Rec r;
    long good = 0, end;
    if (s_open) return;
    s_open = 1;
    if (!d || !*d) return;
    snprintf(s_path, sizeof s_path, "%s/vk_shaders.bin", d);
    if ((f = fopen(s_path, "rb")) != NULL) {
        if (fread(m, 1, 8, f) == 8 && !memcmp(m, FILE_MAGIC, 8)) {
            good = 8;
            while (fread(&r, sizeof r, 1, f) == 1 && r.size && r.size < (4u << 20)) {
                void *b = malloc(r.size);
                int ok = b && fread(b, 1, r.size, f) == r.size && check(b, r.size) == r.check && keep(r.key, b, r.size);
                free(b);
                if (!ok) break;
                good += (long)(sizeof r + r.size);
            }
        }
        fseek(f, 0, SEEK_END); end = ftell(f);
        fclose(f);
        if (good == end) { fprintf(stderr, "[VKR] %zu shaders from the last run\n", s_n); return; }
    }
    if ((f = fopen(s_path, "wb")) != NULL) {     /* new, or its end is damaged: written again from what is whole */
        size_t i;
        fwrite(FILE_MAGIC, 1, 8, f);
        for (i = 0; i < s_n; i++) {
            memcpy(r.key, s_e[i].key, 32); r.size = s_e[i].size; r.check = check(s_e[i].bytes, r.size);
            fwrite(&r, sizeof r, 1, f); fwrite(s_e[i].bytes, 1, r.size, f);
        }
        fclose(f);
    } else s_path[0] = 0;
}

int vkr_cache_load_key(const unsigned char key[32], void **bytes, size_t *size)
{
    size_t i;
    int ok = 0;
    pthread_mutex_lock(&s_mx);
    load();
    for (i = 0; i < s_n; i++)
        if (!memcmp(s_e[i].key, key, 32)) {
            if ((*bytes = malloc(s_e[i].size)) != NULL) { memcpy(*bytes, s_e[i].bytes, s_e[i].size); *size = s_e[i].size; ok = 1; }
            break;
        }
    pthread_mutex_unlock(&s_mx);
    return ok;
}

VkrShader *vkr_shader_cached(const char *src, size_t len, const char *name, const char *entry, uint32_t stage)
{
    static const char *const target[VKD_STAGES] = { "vs_5_0", "gs_5_0", "ps_5_0", "cs_5_0" };
    unsigned char key[32];
    void *bytes = NULL;
    size_t size = 0;
    VkrShader *s = NULL;
    int i;
    for (i = 0; i < 4; i++) {
        uint64_t h = fnv(1469598103934665603ull + (uint64_t)i * 0x9E3779B97F4A7C15ull, target[stage], 7);
        h = fnv(h, entry, strlen(entry) + 1);
        h = fnv(h, src, len);
        memcpy(key + i * 8, &h, 8);
    }
    if (vkr_cache_load_key(key, &bytes, &size)) {
        const VkdShaderBlob *b = (const VkdShaderBlob *)bytes;
        if (size >= sizeof *b && b->magic == VKD_SHADER_MAGIC && sizeof *b + (size_t)b->nwords * 4 <= size) s = vkr_shader_spirv(b);
    }
    if (!s) {
        char *log = NULL;
        VkdShaderBlob *b = vkd_hlsl_compile(src, len, name, entry, target[stage], &log);
        if (!b) { fprintf(stderr, "[VKR] %s: %s\n", name, log ? log : "no shader"); free(log); free(bytes); return NULL; }
        free(log);
        if ((s = vkr_shader_spirv(b)) != NULL) {
            uint32_t n = (uint32_t)(sizeof *b + (size_t)b->nwords * 4);
            pthread_mutex_lock(&s_mx);
            if (keep(key, b, n) && s_path[0]) {
                FILE *f = fopen(s_path, "ab");
                if (f) {                         /* one write: the game may be ended at any moment */
                    char *w = (char *)malloc(sizeof(Rec) + n);
                    Rec r;
                    memcpy(r.key, key, 32); r.size = n; r.check = check(b, n);
                    if (w) { memcpy(w, &r, sizeof r); memcpy(w + sizeof r, b, n); fwrite(w, 1, sizeof r + n, f); free(w); }
                    fclose(f);
                }
            }
            pthread_mutex_unlock(&s_mx);
        }
        free(b);
    }
    free(bytes);
    if (s) { s->has_ckey = 1; memcpy(s->ckey, key, 32); }
    return s;
}
