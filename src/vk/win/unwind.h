/* unwind.h - for Visual C++: the call stack vk_core.c's profiling aids ask for. */
#ifndef CS_VK_WIN_UNWIND_H
#define CS_VK_WIN_UNWIND_H
#include <windows.h>
#include <stdint.h>
typedef enum { _URC_NO_REASON, _URC_END_OF_STACK } _Unwind_Reason_Code;
struct _Unwind_Context { void *pc; };
#define _Unwind_GetIP(c) ((uintptr_t)(c)->pc)
static __inline void _Unwind_Backtrace(_Unwind_Reason_Code (*cb)(struct _Unwind_Context *, void *), void *arg)
{
    void *pc[16];
    USHORT i, n = CaptureStackBackTrace(0, 16, pc, NULL);
    for (i = 0; i < n; i++) { struct _Unwind_Context c; c.pc = pc[i]; if (cb(&c, arg) != _URC_NO_REASON) break; }
}
#endif
