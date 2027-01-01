/*
 * cs_bot.c -- a test player: plays matches by itself, so the game can be watched for faults and speed with nobody at it.
 *
 * Test builds only (cmake -DCS_TEST_BOT=ON), and only when RECOMP_CS_BOT=1 is set; never in an Xbox Live match. Modelled
 * on the companion bot of the Halo 2 recompilation. It reads the game's state and writes nothing but controller 1's
 * report, so all of its play goes the way a player's does. Its one call into the game is the engine's line-of-sight
 * test (pfnTraceLine), made on the game's own thread between frames.
 *
 * Game data (title update, cert version 257). It hosts the match, so the server's side of the engine is in memory:
 *   sv.edicts 0x62B440, count 0x62B438, 0x318 each: free +0, private data +0x7C, entvars +0x80 (Half-Life's layout)
 *   gpGlobals 0x527D08: time +0, mapname +0xC (from the string base 0x37920C), maxClients +0x90
 *   engine functions 0x527AC0 (Half-Life's enginefuncs_t; TraceLine is entry 31)
 *   the bots' navigation areas 0x56239C..0x5623A0, 0x238 each: id +0, corners +4 and +0x10, centre +0x1C, flags +0x28,
 *   the other two corners' heights +0x2C (north east) and +0x30 (south west), first connection of each side +0x1D0,
 *   their numbers +0x1E0, into the area pointers at 0x5623AC
 *   the look update's own aim: yaw 0x552C30, pitch 0x552C34
 * It learns: for each map a small text file (bot-<map>.txt beside settings.ini) keeps how often it has been in each area,
 * where it got stuck, where it died, and how each weapon did. Paths go round the bad places, every other life goes to
 * the areas seen least (so all of a map gets looked at), and it mostly buys what has worked.
 * Log lines start with [BOT]: a status line every 10 s with the frame times, and every kill, death, round and stuck spot.
 */
#ifdef CS_TEST_BOT
#include <windows.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "cs_bot.h"
#include "cs_launch.h"
#include "cs_settings.h"

recomp_func_t recomp_lookup_manual(uint32_t xbox_va);
recomp_func_t recomp_lookup_kernel(uint32_t xbox_va);

#define EDICTS      0x0062B440u
#define EDICT_SIZE  0x318u
#define GLOBALS     0x00527D08u
#define STRINGS     0x0037920Cu
#define TRACELINE   (0x00527AC0u + 31 * 4)
#define AREAS       0x0056239Cu
#define AREA_SIZE   0x238u
#define CONNECT     0x005623ACu
#define LOOK_YAW    0x00552C30u
#define LOOK_PITCH  0x00552C34u
#define V_ORIGIN 0x08u
#define V_VELOCITY 0x20u
#define V_HEALTH 0x160u
#define V_FRAGS 0x164u
#define V_DEADFLAG 0x170u
#define V_VIEWOFS 0x174u
#define V_FLAGS 0x1A4u
#define V_FOV 0x214u
#define FL_CLIENT 8u
#define FL_FAKECLIENT 0x2000u
#define MAX_AREAS 4096
#define RAD 57.2957795f

typedef struct { float x, y, z; } V3;
typedef struct { DWORD packet; WORD buttons; BYTE analog[8]; SHORT lx, ly, rx, ry; } Pad;
enum { B_A, B_B, B_X, B_Y, B_BLACK, B_WHITE, B_LT, B_RT };

static int on(void)
{
    static int v = -1;
    if (v < 0) { const char *e = getenv("RECOMP_CS_BOT"); v = e && *e == '1' && !cs_launch_xbox_live_match(); }
    return v;
}
static int ok(uint32_t va) { return va >= 0x10000u && (va & 0x7FFFFFFFu) < 0x08000000u; }
static uint32_t u32(uint32_t va) { return ok(va) ? MEM32(va) : 0; }
static float f32(uint32_t va) { uint32_t u = u32(va); float f; memcpy(&f, &u, 4); return f; }
static V3 vec(uint32_t va) { V3 v; v.x = f32(va); v.y = f32(va + 4); v.z = f32(va + 8); return v; }
static float dist2(V3 a, V3 b) { return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }
static float dist3(V3 a, V3 b) { float d = dist2(a, b), z = a.z - b.z; return sqrtf(d * d + z * z); }
static float wrap(float a) { a = fmodf(a, 360.0f); return a > 180 ? a - 360 : a < -180 ? a + 360 : a; }

/* ---- the engine's line of sight ---- */
static int clear_line(V3 a, V3 b, uint32_t skip)
{
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp,
             efl = g_eflags, va = u32(TRACELINE), buf, i;
    recomp_func_t f;
    float r[6], hit;
    if (!va) return 0;
    f = recomp_lookup(va);
    if (!f) f = recomp_lookup_manual(va);
    if (!f) return 0;
    buf = (esp - 0x200u) & ~15u;
    r[0] = a.x; r[1] = a.y; r[2] = a.z; r[3] = b.x; r[4] = b.y; r[5] = b.z;
    for (i = 0; i < 6; i++) { uint32_t u; memcpy(&u, &r[i], 4); MEM32(buf + i * 4) = u; }
    for (i = 0; i < 16; i++) MEM32(buf + 0x40 + i * 4) = 0;
    g_esp = buf;
    g_esp -= 4; MEM32(g_esp) = buf + 0x40;      /* the result */
    g_esp -= 4; MEM32(g_esp) = skip;
    g_esp -= 4; MEM32(g_esp) = 1;               /* walls only */
    g_esp -= 4; MEM32(g_esp) = buf + 12;
    g_esp -= 4; MEM32(g_esp) = buf;
    g_esp -= 4; MEM32(g_esp) = 0xFFFF0000u;
    f();
    hit = f32(buf + 0x40 + 16);
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp; g_eflags = efl;
    return hit > 0.99f;
}

/* ---- the way there: A* over the navigation areas ---- */
static uint32_t s_nav, s_nav_n;
static float s_g[MAX_AREAS], s_pen[MAX_AREAS];
static short s_from[MAX_AREAS];
static unsigned char s_state[MAX_AREAS];
static short s_path[256];
static int s_path_n, s_path_i;

/* ---- what it remembers of a map ---- */
static unsigned short s_seen[MAX_AREAS], s_stuck_n[MAX_AREAS], s_died[MAX_AREAS];
static int s_buys[5], s_wins[5], s_item, s_mem_dirty;
static char s_map[40];

static float cost_of(int i) { return s_pen[i] + (s_stuck_n[i] > 5 ? 5 : s_stuck_n[i]) * 700.0f + (s_died[i] > 6 ? 6 : s_died[i]) * 90.0f; }
static void map_name(char *out, int n)
{
    uint32_t g = u32(GLOBALS); int i = 0;
    for (; i < n - 1 && g; i++) if (!(out[i] = (char)MEM8(u32(STRINGS) + u32(g + 0xC) + i))) break;
    out[i] = 0;
}
static int mem_path(char *p, size_t n)
{
    char f[64]; int i;
    for (i = 0; s_map[i]; i++) if (!isalnum((unsigned char)s_map[i]) && s_map[i] != '_') return 0;
    snprintf(f, sizeof f, "bot-%s.txt", s_map);
    return s_map[0] && cs_settings_path(f, p, n, 1);
}
static void mem_save(void)
{
    char p[MAX_PATH]; FILE *f; int i;
    if (!s_mem_dirty || !mem_path(p, sizeof p) || (f = fopen(p, "w")) == NULL) return;
    fprintf(f, "areas %u\n", s_nav_n);
    for (i = 0; i < 5; i++) fprintf(f, "buy %d %d %d\n", i, s_buys[i], s_wins[i]);
    for (i = 0; i < (int)s_nav_n; i++) if (s_seen[i] || s_stuck_n[i] || s_died[i]) fprintf(f, "a %d %u %u %u\n", i, s_seen[i], s_stuck_n[i], s_died[i]);
    fclose(f); s_mem_dirty = 0;
}
static int coverage(void) { int i, n = 0; for (i = 0; i < (int)s_nav_n; i++) n += s_seen[i] != 0; return s_nav_n ? n * 100 / (int)s_nav_n : 0; }
static void mem_load(void)
{
    char p[MAX_PATH], l[96]; FILE *f; int i, a, b, c; unsigned n = 0;
    memset(s_seen, 0, sizeof s_seen); memset(s_stuck_n, 0, sizeof s_stuck_n); memset(s_died, 0, sizeof s_died);
    memset(s_buys, 0, sizeof s_buys); memset(s_wins, 0, sizeof s_wins); s_mem_dirty = 0;
    map_name(s_map, sizeof s_map);
    if (!mem_path(p, sizeof p) || (f = fopen(p, "r")) == NULL) return;
    if (fgets(l, sizeof l, f) && sscanf(l, "areas %u", &n) == 1 && n == s_nav_n)
        while (fgets(l, sizeof l, f)) {
            if (sscanf(l, "buy %d %d %d", &i, &a, &b) == 3 && i >= 0 && i < 5) { s_buys[i] = a; s_wins[i] = b; }
            else if (sscanf(l, "a %d %d %d %d", &i, &a, &b, &c) == 4 && i >= 0 && i < (int)s_nav_n) { s_seen[i] = (unsigned short)a; s_stuck_n[i] = (unsigned short)b; s_died[i] = (unsigned short)c; }
        }
    fclose(f);
    fprintf(stderr, "[BOT] remembers %s: %d%% of it seen, buys", s_map, coverage());
    for (i = 0; i < 5; i++) fprintf(stderr, " %d/%d", s_wins[i], s_buys[i]);
    fputc('\n', stderr);
}
/* the weapon with the most kills a life; one never tried first, and one life in five anything */
static void choose_buy(void)
{
    int i; float best = -1;
    if (rand() % 5 == 0) s_item = rand() % 5;
    else for (i = 0; i < 5; i++) { float v = s_buys[i] ? (float)s_wins[i] / s_buys[i] : 100.0f; if (v > best) { best = v; s_item = i; } }
    s_buys[s_item]++; s_mem_dirty = 1;
}
static uint32_t area(int i) { return s_nav + (uint32_t)i * AREA_SIZE; }
static int area_index(uint32_t p) { return p >= s_nav && p < s_nav + s_nav_n * AREA_SIZE ? (int)((p - s_nav) / AREA_SIZE) : -1; }
static void nav_look(void)
{
    uint32_t b = u32(AREAS), e = u32(AREAS + 4);
    uint32_t n = b && e > b ? (e - b) / AREA_SIZE : 0;
    if (n > MAX_AREAS) n = MAX_AREAS;
    if (b != s_nav || n != s_nav_n) {
        mem_save();
        s_nav = b; s_nav_n = n; s_path_n = 0; memset(s_pen, 0, sizeof s_pen);
        fprintf(stderr, "[BOT] %u navigation areas\n", n);
        mem_load();
    }
}
static int area_at(V3 p)
{
    int i, best = -1; float bd = 1e9f;
    for (i = 0; i < (int)s_nav_n; i++) {
        uint32_t a = area(i);
        V3 lo = vec(a + 4), hi = vec(a + 0x10), c = vec(a + 0x1C);
        float dx = p.x < lo.x ? lo.x - p.x : p.x > hi.x ? p.x - hi.x : 0, dy = p.y < lo.y ? lo.y - p.y : p.y > hi.y ? p.y - hi.y : 0;
        float dz = fabsf(p.z - 36 - c.z), d = (dx + dy) * 3 + dz;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}
static int find_path(int from, int to)
{
    static short heap[MAX_AREAS * 2]; static float key[MAX_AREAS * 2];
    V3 goal; int n = 0, i, d;
    s_path_n = s_path_i = 0;
    if (from < 0 || to < 0) return 0;
    goal = vec(area(to) + 0x1C);
    for (i = 0; i < (int)s_nav_n; i++) { s_g[i] = 1e9f; s_state[i] = 0; }
    s_g[from] = 0; s_from[from] = -1; heap[n] = (short)from; key[n++] = 0;
    while (n) {
        int cur; float k; V3 cc;
        cur = heap[0]; k = key[--n]; { short h = heap[n]; int p = 0, c; while ((c = 2 * p + 1) < n) { if (c + 1 < n && key[c + 1] < key[c]) c++; if (key[c] >= k) break; heap[p] = heap[c]; key[p] = key[c]; p = c; } heap[p] = h; key[p] = k; }
        if (s_state[cur]) continue;
        s_state[cur] = 1;
        if (cur == to) break;
        cc = vec(area(cur) + 0x1C);
        for (d = 0; d < 4; d++) {
            uint32_t first = u32(area(cur) + 0x1D0 + d * 4), cnt = u32(area(cur) + 0x1E0 + d * 4), j, list = u32(CONNECT);
            for (j = 0; j < cnt && j < 64; j++) {
                int nx = area_index(u32(list + (first + j) * 4)); V3 nc; float g;
                if (nx < 0 || s_state[nx]) continue;
                nc = vec(area(nx) + 0x1C);
                g = s_g[cur] + dist3(cc, nc) + cost_of(nx) + (nc.z - cc.z > 40 ? 200 : 0) + (MEM8(area(nx) + 0x28) & 1 ? 300 : 0);
                if (g < s_g[nx] && n < MAX_AREAS * 2 - 1) {
                    int c = n++, p; float f = g + dist3(nc, goal);
                    s_g[nx] = g; s_from[nx] = (short)cur;
                    while (c && key[p = (c - 1) / 2] > f) { heap[c] = heap[p]; key[c] = key[p]; c = p; }
                    heap[c] = (short)nx; key[c] = f;
                }
            }
        }
    }
    if (!s_state[to]) return 0;
    for (i = to, n = 0; i >= 0; i = s_from[i]) n++;
    for (i = to; i >= 0; i = s_from[i]) { n--; if (n < 256) { s_path[n] = (short)i; if (n + 1 > s_path_n) s_path_n = n + 1; } }
    s_path_i = 1;
    return 1;
}
/* The nearest place never walked, a few steps away at least; then the least walked. Places it got stuck on the way to,
 * or found no way to, count as far. */
static int least_seen(int from)
{
    int i, best = -1; float bc = 1e30f; V3 me;
    if (from < 0) return rand() % (int)s_nav_n;
    me = vec(area(from) + 0x1C);
    for (i = 0; i < (int)s_nav_n; i++) {
        V3 c = vec(area(i) + 0x1C); float d = dist3(c, me), w;
        if (i == from || d < 150) continue;
        w = d + 4000.0f * (s_seen[i] > 20 ? 20 : s_seen[i]) + 2500.0f * s_stuck_n[i];
        if (w < bc) { bc = w; best = i; }
    }
    return best;
}
/* where one area gives onto the next: the middle of the side they share, held off the corners */
static V3 portal(int a, int b)
{
    V3 al = vec(area(a) + 4), ah = vec(area(a) + 0x10), bl = vec(area(b) + 4), bh = vec(area(b) + 0x10), p;
    float x0 = al.x > bl.x ? al.x : bl.x, x1 = ah.x < bh.x ? ah.x : bh.x, y0 = al.y > bl.y ? al.y : bl.y, y1 = ah.y < bh.y ? ah.y : bh.y;
    p.x = (x0 + x1) / 2; p.y = (y0 + y1) / 2; p.z = f32(area(b) + 0x24);
    return p;
}

/* ---- the player ---- */
typedef struct { int idx, team, alive, bot; uint32_t ed; float health, frags; V3 pos, eye; } Pl;
static Pl s_pl[33];
static int s_npl, s_me = -1;
static Pad s_out;
static volatile LONG s_play_t;               /* when it last played (GetTickCount) */
static int s_team_off;                       /* the team in the player's private data */

static int team_of(uint32_t ed)
{
    uint32_t p = u32(ed + 0x7C), t = p && s_team_off ? u32(p + s_team_off) : 0;
    return t == 1 || t == 2 ? (int)t : 0;
}
static void look_players(void)
{
    uint32_t base = u32(EDICTS), g = u32(GLOBALS), i, n = g ? u32(g + 0x90) : 0;
    s_npl = 0; s_me = -1;
    if (!base || n > 32) return;
    for (i = 1; i <= n; i++) {
        uint32_t e = base + i * EDICT_SIZE, v = e + 0x80, fl = u32(v + V_FLAGS);
        Pl *p = &s_pl[s_npl];
        if (u32(e) || !u32(e + 0x7C) || !(fl & FL_CLIENT)) continue;
        p->idx = (int)i; p->ed = e; p->bot = (fl & FL_FAKECLIENT) != 0; p->team = team_of(e);
        p->health = f32(v + V_HEALTH); p->frags = f32(v + V_FRAGS); p->pos = vec(v + V_ORIGIN);
        p->eye = p->pos; p->eye.z += f32(v + V_VIEWOFS + 8);
        p->alive = p->health > 0.5f && !u32(v + V_DEADFLAG);
        if (!p->bot && s_me < 0) s_me = s_npl;
        s_npl++;
    }
}
/* RECOMP_CS_BOT_DUMP=<file>: every player's data once, 30 s in (to find offsets with) */
static void dump(DWORD t)
{
    static int done; static DWORD t0;
    const char *e = getenv("RECOMP_CS_BOT_DUMP");
    FILE *f; int i; uint32_t j;
    if (done || !e) return;
    if (!t0) { uint32_t g = u32(GLOBALS), b = u32(EDICTS); fprintf(stderr, "[BOT] globals %08X (clients %u), edicts %08X of %u:", g, u32(g + 0x90), b, u32(0x0062B438u));
        for (i = 0; i < 5; i++) fprintf(stderr, " free %X data %X flags %X;", u32(b + i * EDICT_SIZE), u32(b + i * EDICT_SIZE + 0x7C), u32(b + i * EDICT_SIZE + 0x80 + V_FLAGS)); fputc('\n', stderr); }
    if (!t0) t0 = t;
    if (t - t0 < 14000 || (f = fopen(e, "wb")) == NULL) return;
    done = 1;
    for (i = 0; i < s_npl; i++) {
        uint32_t pd = u32(s_pl[i].ed + 0x7C);
        for (j = 0; j < 0x318; j++) fputc(MEM8(s_pl[i].ed + j), f);
        for (j = 0; j < 0x1000 - 0x318; j++) fputc(MEM8(pd + j), f);
    }
    fclose(f);
    fprintf(stderr, "[BOT] dumped %d players, I am number %d\n", s_npl, s_me);
}

static float stick(float err, float full)       /* an angle left to turn -> the stick, past its dead zone */
{
    float a = fabsf(err), s;
    if (a < 0.4f) return 0;
    s = 0.27f + 0.73f * (a / full > 1 ? 1 : a / full);
    return err < 0 ? -s : s;
}

/* The first seconds of a life go to the buy wheel, which the game opens by itself: a rifle, ammunition, armour, then out.
 * (Pistols up and left, Heavy up and right, Rifles right, Equipment down, SMGs left; the triggers buy ammunition.) */
#define STEP_MS 420
#define BUY_MS (18 * STEP_MS)
static void buy(Pad *o, DWORD t)
{
    static const float dir[5][2] = { { 0, 1 }, { 0.95f, 0.3f }, { 0.6f, -0.8f }, { -0.6f, -0.8f }, { -0.95f, 0.3f } };
    int k = (int)(t / STEP_MS), go = t % STEP_MS > 200 && t % STEP_MS < 340; float x = 0, y = 0;
    memset(o, 0, sizeof *o);
    switch (k) {
    case 1: case 2: x = 0.95f; y = -0.3f; if (k == 2 && go) o->analog[B_A] = 255; break;
    case 3: case 4: x = dir[s_item][0]; y = dir[s_item][1]; if (k == 4 && go) o->analog[B_A] = 255; break;
    case 5: case 6: case 7: if (go) o->analog[B_RT] = 255; break;
    case 8: if (go) o->analog[B_LT] = 255; break;
    case 9: case 10: y = -1; if (k == 10 && go) o->analog[B_A] = 255; break;
    case 11: case 12: y = 1; if (k == 12 && go) o->analog[B_A] = 255; break;
    case 14: case 15: case 16: if (go) o->analog[B_B] = 255; break;
    }
    o->lx = (SHORT)(x * 32000); o->ly = (SHORT)(y * 32000);
}

static void frame_stats(DWORD now, const Pl *me)
{
    static LARGE_INTEGER f, last; static double sum, worst; static unsigned n, slow, bad; static DWORD t10;
    LARGE_INTEGER c; double ms;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    ms = last.QuadPart ? (c.QuadPart - last.QuadPart) * 1000.0 / f.QuadPart : 0; last = c;
    if (ms > 0 && ms < 5000) { sum += ms; n++; if (ms > worst) worst = ms; if (ms > 33.4) slow++; if (ms > 100) bad++; }
    if (now - t10 < 10000) return;
    if (t10 && n) {
        char map[40]; int i, a = 0, b = 0;
        map_name(map, sizeof map); mem_save();
        for (i = 0; i < s_npl; i++) if (s_pl[i].alive) { if (me && s_pl[i].team == me->team) a++; else b++; }
        fprintf(stderr, "[BOT] %s: %.1f fps, longest %.0f ms, %u over 33 ms, %u over 100 | %s, team %d, health %.0f, frags %.0f, alive %d friends %d enemies, at %.0f %.0f %.0f, seen %d%%\n",
                map, n * 1000.0 / sum, worst, slow, bad, me && me->alive ? "alive" : "dead", me ? me->team : 0, me ? me->health : 0,
                me ? me->frags : 0, a, b, me ? me->pos.x : 0, me ? me->pos.y : 0, me ? me->pos.z : 0, coverage());
#ifdef CS_PGO_RECORD
        {   /* port/CMakeLists.txt: what ran so far, for the profile-guided build */
            extern void __llvm_profile_set_filename(const char *);
            extern int __llvm_profile_write_file(void);
            static char path[600];
            char dir[512];
            if (!path[0] && getenv("CS_PGO_FILE")) { snprintf(path, sizeof path, "%s", getenv("CS_PGO_FILE")); __llvm_profile_set_filename(path); }
            if (!path[0] && cs_data_dir(dir, sizeof dir)) { snprintf(path, sizeof path, "%s/cs.profraw", dir); __llvm_profile_set_filename(path); }
            if (path[0]) __llvm_profile_write_file();
        }
#endif
    }
    t10 = now; sum = worst = 0; n = slow = bad = 0;
}

void cs_bot_tick(void)
{
    static int was_alive, goal = -1, target = -1, unstick; static float frags, health;
    static DWORD t_look, t_plan, t_seen, t_stuck, t_un, t_spawn, t_fire, t_reload, t_jump, t_free; static int no_way; static float free_yaw;
    static int lives, explore, in_area = -1; static DWORD t_scope, t_try, t_last, t_away; static int hit_who; static float hit_frags;
    static V3 at_stuck; static int visible, fired, moved, s_shots; static DWORD t_note;
    DWORD now = GetTickCount();
    Pad o; Pl *me; V3 want, d; float yaw = f32(LOOK_YAW), pitch = f32(LOOK_PITCH), wyaw = yaw, wpitch = 0, move = 0, mx, my, turn_y = 0, turn_p = 0; int i, walking = 0;
    if (!on()) return;
    if (!s_team_off) { const char *e = getenv("RECOMP_CS_BOT_TEAM"); s_team_off = e ? (int)strtol(e, NULL, 0) : 0; if (!s_team_off) s_team_off = 0x1E0; }
    memset(&o, 0, sizeof o);
    look_players(); dump(now);
    me = s_me >= 0 ? &s_pl[s_me] : NULL;
    frame_stats(now, me);
    if (!me || !me->alive || !me->team) {
        if (was_alive) fprintf(stderr, "[BOT] died, frags %.0f\n", me ? me->frags : 0);
        if (was_alive && s_nav_n && in_area >= 0) { s_died[in_area]++; s_mem_dirty = 1; mem_save(); }
        was_alive = 0; target = -1; s_path_n = 0; InterlockedExchange(&s_play_t, 0);
        return;
    }
    nav_look();
    if (!was_alive) { was_alive = 1; moved = 0; goal = -1; explore = coverage() < 60 || (lives & 1); lives++; choose_buy(); t_spawn = now; t_stuck = now; at_stuck = me->pos; frags = me->frags; health = me->health; fprintf(stderr, "[BOT] spawned, team %d\n", me->team); }
    if (me->frags != frags) { fprintf(stderr, "[BOT] frags %.0f\n", me->frags); if (me->frags > frags) { s_wins[s_item]++; s_mem_dirty = 1; } frags = me->frags; }
    health = me->health; (void)health;

    { int in = s_nav_n ? area_at(me->pos) : -1; if (in != in_area) { in_area = in; if (in >= 0 && s_seen[in] < 60000) { s_seen[in]++; s_mem_dirty = 1; } } }
    if (now - t_look > 80) {                     /* who can it see? the nearest of them */
        float bd = 1e9f; int best = -1;
        t_look = now; visible = 0;
        for (i = 0; i < s_npl; i++) {
            Pl *p = &s_pl[i]; float dd;
            if (!p->alive || !p->team || p->team == me->team) continue;
            dd = dist3(p->pos, me->pos);
            if (dd < bd && clear_line(me->eye, p->eye, me->ed)) { bd = dd; best = p->idx; }
        }
        if (best >= 0) { target = best; t_seen = now; visible = 1; }
        else if (now - t_seen > 2500) target = -1;
    }
    /* the way: to the nearest enemy, else anywhere */
    if (s_nav_n && (int)(t_free - now) <= 0 && (s_path_n == 0 || s_path_i >= s_path_n || now - t_plan > 4000)) {
        float bd = 1e9f; int from = area_at(me->pos), en = -1;
        for (i = 0; i < s_npl; i++) if (s_pl[i].alive && s_pl[i].team && s_pl[i].team != me->team) { float dd = dist3(s_pl[i].pos, me->pos); if (dd < bd) { bd = dd; en = i; } }
        if (explore && target < 0 && (int)(t_away - now) <= 0) { if (goal < 0 || s_path_i >= s_path_n) goal = least_seen(from); }
        else if (en >= 0) goal = area_at(s_pl[en].pos);
        else if (goal < 0 || s_path_i >= s_path_n) goal = rand() % (int)s_nav_n;
        t_plan = now;
        if (!find_path(from, goal)) {
            if (explore && goal >= 0 && s_stuck_n[goal] < 60000) { s_stuck_n[goal]++; s_mem_dirty = 1; }     /* no way there */
            goal = -1;
            if (++no_way > 40) {                 /* on top of a crate, say, which the map's areas know no way down from: straight on and off it */
                no_way = 0; t_free = now + 1500; free_yaw = (float)(rand() % 360);
                fprintf(stderr, "[BOT] no way from %.0f %.0f %.0f: straight on\n", me->pos.x, me->pos.y, me->pos.z);
            }
        } else no_way = 0;
    }
    want = me->pos;
    if (s_path_n > 1 && s_path_i < s_path_n) {
        int in = area_at(me->pos), k;
        for (k = s_path_i; k < s_path_n && k < s_path_i + 4; k++) if (s_path[k] == in) { s_path_i = k + 1; break; }
        if (s_path_i < s_path_n) {
            want = portal(s_path[s_path_i - 1], s_path[s_path_i]);
            if (dist2(want, me->pos) < 24) want = vec(area(s_path[s_path_i]) + 0x1C);
        } else want = vec(area(s_path[s_path_n - 1]) + 0x1C);
        walking = dist2(want, me->pos) > 8;
    }
    d.x = want.x - me->pos.x; d.y = want.y - me->pos.y;
    if (walking) { move = atan2f(d.y, d.x) * RAD; wyaw = move; }
    else if ((int)(t_free - now) > 0) { walking = 1; move = wyaw = free_yaw; }
    if (target >= 0 && (int)(t_away - now) <= 0) {   /* fight */
        for (i = 0; i < s_npl; i++) if (s_pl[i].idx == target) break;
        if (i < s_npl && s_pl[i].alive) {
            V3 a = s_pl[i].eye; float dd, tol;
            a.z -= 6; d.x = a.x - me->eye.x; d.y = a.y - me->eye.y; d.z = a.z - me->eye.z;
            dd = sqrtf(d.x * d.x + d.y * d.y); wyaw = atan2f(d.y, d.x) * RAD; wpitch = -atan2f(d.z, dd) * RAD;
            tol = atan2f(14, dd) * RAD + 0.6f;
            if (visible && fabsf(wrap(wyaw - yaw)) < tol && fabsf(wpitch - pitch) < tol + 1) {
                if ((now - t_fire) % 260 < 150) o.analog[B_RT] = 255;
                fired = 1; s_shots++;
                if (!t_try || hit_who != target || hit_frags != me->frags || now - t_last > 1500) { t_try = now; hit_who = target; hit_frags = me->frags; }
                t_last = now;
                if (now - t_try > 3000) { t_try = 0; t_away = now + 1800; t_reload = now; fprintf(stderr, "[BOT] no use shooting number %d from here: closer\n", target); }
            }
            if (visible && now - t_note > 1000) {
                t_note = now;
                fprintf(stderr, "[BOT] fighting number %d at %.0f: aim off by %.1f %.1f (allowed %.1f), fired %d ticks\n", target, dd, wrap(wyaw - yaw), wpitch - pitch, tol, s_shots);
                s_shots = 0;
            }
            /* side to side, once the aim holds; until then it stands */
            if (visible) { walking = dd < 700 && fabsf(wrap(wyaw - yaw)) < tol * 2; move = wyaw + ((now / 900) & 1 ? 90 : -90); }
            {   /* how fast the enemy crosses the view: aim along with it */
                static int who = -1; static float ly, lp, ry, rp; static DWORD lt; float dt = (now - lt) / 1000.0f;
                if (who == target && dt > 0 && dt < 0.3f) { ry += (wrap(wyaw - ly) / dt - ry) * 0.3f; rp += ((wpitch - lp) / dt - rp) * 0.3f; }
                else if (who != target || dt >= 0.3f) ry = rp = 0;
                who = target; ly = wyaw; lp = wpitch; lt = now; turn_y = ry; turn_p = rp;
            }
        } else target = -1;
    } else if (fired && now - t_seen > 2500) { t_reload = now; fired = 0; }
    if (now - t_reload < 200) o.analog[B_X] = 255;
    {   /* four seconds on one spot with nobody to shoot (on a crate above the place it wants to be, say): off in some direction */
        static V3 at; static DWORD t_at;
        if (dist2(me->pos, at) > 40 || visible || now - t_spawn < BUY_MS + 3000) { at = me->pos; t_at = now; }
        else if (now - t_at > 4000) {
            t_at = now; t_free = now + 1500; free_yaw = (float)(rand() % 360); s_path_n = 0; goal = -1;
            fprintf(stderr, "[BOT] idle at %.0f %.0f %.0f: straight on\n", me->pos.x, me->pos.y, me->pos.z);
        }
    }
    /* stuck? jump, then to the side, then another way */
    if (dist2(me->pos, at_stuck) > 8 && now - t_spawn > BUY_MS) moved = 1;          /* not before: the round's start holds everyone */
    if (dist2(me->pos, at_stuck) > 28 || !walking || (!moved && now - t_spawn < BUY_MS + 6000)) {   /* pushed against a crate from the start: stuck too */
        at_stuck = me->pos; t_stuck = now; unstick = 0; }
    else if (now - t_stuck > 700 && now - t_un > 700) {
        t_un = now; unstick++;
        t_jump = now;
        if (unstick == 4 && s_path_i < s_path_n) {
            s_pen[s_path[s_path_i]] += 1500; if (s_stuck_n[s_path[s_path_i]] < 60000) s_stuck_n[s_path[s_path_i]]++;
            s_mem_dirty = 1; s_path_n = 0; if (explore) goal = -1;
            fprintf(stderr, "[BOT] stuck at %.0f %.0f %.0f on the way to %.0f %.0f %.0f\n", me->pos.x, me->pos.y, me->pos.z, want.x, want.y, want.z);
        }
        if (unstick > 5) unstick = 0;
    }
    if (unstick >= 2 && now - t_un < 500) move += unstick & 1 ? 100 : -100;
    if (now - t_jump < 120) o.analog[B_A] = 255;
    if (s_path_i < s_path_n && (MEM8(area(s_path[s_path_i]) + 0x28) & 1) && target < 0) o.analog[B_LT] = 255;   /* a low place: crouch */
    if (s_path_i < s_path_n && want.z > me->pos.z - 36 + 20 && dist2(want, me->pos) < 50 && now - t_jump > 900) t_jump = now;
    /* the sticks */
    {
        static float py, pp; static DWORD pt; float dt = (now - pt) / 1000.0f, vy = 0, vp = 0;   /* how fast it turns: stop in time */
        if (dt > 0 && dt < 0.3f) { vy = wrap(yaw - py) / dt; vp = (pitch - pp) / dt; }
        py = yaw; pp = pitch; pt = now;
        wyaw += turn_y * 0.1f - (vy - turn_y) * 0.045f; wpitch += turn_p * 0.1f - (vp - turn_p) * 0.045f;
        {
        float ey = wrap(wyaw - yaw), ep = wrap(wpitch - pitch), rel = (move - yaw) / RAD;
        o.rx = (SHORT)(stick(-ey, target >= 0 ? 13.0f : 24.0f) * 32767); o.ry = (SHORT)(stick(-ep, target >= 0 ? 13.0f : 24.0f) * 32767);
        mx = walking ? -sinf(rel) : 0; my = walking ? cosf(rel) : 0;
        o.lx = (SHORT)(mx * 32767); o.ly = (SHORT)(my * 32767);
        }
    }
    if (now - t_spawn < BUY_MS) buy(&o, now - t_spawn);
    else if (unstick && now - t_un > 250 && now - t_un < 400) o.analog[B_B] = 255;      /* a menu may be open */
    else {                                       /* that B, with no menu open, looks through the scope: out again */
        float fov = f32(me->ed + 0x80 + V_FOV);
        if (fov > 1 && fov < 80 && now - t_scope > 700) { t_scope = now; fprintf(stderr, "[BOT] scope %.0f: out\n", fov); }
        if (now - t_scope < 150) o.analog[B_B] = 255;
    }
    s_out = o;
    InterlockedExchange(&s_play_t, (LONG)(now ? now : 1));
}

void cs_bot_pad(void *state)
{
    static DWORD pk; static DWORD quiet;
    Pad *p = (Pad *)state; DWORD now = GetTickCount(), t = (DWORD)s_play_t;
    int i;
    if (!on()) return;
    if (t && now - t < 1000) {
        quiet = 0;
        p->buttons |= s_out.buttons;
        for (i = 0; i < 8; i++) if (s_out.analog[i]) p->analog[i] = s_out.analog[i];
        p->lx = s_out.lx; p->ly = s_out.ly; p->rx = s_out.rx; p->ry = s_out.ry;
    } else {                                     /* a menu, or dead: A gets through all of them */
        if (!quiet) quiet = now;
        if ((now - quiet) % 1600 > 1450) p->analog[B_A] = 255;
        if (now - quiet > 40000 && (now - quiet) % 7000 > 6850) p->buttons |= 0x0010;     /* START, when A does not */
    }
    p->packet += ++pk;
}
#endif
