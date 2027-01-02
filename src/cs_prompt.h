/* cs_prompt.h -- which device's buttons the game shows (cs_prompt.c), and the pictures with them (cs_prompt_art.c). */
#ifndef CS_PROMPT_H
#define CS_PROMPT_H

#include "cs_prompt_art.h"

/* The first controller as the game reads it: pad: something on it is held; there: one is connected; touch: a finger is on
 * the on-screen buttons. */
void cs_prompt_input(int pad, int there, int touch);
void cs_prompt_keys_changed(void);          /* keymap.ini was written */
/* The device whose buttons are shown now (PROMPT_...). */
int  cs_prompt_style(void);

/* For the renderers, on their thread. Once a frame: a number that changes when the pictures have to be made again. */
unsigned cs_prompt_frame(void);
/* Picture id (cs_prompt_art_find) with the buttons of now; 0: as it is. */
int  cs_prompt_make(int id, const uint32_t *bgra, PromptImage *out);
/* The next smaller level of a picture (malloc'd); NULL after the last. */
uint32_t *cs_prompt_half(const uint32_t *px, unsigned *w, unsigned *h);

#endif
