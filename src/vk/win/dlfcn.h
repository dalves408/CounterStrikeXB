/* dlfcn.h - for Visual C++: the module an address is in (vk_core.c's profiling aids). */
#ifndef CS_VK_WIN_DLFCN_H
#define CS_VK_WIN_DLFCN_H
#include <windows.h>
typedef struct { void *dli_fbase; } Dl_info;
static __inline int dladdr(const void *a, Dl_info *d)
{
    HMODULE m = NULL;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m)) return 0;
    d->dli_fbase = (void *)m;
    return 1;
}
#endif
