/* cs_vk_win.c - the Vulkan renderer's window on Windows (vk/vk_host.h): the toolkit's own game window. The menus are
 * windows of their own over it (cs_overlay.c), so there are no layers to draw. */
#include <windows.h>
#include "vk/volk_win.h"
#include "vk/vk_core.h"
#include "vk/vk_host.h"

extern void *xbox_FramebufferWindowHwnd(void);

const char *const *vkr_desktop_instance_exts(uint32_t *n)
{
    static const char *const e[3] = { "VK_KHR_surface", "VK_KHR_win32_surface", "VK_KHR_get_surface_capabilities2" };   /* the last for VK_EXT_full_screen_exclusive */
    *n = 3;
    return e;
}
int vkr_window_surface(void *instance, void *out)
{
    VkWin32SurfaceCreateInfoKHR ci = { VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
    ci.hinstance = GetModuleHandleA(NULL);
    ci.hwnd = (HWND)xbox_FramebufferWindowHwnd();
    return ci.hwnd && vkCreateWin32SurfaceKHR && vkCreateWin32SurfaceKHR((VkInstance)instance, &ci, NULL, (VkSurfaceKHR *)out) == VK_SUCCESS;
}
void vkr_window_size(int *w, int *h)
{
    RECT r = { 0, 0, 0, 0 };
    HWND g = (HWND)xbox_FramebufferWindowHwnd();
    if (g && !IsIconic(g)) GetClientRect(g, &r);
    *w = r.right; *h = r.bottom;
}
unsigned vkr_window_epoch(void)
{
    static HWND had;
    static unsigned n;
    HWND g = (HWND)xbox_FramebufferWindowHwnd();
    if (g != had) { had = g; n++; }
    return n;
}
int  vkr_host_layers(VkrLayer *out, int max) { (void)out; (void)max; return 0; }
void vkr_host_layers_done(void) {}
int cs_vk_win_shows(void) { return vkGetPhysicalDeviceWin32PresentationSupportKHR && vkGetPhysicalDeviceWin32PresentationSupportKHR(vkr.phys, vkr.qfam); }
