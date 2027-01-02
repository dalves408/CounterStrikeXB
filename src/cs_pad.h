/* cs_pad.h -- the player's controller on its way to the game (cs_pad.c). */
#ifndef CS_PAD_H
#define CS_PAD_H

void cs_pad_init(void);                 /* at start, after the settings are loaded */
void cs_pad_apply(void);                /* after they change */
/* Controller 1 as the game is about to read it (its 8 analog buttons): crouch as a toggle. */
void cs_pad_filter(unsigned char analog[8]);
/* For each of the Xbox's 12 buttons (the order of the pad options) the one that is it in a match. */
void cs_pad_map(int *button);
/* A finger moved over the screen's right side: the view turns by that many degrees. */
void cs_pad_look(float right, float down);
/* The on-screen controls (port/src/touch.c): add what they hold; there: a real controller is. 1: they are in use. */
extern int (*cs_pad_screen)(void *xinput_gamepad, int there);

#endif
