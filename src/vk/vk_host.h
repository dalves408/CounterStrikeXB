/* vk_host.h - what the Vulkan core (vk_core.c, vk_output.c) asks of the program around it: the renderer (cs_vk.c)
 * and the window (port/src/window.c, or cs_vk_win.c on Windows). */
#ifndef VK_HOST_H
#define VK_HOST_H
#include <stdint.h>
#include <stddef.h>

/* cs_vk.c */
const char *vkr_data_dir(void);         /* the folder the shader and pipeline caches live in; NULL: none kept */
float vkr_host_scale(void);             /* the render scale now; the automatic resolution lowers it (VKR_AUTO_SCALE) */
void  vkr_host_set_scale(float k);
int   vkr_host_60fps(void);
int   vkr_in_play(void);                /* a map is drawn, not a menu */

/* the window: the instance extensions it needs (0: no window), a VkSurfaceKHR on it, its size in pixels */
const char *const *vkr_desktop_instance_exts(uint32_t *n);
int   vkr_window_surface(void *instance, void *surface_out);
void  vkr_window_size(int *w, int *h);
unsigned vkr_window_epoch(void);        /* changes when the surface must be made again (Android) */
#ifdef __ANDROID__
int   vkr_window_hold(void);            /* before drawing on the window. 0: the app is off the screen */
void  vkr_window_release(void);
#endif

/* its menus, bottom first, premultiplied BGRA; the pictures are good until vkr_host_layers_done */
typedef struct { int x, y, opaque; uint32_t w, h, id, version; const uint32_t *px; } VkrLayer;
int   vkr_host_layers(VkrLayer *out, int max);
void  vkr_host_layers_done(void);

/* vk_cache.c: compiled shaders, kept on disk by a hash of their source */
struct VkrShader *vkr_shader_cached(const char *src, size_t len, const char *name, const char *entry, uint32_t stage);
int vkr_cache_load_key(const unsigned char key[32], void **bytes, size_t *size);
#endif
