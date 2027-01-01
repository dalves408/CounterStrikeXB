/*
 * cs_voice.c -- voice chat with the PC's microphone.
 *
 * The game's own voice library (XHV) does everything, as on a console: it
 * finds the Communicator, encodes, sends, decodes and plays, in system link
 * and Xbox Live matches. The toolkit supplies the headset as a USB device in
 * player 1's controller (usb_xblc.c, usb_hub.c, toolkit patches 0046-0048);
 * this file turns the player's settings into its microphone, and
 * src/recomp_manual.c has the game's side (voice through the speakers, the
 * mixer's channels).
 *
 * The microphone is off until the player turns it on, and not opened before.
 */
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

#include "recomp_types.h"
#include "cs_keys.h"
#include "cs_settings.h"
#include "cs_voice.h"
#include "usb_xblc.h"

extern int xbox_FramebufferKeyDown(int vk);     /* the game window's keys; none without the focus */

static int s_talk[CSK_SLOTS];

/* The microphone is so loud that nothing useful can be sent (0: right again). */
static void mic_loud(int loud)
{
    static int was;
    if (loud && !was)
        fprintf(stderr, "[CS-VOICE] the microphone is overloaded: turn its level down in the system settings\n");
    was = loud;
}

void cs_voice_startup(void)
{
    if (!getenv("RECOMP_USB_XBLC")) _putenv_s("RECOMP_USB_XBLC", "hub");
    xbox_mic_loud_hook = mic_loud;
}

void cs_voice_apply(void)
{
    static int last = -1;
    int mode = g_cs_settings.voice, i;          /* as xbox_mic_set: 0 off, 1 always on, 2 push to talk */
    CsKeyMap m;
    cs_keys_load(&m);
    for (i = 0; i < CSK_SLOTS; i++) s_talk[i] = m.vk[CSK_TALK][i];
#ifdef __ANDROID__
    xbox_mic_set(mode, g_cs_settings.mic_volume, g_cs_settings.mic_auto, g_cs_settings.mic_noise, 1);     /* a phone's speaker is beside its microphone */
#else
    xbox_mic_set(mode, g_cs_settings.mic_volume, g_cs_settings.mic_auto, g_cs_settings.mic_noise, 0);
#endif
    if (mode != last)
        fprintf(stderr, "[CS-VOICE] microphone %s\n", mode == 0 ? "off" : mode == 1 ? "always on" : "push to talk");
    last = mode;
}

void cs_voice_frame(void)
{
    int i;
    if (g_cs_settings.voice != 2) return;
    for (i = 0; i < CSK_SLOTS; i++)
        if (s_talk[i] && xbox_FramebufferKeyDown(s_talk[i])) { xbox_mic_talk(); return; }
}

/* sub_000EF780's argument: 1, the speakers. */
void cs_voice_to_speakers(void) { MEM32(g_esp + 4) = 1; }

/* sub_000EF810 (volume in eax, 0-100, the voice object in esi) turns the
 * options menu's voice volume into 40 dB of range: its default, 50, is -20 dB,
 * meant for a television beside a headset and lost under the game's sound
 * here. A third of that range, and 0 as quiet as before. The object keeps the
 * player's own number. */
uint32_t cs_voice_volume_begin(void)
{
    uint32_t set = g_eax;
    if (set >= 1 && set <= 100) g_eax = 100 - (100 - set) * 3 / 10;
    return set;
}
void cs_voice_volume_end(uint32_t set) { MEM32(g_esi + 0xC98) = set; }

/* After sub_000EF6B0 (the voice object in esi): the volume for all of them. */
extern void sub_000EF810(void);
void cs_voice_volume_again(void)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx;
    if (!MEM32(g_esi + 0xC5C)) return;           /* no voice engine */
    g_eax = MEM32(g_esi + 0xC98);
    g_esp -= 4;                                  /* the return address it pops */
    MEM32(g_esp) = 0x000EF6B0u;
    sub_000EF810();
    g_eax = a; g_ecx = c; g_edx = d;
}

/* DirectSound packs a voice's eight output channels 5 bits each into two
 * words. XHV leaves the channels it does not use at 0x60, and the bits above
 * the fifth spilled into the next one: everybody was louder on one side. The
 * game's function, with each channel held to its 5 bits (__thiscall, ret 8). */
void cs_voice_mixbins(void)
{
    uint32_t desc = MEM32(g_ecx + 0x70), n = MEM32(desc + 0x24);
    uint32_t lo = MEM32(g_esp + 4), hi = MEM32(g_esp + 8), v = 0;
    uint32_t bin[8 + 1], i, k, c;
    for (i = 0; i < n && i < 8; i++) bin[i] = MEM8(desc + 0x28 + i) & 0x1Fu;
    for (c = 0; c < 8 && i < 8; c++) {           /* then every channel not named yet */
        for (k = 0; k < i && bin[k] != c; k++) ;
        if (k == i) bin[i++] = c;
    }
    for (k = 0; k < 3; k++) v |= bin[k] << (5 * k);
    for (; k < 6; k++) v |= bin[k] << (5 * k + 1);
    MEM32(lo) = v;
    v = MEM32(hi) & 0xFFFFFC00u;
    for (; k < 8; k++) v |= bin[k] << (5 * (k - 6));
    MEM32(hi) = v;
    g_eax = 8;
    g_esp += 12;                                 /* the return address and two arguments */
}
