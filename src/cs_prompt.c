/*
 * cs_prompt.c -- whose buttons the game shows: the setting Button icons (F1, Input), or by itself those of the device
 * used last -- the keyboard and mouse, the controller by what SDL says it is, or the on-screen buttons, which are
 * labelled as the Xbox's.
 *
 * In a match the controller's buttons may have been exchanged (F1, Buttons) and the mouse's count with Mouse aim, so the
 * game's "press X" has another button there than in a menu, where they are as on the Xbox.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cs_keys.h"
#include "cs_mouse.h"
#include "cs_overlay.h"
#include "cs_pad.h"
#include "cs_prompt.h"
#include "cs_settings.h"
#include "keyboard.h"

extern int  sdl3pads_type(unsigned long port);              /* toolkit input/sdl3_pads.c: SDL_GamepadType, 0 none */

enum { BY_NONE, BY_KEYS, BY_PAD, BY_TOUCH };
static volatile LONG s_by, s_there, s_keys_new = 1;
static PromptLook s_look;
static unsigned s_gen;

/* RecompLauncher says which controller is plugged in before the game has seen one: 0 no word, else PROMPT_... */
static int launcher_pad(void)
{
    static int s = -1;
    if (s < 0) {
        const char *e = getenv("RECOMPLAUNCHER_PAD");
        s = !e ? 0 : !_stricmp(e, "playstation") ? PROMPT_PS4 : !_stricmp(e, "xbox") ? PROMPT_XONE : 0;
    }
    return s;
}

static int pad_style(void)
{
    switch (sdl3pads_type(0)) {
    case 2: return PROMPT_X360;
    case 4: case 5: return PROMPT_PS4;              /* a PlayStation 3's too */
    case 6: return PROMPT_PS5;
    case 7: case 11: return PROMPT_PRO;
    case 8: case 9: case 10: return PROMPT_JOYCON;
    case 0: case 1: return launcher_pad() ? launcher_pad() : PROMPT_XONE;      /* none yet, or one of no known make */
    default: return PROMPT_XONE;
    }
}

int cs_prompt_style(void)
{
    static int forced = -1;
    int set = g_cs_settings.button_icons, by = s_by;
    if (forced < 0) { const char *e = getenv("CS_BUTTON_ICONS"); forced = e ? atoi(e) : 0; }
    if (forced > 0 && forced < PROMPT_STYLES) return forced;
    if (set > 0 && set < PROMPT_STYLES) return set;
    if (by == BY_NONE) {                                            /* nothing used yet */
        if (s_there || launcher_pad()) by = BY_PAD;
#ifdef __ANDROID__
        else by = BY_TOUCH;
#else
        else by = BY_KEYS;
#endif
    }
    return by == BY_KEYS ? PROMPT_KEYS : by == BY_PAD ? pad_style() : PROMPT_XBOX;
}

void cs_prompt_input(int pad, int there, int touch)
{
    s_there = there;
    if (touch) s_by = BY_TOUCH;
    else if (pad) s_by = BY_PAD;
    else {
        XBOX_INPUT_STATE k;
        int i, on;
        memset(&k, 0, sizeof k);
        xbox_InputKeyboardState(&k);
        on = k.Gamepad.wButtons || k.Gamepad.sThumbLX || k.Gamepad.sThumbLY || k.Gamepad.sThumbRX || k.Gamepad.sThumbRY;
        for (i = 0; i < 8 && !on; i++) on = k.Gamepad.bAnalogButtons[i] != 0;
        if (on) s_by = BY_KEYS;
    }
}

void cs_prompt_keys_changed(void) { InterlockedExchange(&s_keys_new, 1); }

static int mouse_vk(int vk) { return vk == 1 || vk == 2 || vk == 4 || vk == 5 || vk == 6 || vk == 0x0E || vk == 0x0F; }

static void look(PromptLook *k)
{
    static const int8_t CONTROL[PK_COUNT] = { INPUT_A, INPUT_B, INPUT_X, INPUT_Y, INPUT_BLACK, INPUT_WHITE, INPUT_LEFT_TRIGGER, INPUT_RIGHT_TRIGGER, INPUT_LEFT_THUMB, INPUT_RIGHT_THUMB,
        INPUT_BACK, INPUT_START, -1, INPUT_LSTICK_UP, INPUT_LSTICK_DOWN, INPUT_LSTICK_LEFT, INPUT_LSTICK_RIGHT, INPUT_RSTICK_UP, INPUT_RSTICK_DOWN, INPUT_RSTICK_LEFT, INPUT_RSTICK_RIGHT,
        INPUT_DPAD_UP, INPUT_DPAD_DOWN, INPUT_DPAD_LEFT, INPUT_DPAD_RIGHT };
    static CsKeyMap map;
    int i, j, n, playing = cs_mouse_in_play() && !cs_mouse_in_menu() && !cs_overlay_active();
    memset(k, 0, sizeof *k);
    k->style = cs_prompt_style();
    for (i = 0; i < PB_COUNT; i++) k->now[i] = k->play[i] = i;
    if (k->style != PROMPT_KEYS) {
        cs_pad_map(k->play);
        if (playing) memcpy(k->now, k->play, sizeof k->now);
        return;
    }
    if (InterlockedExchange(&s_keys_new, 0)) cs_keys_load(&map);
    k->mouse = cs_mouse_exact();
    for (i = 0; i < PK_COUNT; i++) {
        if (CONTROL[i] < 0) continue;
        for (j = n = 0; j < 3; j++) {
            int vk = map.vk[CONTROL[i]][j];
            if (vk && (k->mouse || !mouse_vk(vk))) k->key[i][n++] = (uint8_t)vk;
        }
        k->nowkey[i] = k->key[i][0];
        if (!playing) for (j = 0; j < 3; j++) if (k->key[i][j] && !mouse_vk(k->key[i][j])) { k->nowkey[i] = k->key[i][j]; break; }   /* in the menus the mouse's buttons are not these */
    }
}

unsigned cs_prompt_frame(void)
{
    PromptLook k;
    look(&k);
    if (!s_gen || memcmp(&k, &s_look, sizeof k)) {
        if (!s_gen || k.style != s_look.style) {
            static const char *const NAME[PROMPT_STYLES] = { "", "keyboard", "Xbox", "Xbox 360", "Xbox One", "PlayStation 4", "PlayStation 5", "Switch Pro", "Joy-Con" };
            fprintf(stderr, "[PROMPTS] buttons shown: %s\n", NAME[k.style]);
        }
        s_look = k; s_gen++;
    }
    return s_gen;
}

int cs_prompt_make(int id, const uint32_t *bgra, PromptImage *out) { return cs_prompt_art_make(id, &s_look, bgra, out); }

uint32_t *cs_prompt_half(const uint32_t *px, unsigned *w, unsigned *h)
{
    unsigned W = *w, w2 = W > 1 ? W / 2 : 1, h2 = *h > 1 ? *h / 2 : 1, x, y;
    uint32_t *o;
    if ((W == 1 && *h == 1) || !(o = malloc((size_t)w2 * h2 * 4))) return NULL;
    for (y = 0; y < h2; y++) for (x = 0; x < w2; x++) {
        unsigned x1 = x * 2 + 1 < W ? x * 2 + 1 : x * 2, y1 = y * 2 + 1 < *h ? y * 2 + 1 : y * 2;
        uint32_t p[4] = { px[(size_t)y * 2 * W + x * 2], px[(size_t)y * 2 * W + x1], px[(size_t)y1 * W + x * 2], px[(size_t)y1 * W + x1] };
        if ((p[0] & p[1] & p[2] & p[3]) >> 24 == 255) {
            uint32_t a = 0x00020002, b = 0;
            for (int i = 0; i < 4; i++) { a += p[i] & 0xFF00FF; b += p[i] >> 8 & 0xFF; }
            o[(size_t)y * w2 + x] = 0xFF000000u | (a >> 2 & 0xFF00FF) | ((b + 2) >> 2) << 8;
        } else {                                                    /* what cannot be seen has no colour to give */
            uint32_t s = 0, r = 0, g = 0, b = 0;
            for (int i = 0; i < 4; i++) { uint32_t a = p[i] >> 24; s += a; r += (p[i] >> 16 & 255) * a; g += (p[i] >> 8 & 255) * a; b += (p[i] & 255) * a; }
            o[(size_t)y * w2 + x] = s ? ((s + 2) >> 2) << 24 | (r / s) << 16 | (g / s) << 8 | b / s : p[0] & 0xFFFFFF;
        }
    }
    *w = w2; *h = h2;
    return o;
}
