/* vk_output.h - the window's images: the renderer draws the finished picture and the menus straight into them, in one
 * pass. Without a window (tests): an image of its own. */
#ifndef VK_OUTPUT_H
#define VK_OUTPUT_H
#include "vk_core.h"
VkrImage *vkp_begin(void);              /* the next image to draw into, or NULL (minimised, or between two surfaces) */
void vkp_end(void);                     /* shows it (and sends the batch) */
void vkp_set_vsync(int on);
#endif
