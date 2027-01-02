/* cs_prompt_art.h -- drawing a device's buttons into the game's pictures (cs_prompt_art.c). */
#ifndef CS_PROMPT_ART_H
#define CS_PROMPT_ART_H

#include <stddef.h>
#include <stdint.h>

/* The devices, as the setting numbers them (cs_options.json, button-icons; 0 is Auto there). */
enum { PROMPT_AUTO, PROMPT_KEYS, PROMPT_XBOX, PROMPT_X360, PROMPT_XONE, PROMPT_PS4, PROMPT_PS5, PROMPT_PRO, PROMPT_JOYCON, PROMPT_STYLES };
/* The Xbox's buttons, in the order of the pad options. Its Black is LB here and its White RB. */
enum { PB_A, PB_B, PB_X, PB_Y, PB_LB, PB_RB, PB_LT, PB_RT, PB_L3, PB_R3, PB_BACK, PB_START, PB_BUTTONS, PB_DPAD = PB_BUTTONS, PB_COUNT };
enum { PK_LUP = PB_COUNT, PK_LDOWN, PK_LLEFT, PK_LRIGHT, PK_RUP, PK_RDOWN, PK_RLEFT, PK_RRIGHT, PK_UP, PK_DOWN, PK_LEFT, PK_RIGHT, PK_COUNT };

typedef struct {
    int style;                          /* never PROMPT_AUTO */
    int now[PB_COUNT];                  /* the button that is the game's A, B, ... at this moment */
    int play[PB_COUNT];                 /* ... and in a match, which the controller screens tell of */
    uint8_t key[PK_COUNT][3];           /* the keys for each: virtual key codes; mouse buttons only while they count */
    uint8_t nowkey[PK_COUNT];           /* the one to show at this moment */
    int mouse;                          /* the mouse turns the view */
} PromptLook;

typedef struct { unsigned w, h; uint32_t *px; } PromptImage;        /* BGRA, malloc'd */

/* Which picture this is: 0 none of those with buttons on them. */
int  cs_prompt_art_find(unsigned color, unsigned w, unsigned h, const void *data, size_t n);
/* It with the look's buttons. 0: it stays as it is. src: its w x h texels, BGRA. */
int  cs_prompt_art_make(int id, const PromptLook *look, const uint32_t *src, PromptImage *out);
/* What a button is called ("A", "L1", "ZR", "Options"). */
const char *cs_prompt_art_name(int style, int button);

#endif
