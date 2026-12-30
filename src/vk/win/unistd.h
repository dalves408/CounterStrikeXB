/* unistd.h - for Visual C++: the three things vk_core.c asks sysconf. */
#ifndef CS_VK_WIN_UNISTD_H
#define CS_VK_WIN_UNISTD_H
#include <windows.h>
enum { _SC_NPROCESSORS_ONLN, _SC_NPROCESSORS_CONF, _SC_PAGESIZE, _SC_PHYS_PAGES };
static __inline long sysconf(int what)
{
    SYSTEM_INFO si;
    MEMORYSTATUSEX m;
    GetSystemInfo(&si);
    if (what == _SC_NPROCESSORS_ONLN || what == _SC_NPROCESSORS_CONF) return (long)si.dwNumberOfProcessors;
    if (what == _SC_PAGESIZE) return (long)si.dwPageSize;
    m.dwLength = sizeof m;
    if (!GlobalMemoryStatusEx(&m)) return 0;
    return (long)(m.ullTotalPhys / si.dwPageSize);
}
#endif
