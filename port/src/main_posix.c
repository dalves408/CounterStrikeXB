/* main_posix.c - the start-up for Linux and Android: src/main.c's WinMain, in the same order (each step is explained
 * there). The game files are in game_files beside the program, in the current folder, or in $CS_GAME_DIR. */
#include <windows.h>
#include <dirent.h>
#include <dlfcn.h>
#include <locale.h>
#include <pthread.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include "kernel.h"
#include "xbox_memory_layout.h"
#include "recomp_types.h"
#include "port.h"
#include "cs_account.h"
#include "cs_content.h"
#include "cs_diag.h"
#include "cs_gpu.h"
#include "cs_keys.h"
#include "cs_launch.h"
#include "cs_mouse.h"
#include "cs_overlay.h"
#include "cs_settings.h"
#include "cs_voice.h"
#include "cs_wide.h"

#ifndef RECOMP_REGS_SLOT   /* Android: port/include/recomp_regs.h */
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi;
#endif
extern ptrdiff_t g_xbox_mem_offset;
extern volatile uint32_t g_icall_trace[16], g_icall_trace_idx;
typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);
extern MCPXAPUState *g_apu_state;
extern int  xbox_PosixMmioFault(void *ucv, uintptr_t fault);
extern void xbe_entry_point(void);
extern char __executable_start[] __attribute__((weak));

static char s_game[1024];
static void *s_xbe;
static size_t s_xbe_size;

static void *flusher(void *u) { (void)u; for (;;) { usleep(250000); fflush(stderr); } return NULL; }

static void host_regs(const ucontext_t *uc, uintptr_t *pc, uintptr_t *fp, uintptr_t *sp)
{
#if defined(__aarch64__)
    *pc = (uintptr_t)uc->uc_mcontext.pc; *fp = (uintptr_t)uc->uc_mcontext.regs[29]; *sp = (uintptr_t)uc->uc_mcontext.sp;
#else
    *pc = (uintptr_t)uc->uc_mcontext.gregs[REG_RIP]; *fp = (uintptr_t)uc->uc_mcontext.gregs[REG_RBP]; *sp = (uintptr_t)uc->uc_mcontext.gregs[REG_RSP];
#endif
}

/* The chain of host frames, then what looks like return addresses on this thread's guest stack. */
static int chain(char *o, int n, int k, uintptr_t pc, uintptr_t fp, uintptr_t sp)
{
    uintptr_t base = (uintptr_t)__executable_start;
    int i, shown = 0;
    k += snprintf(o + k, (size_t)(n - k), " %lx", (unsigned long)(pc - base));
    for (i = 0; i < 24 && k < n - 24 && fp > sp && fp < sp + (1u << 20) && !(fp & 7); i++) {
        uintptr_t *f = (uintptr_t *)fp;
        k += snprintf(o + k, (size_t)(n - k), " %lx", (unsigned long)(f[1] - base));
        if (f[0] <= fp) break;
        fp = f[0];
    }
    if (g_xbox_mem_offset && g_esp > 0x10000u && g_esp < 0x08000000u - 1024u) {
        const uint32_t *g = (const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
        k += snprintf(o + k, (size_t)(n - k), " | guest");
        for (i = 0; i < 200 && shown < 16 && k < n - 12; i++)
            if (g[i] > g_xbox_code_lo && g[i] < g_xbox_code_hi) { k += snprintf(o + k, (size_t)(n - k), " %08X", g[i]); shown++; }
    }
    return k;
}

/* Hardware registers are answered by their faults; any other fault is a crash, reported and then left to the system. */
static __thread int t_in_report;
static void on_fault(int sig, siginfo_t *si, void *ucv)
{
    int e = errno, i, k = 0;
    char line[1400];
    uintptr_t pc, fp, sp;
    Dl_info di;
    if (!t_in_report && (sig == SIGSEGV || sig == SIGBUS) && xbox_PosixMmioFault(ucv, (uintptr_t)si->si_addr)) { errno = e; return; }
    if (!t_in_report) {
        t_in_report = 1;
        host_regs((ucontext_t *)ucv, &pc, &fp, &sp);
        memset(&di, 0, sizeof di);
        dladdr((void *)pc, &di);
        fprintf(stderr, "[CRASH] signal %d at %s, address %p, guest 0x%08X\n", sig, di.dli_sname ? di.dli_sname : "?",
                si->si_addr, (uint32_t)((uintptr_t)si->si_addr - (uintptr_t)g_xbox_mem_offset));
        fprintf(stderr, "  eax=%08X ecx=%08X edx=%08X ebx=%08X esi=%08X edi=%08X esp=%08X\n", g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_esp);
        fprintf(stderr, "  recent indirect calls:");
        for (i = 0; i < 16; i++) fprintf(stderr, " %08X", g_icall_trace[(g_icall_trace_idx + i) & 15]);
        fprintf(stderr, "\n");
        fflush(stderr);
        k = chain(line, sizeof line, 0, pc, fp, sp);
        fprintf(stderr, "  called from:%.*s\n", k, line);
        cs_diag_flush();
    }
    signal(sig, SIG_DFL);      /* the instruction runs again, and the system takes it (core dump, tombstone) */
}

void port_crash_reports(void)
{
    static const int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
    struct sigaction sa;
    size_t i;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
    for (i = 0; i < sizeof sigs / sizeof sigs[0]; i++) sigaction(sigs[i], &sa, NULL);
}

static void on_where(int sig, siginfo_t *si, void *ucv)
{
    char name[32] = "", line[1400];
    uintptr_t pc, fp, sp;
    int k, e = errno;
    (void)sig; (void)si;
    host_regs((ucontext_t *)ucv, &pc, &fp, &sp);
    syscall(SYS_prctl, 16 /* PR_GET_NAME */, name, 0, 0, 0);
    k = snprintf(line, sizeof line, "[WHERE] %d %s:", (int)syscall(SYS_gettid), name);
    k = chain(line, sizeof line - 2, k, pc, fp, sp);
    if (k > (int)sizeof line - 2) k = (int)sizeof line - 2;
    line[k++] = '\n';
    if (write(2, line, (size_t)k) < 0) { }
    errno = e;
}

void port_dump_threads(void)
{
    struct sigaction sa;
    struct dirent *t;
    DIR *d = opendir("/proc/self/task");
    if (!d) return;
    fflush(stderr);
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_where; sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGUSR2, &sa, NULL);
    while ((t = readdir(d)) != NULL)
        if (t->d_name[0] != '.' && atoi(t->d_name) != (int)syscall(SYS_gettid)) {
            syscall(SYS_tgkill, getpid(), atoi(t->d_name), SIGUSR2);
            usleep(3000);
        }
    closedir(d);
}

/* CS_STACKS=<seconds> (tests): that long after the start, and again each time as long, where every thread is. */
static void *where_thread(void *u) { for (;;) { sleep((unsigned)(uintptr_t)u); fprintf(stderr, "[WHERE] ----\n"); port_dump_threads(); } return NULL; }

static int load_xbe(const char *dir)
{
    char p[1100];
    FILE *f;
    long n;
    snprintf(p, sizeof p, "%s/default.xbe", dir);
    if (!(f = fopen(p, "rb"))) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    s_xbe = n > 0 ? malloc((size_t)n) : NULL;
    s_xbe_size = (size_t)n;
    if (!s_xbe || fread(s_xbe, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(s_xbe); s_xbe = NULL; return 0; }
    fclose(f);
    return 1;
}

static int guest_main(void)
{
    const uint8_t *x = (const uint8_t *)s_xbe;
    uint32_t base, cert, ver;
    const char *e;

    cs_keys_startup();
    cs_settings_startup();
    if (!x) {                                       /* the first start: from the player's disc image */
        extern int port_first_run(const char *dest);
        const char *h = getenv("RECOMP_HEADLESS");
        if (h && *h && *h != '0') { port_fatal("The game files are missing."); return 1; }
        snprintf(s_game, sizeof s_game, "%s/CounterStrikeXB/game_files", getenv("LOCALAPPDATA"));
        if (!port_first_run(s_game) || !load_xbe(s_game)) return 1;
        x = (const uint8_t *)s_xbe;
    }
    base = s_xbe_size >= 0x180 ? *(const uint32_t *)(x + 0x104) : 0;
    cert = s_xbe_size >= 0x180 ? *(const uint32_t *)(x + 0x118) - base : 0;
    ver = cert && cert + 0xB0 <= s_xbe_size ? *(const uint32_t *)(x + cert + 0xAC) : 0;
    if (ver != 257) {
        fprintf(stderr, "[CS2] default.xbe has certificate version %u, not the title update's 257\n", ver);
        port_fatal("The game files are not the updated version this program needs.");
        return 1;
    }

    if ((e = getenv("RECOMP_FULLSCREEN")) != NULL && *e == '1') { extern void port_window_fullscreen(int); port_window_fullscreen(1); }
    cs_voice_startup();
    cs_voice_apply();
    cs_content_install();
    cs_overlay_init();

    xbox_SetMapSize(128u * 1024u * 1024u);
    if (!xbox_MemoryLayoutInit(s_xbe, s_xbe_size)) { port_fatal("The game's memory could not be set up."); return 1; }
    g_xbox_mem_offset = xbox_GetMemoryOffset();
    port_crash_reports();
    if ((e = getenv("CS_STACKS")) != NULL && atoi(e) > 0) {
        pthread_t w;
        if (!pthread_create(&w, NULL, where_thread, (void *)(uintptr_t)atoi(e))) pthread_detach(w);
    }
    { extern void xbox_OhciInit(void); xbox_OhciInit(); }
    { extern void xbox_NvnetInit(void); xbox_NvnetInit(); }
    cs_gpu_init();
    g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
    fprintf(stderr, "[BOOT] emulated APU %s\n", g_apu_state ? "up" : "FAILED to initialise");
    xbox_kernel_init();
    { extern void xbox_path_init(const char *, const char *); e = getenv("CS_SAVE_ROOT"); xbox_path_init(s_game, e && *e ? e : NULL); }
    xbox_kernel_bridge_init();
    cs_launch_restore();
    cs_mouse_init();
    cs_wide_init();
    g_esp = XBOX_STACK_TOP;
    { extern int recomp_dispatch_init(void); if (!recomp_dispatch_init()) fprintf(stderr, "[BOOT] flat dispatch unavailable; indirect calls will use the binary search\n"); }
    xbox_WatchdogStart();
    fprintf(stderr, "[BOOT] starting the game, guest memory at %p\n", (void *)g_xbox_mem_offset);
    xbe_entry_point();
    xbox_kernel_shutdown();
    return 0;
}

/* The player's folder, CounterStrikeXB in $XDG_DATA_HOME or ~/.local/share: settings.ini and keymap.ini (cs_settings_path
 * asks for LOCALAPPDATA), and the saves in it, as on Windows. */
static void player_folders(void)
{
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    char d[1024], p[1100];
    if (!getenv("LOCALAPPDATA")) {
        if (x && *x == '/') snprintf(d, sizeof d, "%s", x);
        else {
            snprintf(d, sizeof d, "%s/.local", h && *h ? h : "."); mkdir(d, 0755);
            snprintf(d, sizeof d, "%s/.local/share", h && *h ? h : ".");
        }
        mkdir(d, 0755);
        setenv("LOCALAPPDATA", d, 1);
    }
    if (!getenv("CS_SAVE_ROOT")) {
        snprintf(p, sizeof p, "%s/CounterStrikeXB", getenv("LOCALAPPDATA")); mkdir(p, 0755);
        snprintf(p, sizeof p, "%s/CounterStrikeXB/SaveData", getenv("LOCALAPPDATA")); mkdir(p, 0755);
        setenv("CS_SAVE_ROOT", p, 1); setenv("RECOMP_SAVE_DIR", p, 1);
    }
    if (!getenv("RECOMP_DISK_CONFIG")) { snprintf(p, sizeof p, "%s/CounterStrikeXB/drive_config.bin", getenv("LOCALAPPDATA")); setenv("RECOMP_DISK_CONFIG", p, 1); }
}

int cs_port_main(int argc, char **argv)
{
    static const char *const defs[][2] = {      /* as in main.c */
        { "RECOMP_USB", "1" }, { "RECOMP_KEYBOARD", "1" }, { "RECOMP_FB_WINDOW", "1" }, { "RECOMP_D3D_PRESENT", "1" },
        { "RECOMP_PB_EXEC", "1" }, { "RECOMP_CONTIG_AVOID_IMAGE", "1" }, { "RECOMP_AC97_READY", "1" },
        { "RECOMP_VBLANK", "paced" }, { "RECOMP_NET", "1" }, { "RECOMP_DISPATCH_GATE", "1" }, { "RECOMP_TITLE_KEVENTS", "1" },
    };
    static char errbuf[1 << 16];
    const char *e = getenv("CS_GAME_DIR"), *h = getenv("RECOMP_HEADLESS");
    char dir[1024], *s;
    pthread_t th;
    size_t i;

    __argc = argc; __argv = argv;
    setlocale(LC_ALL, "C");
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, errbuf, _IOFBF, sizeof errbuf);
    if (!pthread_create(&th, NULL, flusher, NULL)) pthread_detach(th);
    player_folders();
    cs_diag_build_line();
    for (i = 0; i < sizeof defs / sizeof defs[0]; i++) if (!getenv(defs[i][0])) setenv(defs[i][0], defs[i][1], 1);
    { const char *sd = getenv("RECOMP_STALL_DUMP"); if (sd && atoi(sd) > 0) cs_diag_start((unsigned)atoi(sd), 1); else cs_diag_start(10, 0); }

    GetModuleFileNameA(NULL, dir, sizeof dir);
    if ((s = strrchr(dir, '\\')) != NULL || (s = strrchr(dir, '/')) != NULL) *s = 0;
    if (e && *e) { snprintf(s_game, sizeof s_game, "%s", e); load_xbe(s_game); }
    if (!s_xbe) { snprintf(s_game, sizeof s_game, "%s/game_files", dir); load_xbe(s_game); }
    if (!s_xbe) { snprintf(s_game, sizeof s_game, "game_files"); load_xbe(s_game); }

    if (!s_xbe) { snprintf(s_game, sizeof s_game, "%s/CounterStrikeXB/game_files", getenv("LOCALAPPDATA")); load_xbe(s_game); }

    if (h && *h && *h != '0') return guest_main();
    return port_window_main(guest_main);
}

#ifndef __ANDROID__
int port_prepare(int argc, char **argv);
int main(int argc, char **argv) { return argc > 1 && !strcmp(argv[1], "--prepare") ? port_prepare(argc, argv) : cs_port_main(argc, argv); }
void port_fatal(const char *text) { fprintf(stderr, "%s\n", text); fflush(stderr); }
#endif
