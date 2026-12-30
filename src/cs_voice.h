/* cs_voice.h -- voice chat: the Xbox Live Communicator (cs_voice.c). */
#ifndef CS_VOICE_H
#define CS_VOICE_H

#include <stdint.h>

/* At start, before the USB model: the headset in player 1's controller. */
void cs_voice_startup(void);
/* The player's settings (g_cs_settings, keymap.ini) to the microphone. */
void cs_voice_apply(void);
/* Once a frame: the push-to-talk key. */
void cs_voice_frame(void);
/* The game's side (src/recomp_manual.c): sub_000EF780's argument, and sub_0024AEDD. */
void cs_voice_to_speakers(void);
void cs_voice_mixbins(void);
/* Around sub_000EF810, the voice volume, and after sub_000EF6B0. */
uint32_t cs_voice_volume_begin(void);
void cs_voice_volume_end(uint32_t set);
void cs_voice_volume_again(void);

#endif
