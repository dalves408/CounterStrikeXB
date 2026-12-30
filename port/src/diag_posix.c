/* diag_posix.c - what a player's problem report needs, on Linux and Android (src/cs_diag.c is Windows'): the [BUILD]
 * line and the freeze report, every thread's frames when no frame came for 10 s. Crashes: main_posix.c. */
#include <windows.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/utsname.h>
#include "cs_diag.h"
#include "cs_overlay.h"
#include "port.h"

extern unsigned cs_d3d11_frames(void);

void cs_diag_log_start(const char *data_dir) { (void)data_dir; }
void cs_diag_install_crash_filter(void) { port_crash_reports(); }
void cs_diag_log_video(const char *why) { (void)why; }
void cs_diag_frame(void) {}
void cs_diag_flush(void) { fflush(stdout); fflush(stderr); }

void cs_diag_where(const void *addr, char *out, size_t n)
{
    Dl_info di;
    memset(&di, 0, sizeof di);
    dladdr(addr, &di);
    snprintf(out, n, "%s+0x%lX", di.dli_sname ? di.dli_sname : "counterstrikexb",
             (unsigned long)((uintptr_t)addr - (uintptr_t)(di.dli_sname ? di.dli_saddr : di.dli_fbase)));
}

void cs_diag_build_line(void)
{
    struct utsname u;
    memset(&u, 0, sizeof u);
    uname(&u);
    fprintf(stderr, "[BUILD] counterstrikexb %s %s | %s %s | %ld CPUs\n", __DATE__, __TIME__, u.sysname, u.machine, sysconf(_SC_NPROCESSORS_ONLN));
}

static unsigned s_secs;
static int s_verbose;
static void *watch(void *u)
{
    unsigned last = 0, still = 0, said = 0;
    (void)u;
    for (;;) {
        unsigned f;
        sleep(1);
        f = cs_d3d11_frames();
        if (f != last || (!f && !s_verbose) || cs_overlay_active()) {
            if (said) fprintf(stderr, "[FREEZE] frames move again after %u s\n", still);
            last = f; still = said = 0;
            continue;
        }
        still++;
        if (still == s_secs || still == s_secs + 20) {
            fprintf(stderr, "[FREEZE] no frame for %u s (frame %u)\n", still, f);
            port_dump_threads();
            said = 1;
        }
    }
    return NULL;
}

void cs_diag_start(unsigned freeze_secs, int verbose)
{
    pthread_t t;
    s_secs = freeze_secs; s_verbose = verbose;
    if (!pthread_create(&t, NULL, watch, NULL)) pthread_detach(t);
}
