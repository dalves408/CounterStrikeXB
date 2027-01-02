/* cs_borders.c -- the border pictures there are (see cs_borders.h). The ones that come with the game are in
 * cs_options.json as the option's choices, their files in "borders" beside the program (Linux: in the AppImage, Android:
 * in the app). The player's own are found in the player's folder and join those choices; one with the name of one of the
 * game's takes its place. Choices are only ever added while a program runs, so a value keeps its meaning. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cs_options.h"
#include "cs_borders.h"
#include "cs_lang.h"
#ifndef _WIN32
#include <SDL3/SDL.h>
#endif

#define MAX_BORDERS 200
#define NAME_MAX_LEN 60
static CsChoice s_choice[MAX_BORDERS];
static char *s_own[MAX_BORDERS];                        /* the player's file for it */
static const char *const EXT[] = { ".png", ".jpg", ".jpeg", ".bmp" };

static CsOption *option(void)
{
    static CsOption *o;
    int i;
    for (i = 0; !o && i < cs_option_count; i++) if (cs_option_is(&cs_options[i], "border")) o = &cs_options[i];
    return o;
}
static int by_name(const void *a, const void *b) { return _stricmp(*(char *const *)a, *(char *const *)b); }
static int picture(const char *file, char *name)        /* a picture's file name; its name without the ending */
{
    const char *e = strrchr(file, '.');
    size_t n = e ? (size_t)(e - file) : 0;
    int i;
    for (i = 0; n && i < 4; i++) if (!_stricmp(e, EXT[i])) break;
    if (!n || i == 4 || n > NAME_MAX_LEN || strpbrk(file, "?;=\"'") || file[0] == ' ' || e[-1] == ' ') return 0;     /* settings.ini could not hold it */
    memcpy(name, file, n); name[n] = 0;
    return _stricmp(name, "off") != 0;
}

void cs_borders_scan(void)
{
    static volatile LONG busy;
    char pat[MAX_PATH], name[NAME_MAX_LEN + 1], *got[MAX_BORDERS];
    WIN32_FIND_DATAA fd;
    CsOption *o = option();
    HANDLE h;
    int i, k, n = 0;
    if (!o || InterlockedCompareExchange(&busy, 1, 0)) return;
    if (o->choice != s_choice) { memcpy(s_choice, o->choice, sizeof s_choice[0] * (size_t)o->n); o->choice = s_choice; }
    if (cs_settings_path("borders", pat, sizeof pat - 4, 0)) {
        strcat(pat, "/*");
        if ((h = FindFirstFileA(pat, &fd)) != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n < MAX_BORDERS && picture(fd.cFileName, name)) got[n++] = _strdup(fd.cFileName);
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
    }
    qsort(got, (size_t)n, sizeof got[0], by_name);
    for (i = 0; i < n; i++) {
        picture(got[i], name);
        for (k = 1; k < o->n && _stricmp(s_choice[k].ini, name); k++) ;
        if (k < o->n) { if (!s_own[k]) s_own[k] = got[i]; else free(got[i]); continue; }
        if (k == MAX_BORDERS) { free(got[i]); continue; }
        s_own[k] = got[i];
        s_choice[k].value = k; s_choice[k].text = s_choice[k].ini = _strdup(name);
        o->n = k + 1;                                   /* last: another thread may be reading */
    }
    InterlockedExchange(&busy, 0);
}

static unsigned char *whole(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    unsigned char *d = NULL;
    long n;
    if (!f) return NULL;
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) > 0 && n < 100 << 20 && !fseek(f, 0, SEEK_SET) && (d = (unsigned char *)malloc((size_t)n + 1)) != NULL) {
        if (fread(d, 1, (size_t)n, f) != (size_t)n) { free(d); d = NULL; } else { d[n] = 0; *size = (size_t)n; }
    }
    fclose(f);
    return d;
}
static unsigned char *shipped(const char *file, size_t *size)
{
    char p[MAX_PATH + 300], *s;
#ifdef __ANDROID__                                      /* in the app itself: SDL looks there for a path like this one */
    void *a;
    unsigned char *d = NULL;
    snprintf(p, sizeof p, "borders/%s", file);
    if ((a = SDL_LoadFile(p, size)) != NULL) { if ((d = (unsigned char *)malloc(*size + 1)) != NULL) { memcpy(d, a, *size); d[*size] = 0; } SDL_free(a); }
    return d;
#else
    const char *a = getenv("APPDIR");
    unsigned char *d;
    if (a) { snprintf(p, sizeof p, "%s/usr/share/counterstrikexb/borders/%s", a, file); if ((d = whole(p, size)) != NULL) return d; }
    GetModuleFileNameA(NULL, p, MAX_PATH);
    for (s = p; *s; s++) if (*s == '\\') *s = '/';
    if (!(s = strrchr(p, '/'))) return NULL;
    snprintf(s + 1, sizeof p - (size_t)(s + 1 - p), "borders/%s", file);
    return whole(p, size);
#endif
}

int cs_borders_own(const char *name, const char *ext, char *out, unsigned n)
{
    CsOption *o = option();
    char rel[300], *e;
    int k;
    for (k = 1; o && k < o->n && k < MAX_BORDERS; k++) {
        if (_stricmp(o->choice[k].ini, name) || !s_own[k]) continue;
        snprintf(rel, sizeof rel - 8, "borders/%s", s_own[k]);
        if (ext && (e = strrchr(rel, '.')) != NULL) strcpy(e, ext);
        return cs_settings_path(rel, out, n, 0);
    }
    return 0;
}

unsigned char *cs_borders_file(const char *name, const char *ext, size_t *size)
{
    char p[MAX_PATH + 300];
    unsigned char *d = NULL;
    int i;
    if (cs_borders_own(name, ext, p, sizeof p)) {
        d = whole(p, size);
        if (d || GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) return d;
        if (ext && cs_borders_own(name, NULL, p, sizeof p) && GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) return NULL;     /* their picture, no .ini */
    }
    for (i = 0; !d && i < (ext ? 1 : 2); i++) { snprintf(p, sizeof p, "%s%s", name, ext ? ext : EXT[i]); d = shipped(p, size); }
    return d;
}

int cs_borders_folder(char *out, unsigned n)
{
    static const char *const PUT[] = { "README.txt", "example/My border.png", "example/My border.ini" };
    char p[MAX_PATH], d[MAX_PATH];
    int i;
    if (!cs_settings_path("borders", d, sizeof d, 1)) return 0;
    CreateDirectoryA(d, NULL);
    if (GetFileAttributesA(d) == INVALID_FILE_ATTRIBUTES) return 0;
    snprintf(out, n, "%s", d);
    for (i = 0; i < 3; i++) {
        size_t size;
        unsigned char *b;
        FILE *f;
        if (i == 1) {                                   /* the example comes once, with its folder: deleted, it stays away */
            snprintf(p, sizeof p, "%s/example", d);
            if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES || !CreateDirectoryA(p, NULL)) break;
        }
        snprintf(p, sizeof p, "%s/%s", d, PUT[i]);
        if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES || !(b = shipped(PUT[i], &size))) continue;
        if ((f = fopen(p, "wb")) != NULL) { fwrite(b, 1, size, f); fclose(f); }
        free(b);
    }
    return 1;
}

/* A picture from somewhere else (Android's picker) into the folder. The choice it is now, or 0. */
int cs_borders_add(const char *file, const unsigned char *data, size_t n, char *said, unsigned said_n)
{
    char base[300], name[NAME_MAX_LEN + 1], p[MAX_PATH + 300], dir[MAX_PATH], *e;
    const char *s;
    CsOption *o = option();
    FILE *f;
    int k, ok;
    for (s = file; *s; s++) if (*s == '/' || *s == '\\' || *s == ':') file = s + 1;
    snprintf(base, sizeof base - 8, "%s", file);
    if ((e = strrchr(base, '.')) != NULL) *e = 0;
    if (strlen(base) > NAME_MAX_LEN) base[NAME_MAX_LEN] = 0;
    strcat(base, n > 3 && data[0] == 0x89 && data[1] == 'P' ? ".png" : n > 3 && data[0] == 0xFF && data[1] == 0xD8 ? ".jpg" : ".none");
    if (strstr(base, ".none")) { snprintf(said, said_n, "That is not a PNG or JPG picture."); return 0; }
    if (!picture(base, name)) { snprintf(base, sizeof base, "My border%s", data[0] == 0x89 ? ".png" : ".jpg"); picture(base, name); }
    if (!cs_borders_folder(dir, sizeof dir)) { snprintf(said, said_n, "The picture could not be saved."); return 0; }
    snprintf(p, sizeof p, "%s/%s", dir, base);
    ok = (f = fopen(p, "wb")) != NULL && fwrite(data, 1, n, f) == n;
    if (f && fclose(f)) ok = 0;
    if (!ok) { snprintf(said, said_n, "The picture could not be saved."); return 0; }
    cs_borders_scan();
    for (k = 1; o && k < o->n; k++) if (!_stricmp(o->choice[k].ini, name)) { snprintf(said, said_n, cs_tr("\"%s\" is your border now."), name); return o->choice[k].value; }
    snprintf(said, said_n, "The picture could not be added.");
    return 0;
}

void cs_borders_open(char *said, unsigned n)
{
#ifdef __ANDROID__
    extern void port_android_border(void);
    port_android_border();
    snprintf(said, n, "Pick a PNG or JPG picture. It joins the list of borders.");
#else
    char d[MAX_PATH];
    int ok = cs_borders_folder(d, sizeof d);
#ifdef _WIN32
    if (ok) ok = (INT_PTR)ShellExecuteA(NULL, "open", d, NULL, NULL, SW_SHOWNORMAL) > 32;
#else
    extern int port_open_folder(const char *path);
    if (ok) ok = port_open_folder(d);
#endif
    snprintf(said, n, ok ? "Put your PNG or JPG pictures in this folder, then choose one under Border. README.txt there says how to make them."
                         : "The folder could not be opened. It is \"borders\" in the folder with settings.ini.");
#endif
}
