/* cs_dx11.h - the Direct3D 11 renderer (cs_d3d11.c). Its interface is cs_d3d11.h's; cs_render.c picks who answers that. */
#ifndef CS_DX11_H
#define CS_DX11_H
void     cs_dx11_init(void);
unsigned cs_dx11_frames(void);
int      cs_dx11_rate_max(void);
int      cs_dx11_pace_hz(void);
void     cs_dx11_settings_changed(void);
#ifdef CS_TEST_BOT       /* the comparison of the two renderers (cs_render.c): this one drawing along, showing nothing */
#include "nv2a_backend.h"
const Nv2aBackend *cs_dx11_twin(Nv2aProgramDrawFn *prog);
uint32_t *cs_dx11_grab(uint32_t fb_va, unsigned *w, unsigned *h);   /* the finished picture, 0xXXRRGGBB; malloc */
#endif
#endif
