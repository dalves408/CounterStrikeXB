/* cs_vk.h - the Vulkan renderer (cs_vk.c). Its interface is cs_d3d11.h's; whichever renderer runs answers that. */
#ifndef CS_VK_H
#define CS_VK_H
int      cs_vk_init(void);              /* 0: no usable Vulkan here (nothing is registered) */
unsigned cs_vk_frames(void);
int      cs_vk_rate_max(void);
int      cs_vk_pace_hz(void);
void     cs_vk_settings_changed(void);
void     cs_vk_present_page(void);      /* the menus alone, before the game runs */
#ifdef CS_TEST_BOT
#include "nv2a_backend.h"
const Nv2aBackend *cs_vk_twin(Nv2aProgramDrawFn *prog, void (**present)(uint32_t, uint32_t));
uint32_t *cs_vk_grab(uint32_t fb_va, unsigned *w, unsigned *h);
#endif
#endif
