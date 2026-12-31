/* vk_output.c - the swapchain (Halo 2's, drawn into instead of copied to). The game's thread calls it.
 * Tests: CS_FRAME_DIR=<dir> writes every CS_FRAME_EVERY'th (default 60) picture as a .bmp; CS_WINDOW=<w>x<h> is the
 * size without a window (1280x720). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif
#include "vk_output.h"
#include "vk_cmdq.h"
#include "vk_host.h"
#define OUT_LOG(...) fprintf(stderr, "[VKR] " __VA_ARGS__)

#define MAX_SC 64                       /* some phones' drivers make more images than asked for */
static VkSurfaceKHR s_surface;
static VkSwapchainKHR s_sc;
static VkFormat s_format;
static VkExtent2D s_extent;
static VkImage s_img[MAX_SC];
static VkrImage *s_wrap[MAX_SC];
static uint32_t s_n, s_i, s_idx;
static VkSemaphore s_acquired[MAX_SC], s_rendered[MAX_SC];
static int s_broken, s_vsync = 1, s_can_read, s_ask_w, s_ask_h;
static unsigned s_epoch;
static VkrImage *s_off, *s_cur;

void vkp_set_vsync(int on) { on = on != 0; if (on != s_vsync) { s_vsync = on; s_broken = 1; } }

static void swapchain_destroy(void)
{
    uint32_t i;
    if (!s_sc) return;
    vkr_wait_idle();
    vkq_drain();
    for (i = 0; i < s_n; i++) { vkr_image_unwrap(s_wrap[i]); s_wrap[i] = NULL; }
    for (i = 0; i < MAX_SC; i++) {
        if (s_acquired[i]) vkDestroySemaphore(vkr.dev, s_acquired[i], NULL);
        if (s_rendered[i]) vkDestroySemaphore(vkr.dev, s_rendered[i], NULL);
        s_acquired[i] = s_rendered[i] = VK_NULL_HANDLE;
    }
    vkDestroySwapchainKHR(vkr.dev, s_sc, NULL);
    s_sc = VK_NULL_HANDLE;
    s_n = 0;
}

static VkPresentModeKHR present_mode(void)
{
    VkPresentModeKHR m[16];
    uint32_t i, n = 16;
    int mailbox = 0, immediate = 0;
    if (s_vsync) return VK_PRESENT_MODE_FIFO_KHR;
    vkGetPhysicalDeviceSurfacePresentModesKHR(vkr.phys, s_surface, &n, m);
    for (i = 0; i < n; i++) {
        if (m[i] == VK_PRESENT_MODE_MAILBOX_KHR) mailbox = 1;
        if (m[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) immediate = 1;
    }
    return mailbox ? VK_PRESENT_MODE_MAILBOX_KHR : immediate ? VK_PRESENT_MODE_IMMEDIATE_KHR : VK_PRESENT_MODE_FIFO_KHR;
}

static uint32_t held(uint32_t v, uint32_t lo, uint32_t hi) { return v < lo ? lo : hi && v > hi ? hi : v; }

static int swapchain_create(void)
{
    VkSurfaceCapabilitiesKHR caps;
    VkSurfaceFormatKHR f[64];
    VkSwapchainCreateInfoKHR ci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkBool32 ok = VK_FALSE;
    uint32_t i, nf = 64;
    int w = 0, h = 0;

    vkGetPhysicalDeviceSurfaceSupportKHR(vkr.phys, vkr.qfam, s_surface, &ok);
    if (!ok) { OUT_LOG("this graphics card cannot show pictures in the window\n"); return 0; }
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(vkr.phys, s_surface, &caps) != VK_SUCCESS) return 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(vkr.phys, s_surface, &nf, f);
    if (!nf) return 0;
    for (i = 0; i < nf; i++) if (f[i].format == VK_FORMAT_R8G8B8A8_UNORM || f[i].format == VK_FORMAT_B8G8R8A8_UNORM) break;
    if (i == nf) i = 0;
    s_format = f[i].format; ci.imageColorSpace = f[i].colorSpace;
    vkr_window_size(&w, &h);
    s_ask_w = w; s_ask_h = h;
    s_extent = caps.currentExtent;
    if (s_extent.width == 0xFFFFFFFFu) {                /* Wayland leaves the size to the program */
        s_extent.width = held(w > 0 ? (uint32_t)w : 1280, caps.minImageExtent.width, caps.maxImageExtent.width);
        s_extent.height = held(h > 0 ? (uint32_t)h : 720, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (!s_extent.width || !s_extent.height) return 0;  /* minimised */
    ci.surface = s_surface;
    ci.minImageCount = caps.minImageCount + 1 < 3 ? 3 : caps.minImageCount + 1;
    if (caps.maxImageCount && ci.minImageCount > caps.maxImageCount) ci.minImageCount = caps.maxImageCount;
    ci.imageFormat = s_format;
    ci.imageExtent = s_extent;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    s_can_read = getenv("CS_FRAME_DIR") && (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    if (s_can_read) ci.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
    ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    ci.presentMode = present_mode();
    ci.clipped = VK_TRUE;
#ifdef _WIN32
    {   /* a window that fills the screen stays a window: the menus are windows over it (cs_overlay.c) */
        static VkSurfaceFullScreenExclusiveInfoEXT fx = { VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT };
        fx.fullScreenExclusive = VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT;
        if (vkr_has_ext("VK_EXT_full_screen_exclusive")) ci.pNext = &fx;
    }
#endif
    if (vkCreateSwapchainKHR(vkr.dev, &ci, NULL, &s_sc) != VK_SUCCESS) { s_sc = VK_NULL_HANDLE; OUT_LOG("no swapchain\n"); return 0; }
    s_n = MAX_SC;
    if (vkGetSwapchainImagesKHR(vkr.dev, s_sc, &s_n, s_img) != VK_SUCCESS || !s_n) {
        vkDestroySwapchainKHR(vkr.dev, s_sc, NULL); s_sc = VK_NULL_HANDLE; s_n = 0;
        return 0;
    }
    for (i = 0; i < s_n; i++) s_wrap[i] = vkr_image_wrap(s_img[i], s_format, s_extent.width, s_extent.height);
    for (i = 0; i < MAX_SC; i++) { vkCreateSemaphore(vkr.dev, &sci, NULL, &s_acquired[i]); vkCreateSemaphore(vkr.dev, &sci, NULL, &s_rendered[i]); }
    OUT_LOG("window %ux%u, %u images, format %d, %s\n", s_extent.width, s_extent.height, s_n, (int)s_format,
            ci.presentMode == VK_PRESENT_MODE_FIFO_KHR ? "VSync" : ci.presentMode == VK_PRESENT_MODE_MAILBOX_KHR ? "no VSync (mailbox)" : "no VSync (immediate)");
    return 1;
}

static int window_ready(void)
{
    int w = 0, h = 0;
    unsigned e = vkr_window_epoch();
    if (s_surface && e != s_epoch) { swapchain_destroy(); vkDestroySurfaceKHR(vkr.inst, s_surface, NULL); s_surface = VK_NULL_HANDLE; }
    if (!s_surface) {
        s_epoch = e;
        if (!vkr_window_surface((void *)vkr.inst, (void *)&s_surface) || !s_surface) { s_surface = VK_NULL_HANDLE; return 0; }
    }
    vkr_window_size(&w, &h);
    if (s_sc && (w != s_ask_w || h != s_ask_h)) s_broken = 1;
    if (s_broken) { swapchain_destroy(); s_broken = 0; }
    return s_sc || swapchain_create();
}

#ifdef __ANDROID__
static VkrImage *window_image(void);
#endif
VkrImage *vkp_begin(void)
{
    VkResult r;
    double t;
    s_cur = NULL;
    if (!vkr.has_window) {
        if (!s_off) {
            int w = 1280, h = 720;
            const char *e = getenv("CS_WINDOW");
            if (e) sscanf(e, "%dx%d", &w, &h);
            s_off = vkr_image_create((uint32_t)w, (uint32_t)h, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, VKR_IMG_COLOR, 1);
        }
        return s_cur = s_off;
    }
#ifdef __ANDROID__
    if (!vkr_window_hold()) return NULL;        /* until vkp_end, or below */
    if (!(s_cur = window_image())) vkr_window_release();
    return s_cur;
}
static VkrImage *window_image(void)
{
    VkResult r;
    double t;
#endif
    if (!window_ready()) return NULL;
    vkr_submit();                       /* the frame itself starts now: only what draws on the window waits for its image */
    t = vkr_t0();
    r = vkAcquireNextImageKHR(vkr.dev, s_sc, UINT64_MAX, s_acquired[s_i], VK_NULL_HANDLE, &s_idx);
    vkr_t1(VKR_T_PRESENT, t);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { s_broken = 1; return NULL; }
    s_cur = s_wrap[s_idx];
    if (!s_cur) return NULL;
    vkr_image_layout(s_cur, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    return s_cur;
}

static void write_bmp(const char *path, const uint8_t *px, uint32_t pitch, uint32_t w, uint32_t h, int bgra)
{
    uint8_t hd[54] = { 'B', 'M' };
    uint32_t y, x, sz = 54 + w * h * 4, v;
    int32_t nh = -(int32_t)h;
    uint8_t *line = (uint8_t *)malloc((size_t)w * 4);
    FILE *f = fopen(path, "wb");
    if (f && line) {
        memcpy(hd + 2, &sz, 4); hd[10] = 54; hd[14] = 40;
        memcpy(hd + 18, &w, 4); memcpy(hd + 22, &nh, 4); hd[26] = 1; hd[28] = 32;
        fwrite(hd, 1, 54, f);
        for (y = 0; y < h; y++) {
            const uint32_t *s = (const uint32_t *)(px + (size_t)y * pitch);
            uint32_t *d = (uint32_t *)line;
            for (x = 0; x < w; x++) { v = s[x]; d[x] = bgra ? v : (v & 0xFF00FF00u) | (v >> 16 & 255) | (v & 255) << 16; }
            fwrite(line, 4, w, f);
        }
    }
    if (f) fclose(f);
    free(line);
}

void vkp_end(void)
{
    static const char *dir = (const char *)-1;
    static unsigned every = 60, frame;
    static VkrReadback rb;
    VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    VkResult r;
    double t;
    int shot;
    if (!s_cur) return;
    if (dir == (const char *)-1) { const char *e = getenv("CS_FRAME_EVERY"); dir = getenv("CS_FRAME_DIR"); if (e && atoi(e) > 0) every = (unsigned)atoi(e); }
    shot = dir && ++frame % every == 0 && (!vkr.has_window || s_can_read);
    if (shot && (rb.size < (VkDeviceSize)s_cur->w * s_cur->h * 4 + 4096) && !vkr_readback_alloc(&rb, (VkDeviceSize)(s_cur->w + 256) * s_cur->h * 4)) shot = 0;
    if (shot) vkr_readback_image(&rb, s_cur, 0, 0, 0, 0, s_cur->w, s_cur->h);
    if (vkr.has_window) {
        vkr_image_layout(s_cur, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        vkr_submit_ex(s_acquired[s_i], VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, s_rendered[s_i]);
        pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &s_rendered[s_i];
        pi.swapchainCount = 1; pi.pSwapchains = &s_sc; pi.pImageIndices = &s_idx;
        t = vkr_t0();
        vkq_drain();
        r = vkQueuePresentKHR(vkr.queue, &pi);
        vkr_t1(VKR_T_PRESENT, t);
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) s_broken = 1;
        s_i = (s_i + 1) % MAX_SC;
#ifdef __ANDROID__
        vkr_window_release();
#endif
    } else vkr_submit();
    if (shot) {
        const uint8_t *p = vkr_readback_map(&rb, 0);
        char path[1100];
        snprintf(path, sizeof path, "%s/f%u_%06u.bmp", dir, (unsigned)getpid(), frame);
        if (p) write_bmp(path, p, rb.pitch, rb.w, rb.h, s_cur->format == VK_FORMAT_B8G8R8A8_UNORM);
    }
    s_cur = NULL;
}
