/* cs_bot.h: the test player (cs_bot.c). Only in builds configured with -DCS_TEST_BOT=ON; elsewhere these are nothing. */
#pragma once
#ifdef CS_TEST_BOT
void cs_bot_tick(void);          /* the game's thread, every frame of play (sub_0019E1F0's entry hook) */
void cs_bot_pad(void *state);    /* controller 1 on its way to the game (cs_overlay.c, pad_filter) */
#else
#define cs_bot_tick() ((void)0)
#define cs_bot_pad(s) ((void)(s))
#endif
