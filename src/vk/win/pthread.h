/* pthread.h - the few POSIX threads, clock and compiler names the Vulkan core uses, on Windows' own (Visual C++). */
#ifndef CS_VK_WIN_PTHREAD_H
#define CS_VK_WIN_PTHREAD_H
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <process.h>
#include <intrin.h>
#include <time.h>
#include <stdint.h>
#include <string.h>

typedef SRWLOCK pthread_mutex_t;
typedef CONDITION_VARIABLE pthread_cond_t;
typedef DWORD pthread_t;
typedef struct { unsigned stack; } pthread_attr_t;
typedef int pthread_condattr_t;
#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT
#define PTHREAD_COND_INITIALIZER CONDITION_VARIABLE_INIT
#define PTHREAD_CREATE_DETACHED 1
#ifndef ETIMEDOUT
#define ETIMEDOUT 138
#endif
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1

static __inline int clock_gettime(int id, struct timespec *t)       /* both clocks are the monotonic one: waits use the same */
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    (void)id;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    t->tv_sec = (time_t)(c.QuadPart / f.QuadPart);
    t->tv_nsec = (long)((c.QuadPart % f.QuadPart) * 1000000000 / f.QuadPart);
    return 0;
}
static __inline int pthread_mutex_init(pthread_mutex_t *m, void *a) { (void)a; InitializeSRWLock(m); return 0; }
static __inline int pthread_mutex_lock(pthread_mutex_t *m) { AcquireSRWLockExclusive(m); return 0; }
static __inline int pthread_mutex_unlock(pthread_mutex_t *m) { ReleaseSRWLockExclusive(m); return 0; }
static __inline int pthread_condattr_init(pthread_condattr_t *a) { *a = 0; return 0; }
static __inline int pthread_condattr_setclock(pthread_condattr_t *a, int id) { *a = id; return 0; }
static __inline int pthread_cond_init(pthread_cond_t *c, pthread_condattr_t *a) { (void)a; InitializeConditionVariable(c); return 0; }
static __inline int pthread_cond_signal(pthread_cond_t *c) { WakeConditionVariable(c); return 0; }
static __inline int pthread_cond_broadcast(pthread_cond_t *c) { WakeAllConditionVariable(c); return 0; }
static __inline int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) { SleepConditionVariableSRW(c, m, INFINITE, 0); return 0; }
static __inline int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *until)
{
    struct timespec n;
    long long ms;
    clock_gettime(CLOCK_MONOTONIC, &n);
    ms = (long long)(until->tv_sec - n.tv_sec) * 1000 + (until->tv_nsec - n.tv_nsec + 999999) / 1000000;
    return SleepConditionVariableSRW(c, m, ms > 0 ? (DWORD)ms : 0, 0) ? 0 : ETIMEDOUT;
}
static __inline int pthread_attr_init(pthread_attr_t *a) { a->stack = 0; return 0; }
static __inline int pthread_attr_destroy(pthread_attr_t *a) { (void)a; return 0; }
static __inline int pthread_attr_setstacksize(pthread_attr_t *a, size_t n) { a->stack = (unsigned)n; return 0; }
static __inline int pthread_attr_setdetachstate(pthread_attr_t *a, int s) { (void)a; (void)s; return 0; }
typedef struct { void *(*fn)(void *); void *arg; } cs_vk_start;
static unsigned __stdcall cs_vk_thread(void *p) { cs_vk_start s = *(cs_vk_start *)p; free(p); s.fn(s.arg); return 0; }
static __inline int pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*fn)(void *), void *arg)   /* always detached */
{
    cs_vk_start *s = (cs_vk_start *)malloc(sizeof *s);
    unsigned id = 0;
    uintptr_t h;
    if (!s) return 1;
    s->fn = fn; s->arg = arg;
    h = _beginthreadex(NULL, a ? a->stack : 0, cs_vk_thread, s, 0, &id);
    if (!h) { free(s); return 1; }
    CloseHandle((HANDLE)h);
    if (t) *t = id;
    return 0;
}
static __inline int pthread_detach(pthread_t t) { (void)t; return 0; }
static __inline pthread_t pthread_self(void) { return GetCurrentThreadId(); }
static __inline int pthread_equal(pthread_t a, pthread_t b) { return a == b; }

#define __builtin_ia32_pause() _mm_pause()
#define __builtin_return_address(n) _ReturnAddress()
#define __sync_add_and_fetch(p, v) (_InterlockedExchangeAdd((volatile long *)(p), (long)(v)) + (long)(v))
#define strdup _strdup
#include <malloc.h>
static __inline int posix_memalign(void **p, size_t a, size_t n) { return (*p = _aligned_malloc(n, a)) ? 0 : 12; }   /* never freed (vk_cmdq.h) */
#endif
