#ifndef CS_GPU_H
#define CS_GPU_H
/* Register CS's D3D8LTCG completion fence and the PVIDEO overlay trap with the
 * toolkit (see cs_gpu.c). Call after xbox_MemoryLayoutInit, VEH installed. */
void cs_gpu_init(void);
/* From the VEH on an access violation: 1 = a PVIDEO register access was
 * emulated and stepped over (return EXCEPTION_CONTINUE_EXECUTION). */
int cs_gpu_mmio_fault(void *exception_pointers);
#include <stddef.h>
void cs_gpu_state(char *out, size_t n);
/* The curve the console's video output puts every picture through (D3DDevice_SetGammaRamp), as 256 R, G, B, 255: the
 * game's automatic exposure. 0: none, show the picture as it is. */
#include <stdint.h>
int cs_gpu_gamma(uint8_t out[256][4]);
/* The game measures that exposure on the processor, from the last picture shrunk into an 8-bit render target: the
 * renderers hand such a target back with this. px: 4 bytes a pixel, blue at byte `blue`, px_w x px_h of them. */
void cs_gpu_give_back(uint32_t va, uint32_t pitch, uint32_t w, uint32_t h, const uint8_t *px, uint32_t px_pitch, uint32_t px_w, uint32_t px_h, int blue);

#endif
