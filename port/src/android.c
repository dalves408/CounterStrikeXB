/* android.c - Android's side of the port: the folder the app keeps its things in, what has to be set before the game's
 * own start-up runs, and this app started again for a match (Java: port/android/java). From the MvC2 and Auto Modellista
 * ports.
 *
 * The player's folder is the app's one on shared storage (Android/data/<package>/files), where a cable or a file manager
 * reaches it: CounterStrikeXB/ in it has the game files, saves, settings and log.txt, as on the other systems.
 * Test builds also read env.txt there: NAME=value lines. */
#ifdef __ANDROID__
#include <windows.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <jni.h>
#include <ctype.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include "port.h"
#include "cs_settings.h"
#include "cs_borders.h"

extern char **environ;
extern void port_set_base(const char *dir);
extern void vkr_android_driver(void);
int port_status_fd = -1;                        /* proc.c: this game has no rooms */

static char s_ext[1024], s_int[1024];

/* A method of GameActivity with nothing, a number or a text (kind 0, 'I', 'T'). */
static void activity(const char *name, int kind, int n, const char *text)
{
    JNIEnv *e = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject a = (jobject)SDL_GetAndroidActivity();
    jclass c;
    jmethodID m;
    if (!e || !a) return;
    c = (*e)->GetObjectClass(e, a);
    m = (*e)->GetMethodID(e, c, name, kind == 'I' ? "(I)V" : kind == 'T' ? "(Ljava/lang/String;)V" : "()V");
    if (m && kind == 'I') (*e)->CallVoidMethod(e, a, m, (jint)n);
    else if (m && kind == 'T') { jstring s = (*e)->NewStringUTF(e, text); (*e)->CallVoidMethod(e, a, m, s); (*e)->DeleteLocalRef(e, s); }
    else if (m) (*e)->CallVoidMethod(e, a, m);
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionDescribe(e); (*e)->ExceptionClear(e); }
    (*e)->DeleteLocalRef(e, c);
    (*e)->DeleteLocalRef(e, a);
}

void port_fatal(const char *text)
{
    fprintf(stderr, "%s\n", text); fflush(stderr);
    activity("say", 'T', 0, text);
    SDL_Delay(3500);
}

/* The app's folder on the SD card, or NULL (firstrun_posix.c: the game files may be there; everything else stays here). */
const char *port_android_sd(void)
{
    static char sd[1024];
    static int asked;
    JNIEnv *e = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject a;
    jclass c;
    jmethodID m;
    jstring s;
    const char *t;
    if (asked) return sd[0] ? sd : NULL;
    a = (jobject)SDL_GetAndroidActivity();
    if (!e || !a) return NULL;
    asked = 1;
    c = (*e)->GetObjectClass(e, a);
    m = (*e)->GetMethodID(e, c, "sdFolder", "()Ljava/lang/String;");
    if (m && (s = (jstring)(*e)->CallObjectMethod(e, a, m)) != NULL) {
        if ((t = (*e)->GetStringUTFChars(e, s, NULL)) != NULL) { snprintf(sd, sizeof sd, "%s", t); (*e)->ReleaseStringUTFChars(e, s, t); }
        (*e)->DeleteLocalRef(e, s);
    }
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionDescribe(e); (*e)->ExceptionClear(e); }
    (*e)->DeleteLocalRef(e, c); (*e)->DeleteLocalRef(e, a);
    return sd[0] ? sd : NULL;
}

/* The game is over: the app goes from the list of open ones too. */
void port_android_quit(void) { activity("quit", 0, 0, NULL); SDL_Delay(300); }

/* ---- the app again, for a match (cs_launch.c by way of proc.c) ----
 * What the next one has to know travels in a file in the app's private folder, not in the start itself: any app may
 * start this one. */
static void again_path(char *p, size_t n) { snprintf(p, n, "%s/again.txt", s_int); }
void port_window_leaving(void);
int port_android_again(char *const *argv, int argc)
{
    char p[1100];
    FILE *f;
    int i;
    (void)argv; (void)argc;
    again_path(p, sizeof p);
    if (!(f = (fopen)(p, "w"))) return 0;
    for (i = 0; environ[i]; i++)
        if ((!strncmp(environ[i], "CS_", 3) || !strncmp(environ[i], "RECOMP_", 7) || !strncmp(environ[i], "VKR_", 4)) && strncmp(environ[i], "RECOMP_XBOX_", 12) && !strchr(environ[i], '\n'))
            fprintf(f, "%s\n", environ[i]);
    fclose(f);
    if (!getenv("CS_AGAIN_HELD")) port_window_leaving();    /* tests: held in the background as before, which RestartActivity ends */
    activity("again", 0, 0, NULL);
    if (getenv("CS_AGAIN_WAIT")) SDL_Delay(1500);           /* tests: the background is there before the game has ended */
    return 1;
}
int port_android_game(char *const *argv, int argc, int rd, int wr, int share, int *st) { (void)argv; (void)argc; (void)rd; (void)wr; (void)share; (void)st; return 0; }

/* F1, Display, Save a problem report: the log of this run and the one before it, and the settings, in one file. What
 * could say who or where the player is stays out: keys and accounts ([insignia], [network]) and network addresses. */
static void report_part(FILE *o, const char *title, const char *path)
{
    char l[4096], *s;
    int skip = 0;
    FILE *f = (fopen)(path, "r");
    if (!f) return;
    fprintf(o, "\n==== %s ====\n", title);
    while (fgets(l, sizeof l, f)) {
        if (l[0] == '[' && strstr(path, "settings.ini")) skip = !strncmp(l, "[insignia]", 10) || !strncmp(l, "[network]", 9);
        if (skip || strstr(l, "hdd_key")) continue;
        for (s = l; *s; s++) {                  /* a.b.c.d and aa:bb:cc:dd:ee:ff */
            int a, b, c, d, n = 0;
            if ((s == l || !isalnum((unsigned char)s[-1])) && sscanf(s, "%3d.%3d.%3d.%3d%n", &a, &b, &c, &d, &n) == 4 && n && a > 0 && a < 256 && b >= 0 && c >= 0 && d >= 0) { memset(s, 'x', (size_t)n); s += n - 1; }
            else if (isxdigit((unsigned char)*s) && (s == l || !isalnum((unsigned char)s[-1])) && sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x%n", (unsigned *)&a, (unsigned *)&b, (unsigned *)&c, (unsigned *)&d, (unsigned *)&(int){0}, (unsigned *)&(int){0}, &n) == 6 && n >= 11) { memset(s, 'x', (size_t)n); s += n - 1; }
        }
        fputs(l, o);
    }
    fclose(f);
}
void port_android_report(char *out, unsigned n)
{
    char p[1300], q[1300];
    FILE *o;
    fflush(stderr);
    snprintf(q, sizeof q, "%s/report.txt", s_int);
    if (!(o = (fopen)(q, "w"))) { snprintf(out, n, "The report could not be written."); return; }
    fprintf(o, "Counter-Strike XB for Android, Android %d, %s\n", SDL_GetAndroidSDKVersion(), SDL_GetPlatform());
    snprintf(p, sizeof p, "%s/CounterStrikeXB/settings.ini", s_ext); report_part(o, "settings", p);
    snprintf(p, sizeof p, "%s/CounterStrikeXB/log.old.txt", s_ext); report_part(o, "the run before", p);
    snprintf(p, sizeof p, "%s/CounterStrikeXB/log.txt", s_ext); report_part(o, "this run", p);
    fclose(o);
    activity("report", 'T', 0, q);
    unlink(q);
    snprintf(out, n, "Saved in Downloads as CounterStrikeXB-report.txt. Attach it to an issue at github.com/dalves408/CounterStrikeXB.");
}

/* F1, Display, Add your own borders: a picture from the phone, into the borders folder (cs_borders.c) and on the screen. */
static void SDLCALL border_picked(void *u, const char *const *files, int filter)
{
    char name[300] = "border", said[200] = "The picture could not be read.";
    JNIEnv *e = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject a;
    jclass c;
    jmethodID m;
    jstring s, r;
    size_t n;
    void *d;
    int v;
    (void)u; (void)filter;
    if (!files) { activity("say", 'T', 0, "This device has no file picker. Put the picture in the borders folder with a cable."); return; }
    if (!files[0]) return;
    if (e && (a = (jobject)SDL_GetAndroidActivity()) != NULL) {     /* content://...: its name is the picker's to say */
        c = (*e)->GetObjectClass(e, a);
        if ((m = (*e)->GetMethodID(e, c, "nameOf", "(Ljava/lang/String;)Ljava/lang/String;")) != NULL) {
            const char *t;
            s = (*e)->NewStringUTF(e, files[0]);
            if ((r = (jstring)(*e)->CallObjectMethod(e, a, m, s)) != NULL && (t = (*e)->GetStringUTFChars(e, r, NULL)) != NULL) {
                if (t[0]) snprintf(name, sizeof name, "%s", t);
                (*e)->ReleaseStringUTFChars(e, r, t);
            }
            if (r) (*e)->DeleteLocalRef(e, r);
            (*e)->DeleteLocalRef(e, s);
        }
        if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionDescribe(e); (*e)->ExceptionClear(e); }
        (*e)->DeleteLocalRef(e, c); (*e)->DeleteLocalRef(e, a);
    }
    if ((d = SDL_LoadFile(files[0], &n)) != NULL) {
        if ((v = cs_borders_add(name, (const unsigned char *)d, n, said, sizeof said)) != 0) { g_cs_settings.border = v; cs_settings_save(&g_cs_settings); }
        SDL_free(d);
    }
    activity("say", 'T', 0, said);
}
static void SDLCALL border_ask(void *u)
{
    static const SDL_DialogFileFilter F[] = { { "Pictures", "png;jpg;jpeg" } };
    (void)u;
    SDL_ShowOpenFileDialog(border_picked, NULL, NULL, F, 1, NULL, false);
}
void port_android_border(void) { SDL_RunOnMainThread(border_ask, NULL, false); }

static void env_file(const char *p)
{
    char line[2048], *q;
    FILE *f = (fopen)(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '#' || !(q = strchr(line, '='))) continue;
        *q = 0;
        setenv(line, q + 1, 1);
    }
    fclose(f);
}

/* The game's threads share one core, as on the Xbox (RECOMP_GUEST_CPUS). A phone's core 0 is one of the slow ones, so:
 * the last of the fastest (Auto Modellista). The thread that turns the game's drawing into Vulkan's is as busy: the
 * fastest of the others are for that (RECOMP_GPU_CPUS), or Android moves it onto slow ones, at a third of the speed. */
static void game_core(void)
{
    long best = -1, next = -1, khz, all[64] = { 0 };
    int i, core = -1, n = (int)sysconf(_SC_NPROCESSORS_CONF);
    char p[96], v[16], l[200] = "";
    for (i = 0; i < n; i++) {
        FILE *f;
        snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
        if (!(f = (fopen)(p, "r"))) continue;
        if (fscanf(f, "%ld", &khz) == 1 && i < 64) { all[i] = khz; if (khz >= best) { best = khz; core = i; } }
        fclose(f);
    }
    if (core < 0) core = n - 1;
    snprintf(v, sizeof v, "%d", core);
    setenv("RECOMP_GUEST_CPUS", v, 0);
    for (i = 0; i < n && i < 64; i++) if (i != core && all[i] > next) next = all[i];
    for (i = 0; next > 0 && i < n && i < 64; i++) if (i != core && all[i] == next) snprintf(l + strlen(l), sizeof l - strlen(l), "%s%d", l[0] ? "," : "", i);
    if (l[0]) setenv("RECOMP_GPU_CPUS", l, 0);
    fprintf(stderr, "[ANDROID] the game's core: %d of %d (%ld MHz), the drawing's: %s\n", core, n, best / 1000, l);
}

/* The network address other players' games know this one by. Without a console's own the toolkit makes one from the
 * computer's name, and every Android device is called "localhost". So: three random bytes, kept. */
static void own_mac(const char *saves)
{
    char p[1300], mac[32] = "";
    unsigned v[6];
    FILE *f;
    snprintf(p, sizeof p, "%s/net_mac.txt", saves);
    if ((f = (fopen)(p, "r"))) { if (!fgets(mac, sizeof mac, f)) mac[0] = 0; fclose(f); mac[strcspn(mac, "\r\n")] = 0; }
    if (sscanf(mac, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) {
        Uint32 r = SDL_rand_bits();
        snprintf(mac, sizeof mac, "00:50:F2:%02X:%02X:%02X", r >> 24 & 255, r >> 16 & 255, r >> 8 & 255);
        if ((f = (fopen)(p, "w"))) { fprintf(f, "%s\n", mac); fclose(f); }
    }
    snprintf(p, sizeof p, "%s/CounterStrikeXB/eeprom.bin", s_ext);
    if (access(p, R_OK)) setenv("RECOMP_XBOX_MAC", mac, 0);      /* with the player's own console here, its address is theirs */
}

static void boot(void)
{
    const char *in = SDL_GetAndroidInternalStoragePath(), *ex = SDL_GetAndroidExternalStoragePath();
    char p[1300], o[1310];
    struct stat st;
    int f;
    snprintf(s_int, sizeof s_int, "%s", in ? in : ".");
    snprintf(s_ext, sizeof s_ext, "%s", ex ? ex : s_int);
    port_set_base(s_ext);
    if (chdir(s_ext)) {}
    setenv("HOME", s_ext, 1);
    snprintf(p, sizeof p, "%s/tmp", s_int); mkdir(p, 0700);
    setenv("TMPDIR", p, 1);
    snprintf(p, sizeof p, "%s/CounterStrikeXB", s_ext); mkdir(p, 0755);
    setenv("CS_DATA_DIR", p, 1);
    /* what the game says, and the start's before it */
    snprintf(p, sizeof p, "%s/CounterStrikeXB/log.txt", s_ext); snprintf(o, sizeof o, "%s/CounterStrikeXB/log.old.txt", s_ext);
#ifndef CS_RELEASE
    {   char v[1300]; snprintf(v, sizeof v, "%s/env.txt", s_ext); env_file(v);      /* tests where adb may not read the folder: the log goes where run-as can */
        if (getenv("CS_LOG_PRIVATE")) { snprintf(p, sizeof p, "%s/log.txt", s_int); snprintf(o, sizeof o, "%s/log.old.txt", s_int); } }
#endif
    rename(p, o);
    if ((f = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644)) >= 0) { dup2(f, 1); dup2(f, 2); if (f > 2) close(f); }
    again_path(p, sizeof p);                    /* written a moment ago by the copy this one follows */
    if (!stat(p, &st)) { if (time(NULL) - st.st_mtime < 30) env_file(p); unlink(p); }
    snprintf(p, sizeof p, "%s/CounterStrikeXB/SaveData", s_ext); mkdir(p, 0755);
    own_mac(p);
#ifndef CS_RELEASE
    {   /* the map a test starts with: adb cannot write into the saves */
        char c[400]; size_t k = 0; FILE *r, *w;
        snprintf(p, sizeof p, "%s/releasemap.txt", s_ext);
        if ((r = (fopen)(p, "r"))) {
            k = fread(c, 1, sizeof c, r); fclose(r);
            snprintf(p, sizeof p, "%s/CounterStrikeXB/cache/Cache", s_ext);      /* or where it is moved from (cs_settings.c) */
            snprintf(p, sizeof p, "%s/CounterStrikeXB/%s/Cache/releasemap.txt", s_ext, access(p, F_OK) ? "SaveData" : "cache");
            if ((w = (fopen)(p, "w"))) { fwrite(c, 1, k, w); fclose(w); }
        }
    }
#endif
    game_core();
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    vkr_android_driver();                       /* before the window: SDL calls the Vulkan library for it */
}

/* GameActivity, on its own thread: about to leave the screen; a new surface to draw on. */
JNIEXPORT void JNICALL Java_org_counterstrikexb_recomp_GameActivity_nativePausing(JNIEnv *e, jclass c) { (void)e; (void)c; port_window_pausing(); }
JNIEXPORT void JNICALL Java_org_counterstrikexb_recomp_GameActivity_nativeFresh(JNIEnv *e, jclass c) { (void)e; (void)c; port_window_fresh(); }

int SDL_main(int argc, char **argv)
{
    boot();
    return cs_port_main(argc, argv);
}
#endif
