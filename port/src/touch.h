/* touch.h - the controls on a touch screen (touch.c). */
#ifndef CS_TOUCH_H
#define CS_TOUCH_H
#include <SDL3/SDL.h>
#include "vk/vk_host.h"
int  port_touch_event(const SDL_Event *e, int w, int h);        /* 1: the controls' own; 2: MENU was tapped */
void port_touch_release(void);                                  /* every finger off (a menu opened) */
int  port_touch_layers(VkrLayer *out, int max, int w, int h);   /* what to draw now, over the game */
void port_touch_start(void);
#endif
