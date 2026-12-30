/* cs_render.h - which renderer runs on Windows (cs_render.c). */
#ifndef CS_RENDER_H
#define CS_RENDER_H
#define CS_RENDER_MARK "vulkan.starting"        /* in the data folder: Vulkan starts not yet seen to work */
void cs_render_shown(void);                     /* Vulkan got its first pictures to the window */
const char *cs_render_name(void);
#endif
