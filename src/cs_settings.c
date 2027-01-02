/* cs_settings.c -- settings.ini for the game and config.exe (see cs_settings.h). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cs_options.h"
#include "cs_borders.h"
#include "cs_lang.h"
#include "cs_render.h"

const int CS_SET_RATE_HZ[CS_SET_RATES] = { 30, 60, 72 };
const int CS_SET_MSAA_N[CS_SET_MSAAS] = { 1, 2, 4, 8 };
const int CS_SET_ANISO_N[CS_SET_ANISOS] = { 1, 2, 4, 8, 16 };
const int CS_SET_SCALE_X2[CS_SET_SCALES] = { 2, 4, 6, 8, 9, 10 };

CsSettings g_cs_settings;

void cs_settings_defaults(CsSettings *s)
{
    int i;
    memset(s, 0, sizeof *s);
    for (i = 0; i < cs_option_count; i++)
#ifdef __ANDROID__
        if (cs_options[i].n) cs_option_put(s, &cs_options[i], cs_options[i].def_android);
#else
        if (cs_options[i].n) cs_option_put(s, &cs_options[i], cs_options[i].def);
#endif
}

/* One folder for everything the game writes. In this order: CS_DATA_DIR (the Linux and Android start-up sets it);
 * the folder RecompLauncher gives (RECOMPLAUNCHER_DATA), or that same folder beside the program, for config.exe started
 * by hand in the launcher's copy; "data" beside the program when portable.txt is there; %LOCALAPPDATA%\CounterStrikeXB. */
int cs_data_dir(char *out, unsigned n)
{
    static const char *const VARS[] = { "CS_DATA_DIR", "RECOMPLAUNCHER_DATA" };
    char base[MAX_PATH];
    DWORD got;
    int i;
    for (i = 0; i < 2; i++) {
        got = GetEnvironmentVariableA(VARS[i], base, sizeof base);
        if (got && got < sizeof base - 48) { snprintf(out, n, "%s", base); return 1; }
    }
#ifdef _WIN32
    {
        char p[MAX_PATH + 24], *slash;
        DWORD a;
        got = GetModuleFileNameA(NULL, base, sizeof base);
        if (got && got < sizeof base - 48 && (slash = strrchr(base, '\\')) != NULL) {
            *slash = 0;
            snprintf(p, sizeof p, "%s\\recompdata", base);
            a = GetFileAttributesA(p);
            if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) { snprintf(out, n, "%s", p); return 1; }
            snprintf(p, sizeof p, "%s\\portable.txt", base);
            if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) { snprintf(out, n, "%s\\data", base); return 1; }
        }
    }
#endif
    got = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof base);
    if (!got || got >= sizeof base - 48)
        return 0;
    snprintf(out, n, "%s\\CounterStrikeXB", base);
    return 1;
}

int cs_settings_path(const char *name, char *out, unsigned n, int make_dir)
{
    char dir[MAX_PATH];
    if (!cs_data_dir(dir, sizeof dir))
        return 0;
    if (make_dir)
        CreateDirectoryA(dir, NULL);
#ifdef _WIN32
    snprintf(out, n, "%s\\%s", dir, name);
#else                                               /* also for the callers that open it with the system's own fopen */
    snprintf(out, n, "%s/%s", dir, name);
#endif
    return 1;
}

int cs_settings_index(const int *list, int n, int v)
{
    int i, best = 0, bd = 1 << 30;
    for (i = 0; i < n; i++) {
        int d = abs(list[i] - v);
        if (list[i] == 0 && v != 0) d = 1 << 29;     /* 0 (uncapped) only matches itself */
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

/* What settings.ini says is one of the choices' words, or a number: then the nearest choice. */
void cs_settings_load(CsSettings *s)
{
    char path[MAX_PATH], v[96], *end;
    int i, k, scanned = 0;
    unsigned seen = 0;
    cs_settings_defaults(s);
    if (!cs_settings_path("settings.ini", path, sizeof path, 0))
        return;
    for (i = 0; i < cs_option_count; i++) {
        const CsOption *o = &cs_options[i];
        double x, best = 1e9;
        int at = -1;
        if (!o->n) continue;
        GetPrivateProfileStringA(o->section, o->key, "", v, sizeof v, path);
        if (!v[0]) continue;
        x = strtod(v, &end);
        for (;;) {
            for (k = 0; k < o->n && at < 0; k++) if (!_stricmp(v, o->choice[k].ini)) at = k;
            if (at >= 0 || scanned || !cs_option_is(o, "border")) break;
            cs_borders_scan(); scanned = 1;                            /* one of the player's own */
        }
        if (at < 0 && end != v && !cs_option_is(o, "border")) {
            if (cs_option_is(o, "widescreen") && x >= 1 && !strchr(v, ':')) x = 1;      /* 2 was "on" before 1.0.5 */
            if (cs_option_is(o, "frame-rate") && x <= 0) x = 72;      /* uncapped, before 1.0.4 */
            for (k = 0; k < o->n; k++) { double d = fabs(atof(o->choice[k].ini) - x); if (d < best) { best = d; at = k; } }
        }
        if (at >= 0) cs_option_put(s, o, o->choice[at].value);
    }
    for (i = 0; i < CS_PAD_ACTIONS; i++) seen |= 1u << (s->pad[i] & 31);
    if (seen != (1u << CS_PAD_ACTIONS) - 1)                 /* a button twice, another nowhere: written by hand */
        for (i = 0; i < cs_option_count; i++)
            if (cs_options[i].section && !strcmp(cs_options[i].section, "pad")) cs_option_put(s, &cs_options[i], cs_options[i].def);
}

/* settings.ini's last write time as this program last read or wrote it, so a
 * change made elsewhere (config.exe, RecompLauncher) can be noticed. */
static FILETIME s_seen;

static int ini_time(FILETIME *t)
{
    char path[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!cs_settings_path("settings.ini", path, sizeof path, 0) ||
        !GetFileAttributesExA(path, GetFileExInfoStandard, &a)) return 0;
    *t = a.ftLastWriteTime;
    return 1;
}

void cs_settings_mark_seen(void)
{
    FILETIME t;
    if (ini_time(&t)) s_seen = t;
}

int cs_settings_changed_on_disk(CsSettings *out)
{
    FILETIME t;
    if (!ini_time(&t) || CompareFileTime(&t, &s_seen) == 0) return 0;
    s_seen = t;
    cs_settings_load(out);
    return 1;
}

int cs_settings_save(const CsSettings *s)
{
    char path[MAX_PATH];
    int ok, i;
    if (!cs_settings_path("settings.ini", path, sizeof path, 1))
        return 0;
    ok = 1;
    for (i = 0; i < cs_option_count; i++) {
        const CsOption *o = &cs_options[i];
        const char *want;
        char now[96];
        if (!o->n || !cs_option_here(o, 1)) continue;
        want = o->choice[cs_option_index(o, cs_option_value(s, o))].ini;
        GetPrivateProfileStringA(o->section, o->key, "", now, sizeof now, path);
        if (strcmp(now, want)) ok &= WritePrivateProfileStringA(o->section, o->key, want, path) != 0;    /* each write is the whole file */
    }
#ifdef _WIN32
    {   /* a driver that failed gets another chance once the player has saved (cs_render.c) */
        char mark[MAX_PATH];
        if (cs_settings_path(CS_RENDER_MARK, mark, sizeof mark, 0)) DeleteFileA(mark);
    }
#endif
    cs_settings_mark_seen();
    return ok;
}

int cs_hdd_key_put(const char *key)
{
    char p[MAX_PATH], ini[MAX_PATH], old[80] = "";
    int ok = 1;
    if (!cs_settings_path("hdd_key.ini", p, sizeof p, 1) || !cs_settings_path("settings.ini", ini, sizeof ini, 1)) return 0;
    if (key) {
        ok = WritePrivateProfileStringA("insignia", "hdd_key", key, p) != 0;
#ifndef _WIN32
        { extern int chmod(const char *, unsigned); chmod(p, 0600); }
#endif
    } else if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) ok = DeleteFileA(p) != 0;
    if (ok) {
        GetPrivateProfileStringA("insignia", "hdd_key", "", old, sizeof old, ini);
        if (old[0]) ok = WritePrivateProfileStringA("insignia", "hdd_key", NULL, ini) != 0;
        SecureZeroMemory(old, sizeof old);
    }
    return ok;
}
int cs_hdd_key_get(char *out, unsigned n)
{
    char p[MAX_PATH];
    out[0] = 0;
    if (cs_settings_path("hdd_key.ini", p, sizeof p, 0)) GetPrivateProfileStringA("insignia", "hdd_key", "", out, n, p);
    if (!out[0] && cs_settings_path("settings.ini", p, sizeof p, 0)) {
        GetPrivateProfileStringA("insignia", "hdd_key", "", out, n, p);
        if (out[0]) cs_hdd_key_put(out);
    }
    return out[0] != 0;
}

/* The game's caches (55 MB of pictures it unpacks from the disc's files) go in the data folder's cache folder, which save
 * backups leave out, not among the saves where they were up to 1.0.7. Only for saves in their usual place. */
static void cache_folder(void)
{
    static const char *const SUB[] = { "Cache", "TitleCache" };
    const char *saves = getenv("CS_SAVE_ROOT");
    char usual[MAX_PATH], dir[MAX_PATH], from[MAX_PATH + 16], to[MAX_PATH + 16];
    size_t k;
    int i;
    if (getenv("RECOMP_CACHE_DIR") || !saves || !cs_settings_path("SaveData", usual, sizeof usual, 0) ||
        !cs_settings_path("cache", dir, sizeof dir, 0) || strlen(dir) > MAX_PATH - 100) return;
    for (k = 0; usual[k] && (usual[k] == saves[k] || ((usual[k] == '/' || usual[k] == '\\') && (saves[k] == '/' || saves[k] == '\\'))); k++) {}
    if (usual[k] || saves[k]) return;
    CreateDirectoryA(dir, NULL);
    for (i = 0; i < 2; i++) {
        snprintf(from, sizeof from, "%s/%s", usual, SUB[i]);
        snprintf(to, sizeof to, "%s/%s", dir, SUB[i]);
        if (GetFileAttributesA(from) != INVALID_FILE_ATTRIBUTES && GetFileAttributesA(to) == INVALID_FILE_ATTRIBUTES)
            MoveFileExA(from, to, 0);
    }
    _putenv_s("RECOMP_CACHE_DIR", dir);
}

void cs_settings_startup(void)
{
    char path[MAX_PATH];
    cache_folder();
    cs_settings_load(&g_cs_settings);
    cs_settings_mark_seen();
    /* _putenv_s: the toolkit reads these with getenv, the CRT's own copy. */
    {   /* always: a copy this one starts (the next map) has this one's environment. CS_LANGUAGE: for tests */
        const char *e = getenv("CS_LANGUAGE"), *first = getenv("CS_LANGUAGE_GAME");
        char n[8];
        int l = e ? atoi(e) : g_cs_settings.language;
        cs_lang_set(l);
        /* The game itself keeps the language it was started in through its restarts (one for every match): it has unpacked
         * some pictures in that one, and a match half in the new language is worse than "at the next start". */
        if (first) l = atoi(first);
        else { snprintf(n, sizeof n, "%d", l); _putenv_s("CS_LANGUAGE_GAME", n); }
        snprintf(n, sizeof n, "%d", cs_lang_xbox(l));
        _putenv_s("RECOMP_XC_LANGUAGE", n);
    }
    /* RecompLauncher's Big Picture mode (RECOMPLAUNCHER_MODE=bigpicture) always
     * starts fullscreen, whatever the setting says; the setting itself is left alone. */
    {
        const char *mode = getenv("RECOMPLAUNCHER_MODE");
        if (getenv("CS_ACCT")) {
            _putenv_s("RECOMP_FULLSCREEN", "0");     /* an account run for Insignia Setup: stay out of its way */
        } else if (mode && _stricmp(mode, "bigpicture") == 0) {
            _putenv_s("RECOMP_FULLSCREEN", "1");
            fprintf(stderr, "[CS-SET] RecompLauncher Big Picture mode: fullscreen\n");
        } else if (!getenv("RECOMP_FULLSCREEN"))
            _putenv_s("RECOMP_FULLSCREEN", g_cs_settings.fullscreen ? "1" : "0");
    }
    if (!getenv("RECOMP_KEYMAP") && cs_settings_path("keymap.ini", path, sizeof path, 0)
        && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
        _putenv_s("RECOMP_KEYMAP", path);
    /* Xbox Live (Insignia) identity: the player's own console's EEPROM, copied
     * to eeprom.bin in the data folder (the configurator does it), and the
     * console's hard-drive key, [insignia] hdd_key= in hdd_key.ini. The
     * toolkit's console_id.c checks and uses them; neither is ever logged. */
    if (!getenv("RECOMP_XBOX_EEPROM") && cs_settings_path("eeprom.bin", path, sizeof path, 0)
        && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
        _putenv_s("RECOMP_XBOX_EEPROM", path);
    if (!getenv("RECOMP_XBOX_HDKEY")) {
        char key[80];
        if (cs_hdd_key_get(key, sizeof key)) _putenv_s("RECOMP_XBOX_HDKEY", key);
        SecureZeroMemory(key, sizeof key);
    }
    /* [input] other_controllers: every controller comes through SDL3 (toolkit
     * sdl3_pads.c). 1, the default, is automatic: a pad Steam Input or
     * DS4Windows also presents as an Xbox one is noticed (its presses show up
     * on that Xbox pad) and plays once, as the Xbox pad. 2 keeps every pad.
     * 0, "Xbox controllers only" while those came through XInput, is now 1. */
    if (!getenv("RECOMP_SDL_PADS") && cs_settings_path("settings.ini", path, sizeof path, 0)) {
        int v = (int)GetPrivateProfileIntA("input", "other_controllers", 1, path);
        if (v == 2) _putenv_s("RECOMP_SDL_PADS", "1");
    }
    /* [network] peers=host[,host...]: system link partners the LAN broadcast
     * does not reach (another subnet, a VPN such as Tailscale). The toolkit's
     * NIC link sends each frame to them too (nvnet_link.c). */
    if (!getenv("RECOMP_NET_PEERS") && cs_settings_path("settings.ini", path, sizeof path, 0)) {
        char peers[512];
        GetPrivateProfileStringA("network", "peers", "", peers, sizeof peers, path);
        if (peers[0]) {
            _putenv_s("RECOMP_NET_PEERS", peers);
            fprintf(stderr, "[CS-SET] system link peers: %s\n", peers);
        }
    }
    /* [network] real_xbox=1: system link with real Xboxes and xemu. They key
     * system-link traffic with the game's real XboxLANKey; this build's
     * default is the all-zero key, which every other copy of it shares, so
     * the switch is off unless the player wants the real ones. The key is
     * lankey.bin in the data folder, which Insignia Setup derives from the
     * player's own BIOS (never built in). Not logged. */
    if (!getenv("RECOMP_XBOX_LAN_KEY") && cs_settings_path("settings.ini", path, sizeof path, 0)
        && GetPrivateProfileIntA("network", "real_xbox", 0, path) == 1) {
        char key[MAX_PATH];
        if (cs_settings_path("lankey.bin", key, sizeof key, 0) && GetFileAttributesA(key) != INVALID_FILE_ATTRIBUTES) {
            _putenv_s("RECOMP_XBOX_LAN_KEY", key);
            fprintf(stderr, "[CS-SET] system link with xemu (the real Xbox LAN key)\n");
        } else {
            fprintf(stderr, "[CS-SET] real_xbox=1, but no lankey.bin: run Insignia Setup with your BIOS + MCPX; "
                            "system link stays with this build's other players\n");
        }
    }
    /* [network] xemu=host:port: system link with xemu, set to its "udp"
     * network backend with that bind address and this PC as its remote
     * address (port 30740). The address is not logged. */
    if (!getenv("RECOMP_NET_XEMU") && cs_settings_path("settings.ini", path, sizeof path, 0)) {
        char xemu[256];
        GetPrivateProfileStringA("network", "xemu", "", xemu, sizeof xemu, path);
        if (xemu[0]) {
            _putenv_s("RECOMP_NET_XEMU", xemu);
            fprintf(stderr, "[CS-SET] system link with xemu\n");
        }
    }
    {   char dir[MAX_PATH]; cs_borders_folder(dir, sizeof dir); }   /* there for the player to find, with its README */
    fprintf(stderr, "[CS-SET] scale %d%sx, fullscreen %d, stretch %d, vsync %d, frame rate %d, msaa %d, lighter %d, aniso %d, hi-res textures %d\n",
            g_cs_settings.scale_x2 / 2, (g_cs_settings.scale_x2 & 1) ? ".5" : "", g_cs_settings.fullscreen, g_cs_settings.stretch, g_cs_settings.vsync,
            g_cs_settings.frame_rate, g_cs_settings.msaa, g_cs_settings.light, g_cs_settings.aniso, g_cs_settings.hires);
}

/* ---- the frame-rate top for a monitor --------------------------------------------------------- */
/* Adaptive sync in a monitor's EDID: the AMD FreeSync vendor block or an HDMI
 * Forum block with a VRR range (CTA-861 extensions), or a DisplayID 2.0
 * Adaptive-Sync block. G-Sync Compatible monitors carry one of these; a native
 * G-Sync module may not, and then 60 is the top until the refresh rate is set
 * to 144 Hz. */
static int edid_vrr(const BYTE *e, DWORD n)
{
    DWORD b;
    for (b = 128; b + 128 <= n; b += 128) {
        const BYTE *x = e + b;
        if (x[0] == 0x02) {                             /* CTA-861: data blocks from 4 to x[2] */
            DWORD p = 4, end = x[2] >= 4 && x[2] <= 127 ? x[2] : 4;
            while (p < end) {
                DWORD tag = x[p] >> 5, len = x[p] & 31;
                if (p + 1 + len > end) break;
                if (tag == 3 && len >= 3) {
                    DWORD oui = x[p + 1] | (x[p + 2] << 8) | ((DWORD)x[p + 3] << 16);
                    if (oui == 0x00001A) return 1;      /* AMD FreeSync */
                    if (oui == 0xC45DD8 && len >= 9 && (x[p + 9] & 0x3F)) return 1;   /* HDMI 2.1 VRRmin */
                }
                p += 1 + len;
            }
        } else if (x[0] == 0x70) {                      /* DisplayID: blocks of tag, revision, length */
            DWORD p = 5, end = 5 + x[2];
            if (end > 127) end = 127;
            while (p + 3 <= end) {
                if (x[p] == 0x2B) return 1;             /* Adaptive-Sync */
                if (!x[p] && !x[p + 2]) break;
                p += 3 + x[p + 2];
            }
        }
    }
    return 0;
}

/* The monitor's EDID from the registry: its device interface name,
 * \?\DISPLAY#<id>#<instance>#{guid}, names Enum\DISPLAY\<id>\<instance>. */
#ifndef _WIN32
static int monitor_vrr(const char *display) { (void)display; return 0; }
#else
static int monitor_vrr(const char *display)
{
    DISPLAY_DEVICEA m;
    DWORD i;
    memset(&m, 0, sizeof m);
    m.cb = sizeof m;
    for (i = 0; EnumDisplayDevicesA(display, i, &m, EDD_GET_DEVICE_INTERFACE_NAME); i++) {
        char id[128], key[400], *a, *b, *c;
        BYTE edid[1024];
        DWORD sz = sizeof edid;
        HKEY k;
        if (!(m.StateFlags & DISPLAY_DEVICE_ACTIVE)) continue;
        snprintf(id, sizeof id, "%s", m.DeviceID);
        a = strchr(id, '#'); b = a ? strchr(a + 1, '#') : NULL; c = b ? strchr(b + 1, '#') : NULL;
        if (!c) continue;
        *b = 0; *c = 0;
        snprintf(key, sizeof key, "SYSTEM\\CurrentControlSet\\Enum\\DISPLAY\\%s\\%s\\Device Parameters", a + 1, b + 1);
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &k)) continue;
        if (!RegQueryValueExA(k, "EDID", NULL, NULL, edid, &sz) && sz >= 128 && edid_vrr(edid, sz)) {
            RegCloseKey(k);
            return 1;
        }
        RegCloseKey(k);
    }
    return 0;
}
#endif

float cs_settings_wide_aspect(const CsSettings *s, void *window)
{
    MONITORINFO mi;
    HMONITOR m;
    float a;
    if (!s->widescreen) return 0.0f;
    if (s->widescreen > 100) {                  /* a set shape */
        static const float A[] = { 3.0f / 2, 16.0f / 10, 5.0f / 3, 16.0f / 9, 2.0f, 21.0f / 9 };
        int i, best = 0;
        for (i = 1; i < 6; i++) if (fabsf(A[i] * 100 - s->widescreen) < fabsf(A[best] * 100 - s->widescreen)) best = i;
        return A[best];
    }
    m = window ? MonitorFromWindow((HWND)window, MONITOR_DEFAULTTOPRIMARY)
               : MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    mi.cbSize = sizeof mi;
    if (!m || !GetMonitorInfoA(m, &mi) || mi.rcMonitor.bottom <= mi.rcMonitor.top) return 0.0f;
    a = (float)(mi.rcMonitor.right - mi.rcMonitor.left) / (float)(mi.rcMonitor.bottom - mi.rcMonitor.top);
    if (a < 4.0f / 3.0f + 0.01f) return 0.0f;   /* a 4:3 (or portrait) screen: nothing to widen */
    if (a > 21.0f / 9.0f) a = 21.0f / 9.0f;      /* ultrawide: 21:9 at most */
    return a;
}

const char *cs_settings_aspect_name(float a)
{
    static const struct { int w, h; } known[] = { { 16, 9 }, { 16, 10 }, { 21, 9 }, { 20, 9 }, { 2, 1 }, { 5, 3 }, { 3, 2 }, { 4, 3 } };
    static char buf[16];
    unsigned i;
    if (a <= 0.0f) return "4:3";
    for (i = 0; i < sizeof known / sizeof known[0]; i++)
        if (a > (float)known[i].w / known[i].h - 0.02f && a < (float)known[i].w / known[i].h + 0.02f) {
            snprintf(buf, sizeof buf, "%d:%d", known[i].w, known[i].h);
            return buf;
        }
    snprintf(buf, sizeof buf, "%.2f:1", a);
    return buf;
}

int cs_settings_rate_max(void *monitor, int *hz, int *vrr)
{
    MONITORINFOEXA mi;
    DEVMODEA dm;
    HMONITOR mon = monitor ? (HMONITOR)monitor : MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    int r = 0, v;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    if (GetMonitorInfoA(mon, (MONITORINFO *)&mi) && EnumDisplaySettingsA(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm))
        r = (int)dm.dmDisplayFrequency;
    v = mi.szDevice[0] ? monitor_vrr(mi.szDevice) : 0;
    if (hz) *hz = r;
    if (vrr) *vrr = v;
    /* Adaptive sync (any refresh rate that reaches 72, 120 Hz included): the monitor follows the game. Without
     * it, 72 shows each frame for the same number of refreshes only on 144 Hz (and 72, 216, 288); Windows
     * reports 143.9 Hz as 143. */
    if (v && r >= 71) return 72;
    return r >= 71 && (r % 72 <= 1 || r % 72 >= 71) ? 72 : 60;
}

int cs_settings_rate_choices(int rate_max) { return rate_max >= 72 ? CS_SET_RATES : CS_SET_RATES - 1; }

int cs_settings_rate_effective(int frame_rate, int rate_max)
{
    return frame_rate > rate_max ? rate_max : frame_rate;
}
