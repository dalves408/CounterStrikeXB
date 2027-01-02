/*
 * cs_settings.h -- the player's settings, shared by the game (F1 menu) and
 * config.exe.
 *
 * settings.ini in the player's folder (cs_data_dir), [display]:
 *   resolution_scale  1, 2, 3, 4, 4.5, 5   internal resolution, times the Xbox's 640x480
 *                               (default 1). Named by the screen each fits best: 480p,
 *                               1080p, 1440p, then 4K (4.5x is exactly its 2160 lines).
 *   fullscreen        0/1       borderless fullscreen at start (F11 / Alt+Enter toggle)
 *   stretch           0/1       fill the window instead of keeping 4:3
 *   widescreen        0         the Xbox's 4:3
 *                     1         the shape of the screen the game is on (up to 21:9). (Older 2 = this too.)
 *                     3:2, 16:10, 5:3, 16:9, 2:1, 21:9   that shape on every screen
 *                               Wider shapes show more of the world at the sides with the HUD kept
 *                               at its shape (cs_wide.c). Xbox Live stays 4:3: its menu stays
 *                               closed while this is not 0.
 *   border            off, or the name of a picture that fills the black bars: one of the game's
 *                               or the player's own, in borders\ beside settings.ini (cs_borders.c)
 *   vsync             0/1
 *   frame_rate        30, 60 (default), 72. The game's own limit (its fps_max)
 *                               is 72, and 72 is only offered on a monitor it
 *                               divides evenly (144 Hz) or one with adaptive sync
 *                               (FreeSync / G-Sync Compatible); elsewhere 60 is the top.
 *                               Older values (120..240, 0 = uncapped) read as 72.
 *   msaa              1, 2, 4, 8 samples
 *   lighter_drawing   0/1       the scene at its plain height, not the Xbox's double one: for slow graphics chips (default 0)
 *   anisotropy        1, 2, 4, 8, 16
 *   hires_textures    0/1       use the BC7 texture pack when one is installed (default 1)
 *   renderer          vulkan (default), d3d11   what draws the game on Windows. Read at start: a change applies the next
 *                               start. Vulkan hands over to Direct3D 11 by itself where it cannot run (cs_render.c).
 * [input]:
 *   mouse_aim         0/1       the mouse aims (the right stick) and its buttons press the
 *                               triggers (default 0). Xbox Live refuses to sign in while it is
 *                               on, and an Xbox Live match never reads the mouse.
 *   mouse_sensitivity 50..300   percent (default 100)
 *   mouse_invert      0/1       invert vertical mouse aim
 *   other_controllers 1, 2      every controller comes through SDL3: 1 auto (default: a pad Steam
 *                               Input or DS4Windows also shows as an Xbox one is seen once, as
 *                               that one), 2 every pad. 0, from before 1.0.8, counts as 1. Read at start: a change applies the next start.
 *   voice_chat        0, 1, 2   the microphone in system link and Xbox Live matches: 0 off (default;
 *                               it is not opened), 1 always on, 2 push to talk (its key is in
 *                               keymap.ini, [voice] talk). The others are heard either way.
 * %LOCALAPPDATA%\CounterStrikeXB\keymap.ini, [keys]: the keyboard, one line
 * per Xbox control in the toolkit's names (src/input/input_map.h), read by the
 * toolkit at start through RECOMP_KEYMAP.
 *
 * No Windows types here: config.exe includes it too.
 */
#ifndef CS_SETTINGS_H
#define CS_SETTINGS_H

enum { CS_RENDER_VULKAN, CS_RENDER_D3D11, CS_RENDERERS };

typedef struct {
    int scale_x2;     /* twice the render scale: 2, 4, 6, 8, 9, 10 (4.5x is 9) */
    int fullscreen;   /* 0/1 */
    int stretch;      /* 0/1 */
    int widescreen;   /* 0 4:3, 1 the screen's own shape, else the shape itself: a hundred times width / height (178 is 16:9) */
    int border;       /* the picture in the black bars: which of the option's choices (cs_borders.c); 0 none */
    int vsync;        /* 0/1 */
    int frame_rate;   /* Hz: 30, 60, 72 */
    int msaa;         /* 1, 2, 4, 8 */
    int light;        /* 0/1: the scene at 480 lines instead of 960 */
    int aniso;        /* 1, 2, 4, 8, 16 */
    int hires;        /* 0/1: hi-res texture pack */
    int mouse_aim;    /* 0/1 ([input]) */
    int mouse_sens;   /* percent: 50, 75, 100, 150, 200, 300 */
    int mouse_invert; /* 0/1 */
    int other_pads;   /* 1 auto, 2 all ([input] other_controllers) */
    int renderer;     /* CS_RENDER_... ([display] renderer) */
    int voice;        /* the microphone: 0 off, 1 always on, 2 push to talk ([input] voice_chat) */
    int show_fps;
    int volume, mic_volume, mic_auto, mic_noise;                    /* percent; percent, 0/1, 0-3 */
    int crouch_toggle, vibration;                                   /* 0/1 */
    int gyro, gyro_sens, gyro_inv_x, gyro_inv_y;
    int pad[12];      /* cs_pad.c: the pad button (0 A .. 11 START) each action has */
    int button_icons; /* whose buttons the game shows: PROMPT_... of cs_prompt_art.h, 0 by the device in use */
    int language;     /* CS_LANG_... of cs_lang.h */
    int touch, touch_size, touch_opacity, touch_look, touch_tap, touch_duck, touch_stick;     /* port/src/touch.c */
} CsSettings;
#define CS_PAD_ACTIONS 12

/* The choices some options offer (cs_options.json has every option, with its choices, help and place in the file). */
#define CS_SET_SCALES 6                               /* 1x (default), 2x, 3x, 4x, 4.5x, 5x */
#define CS_SET_RATES 3
#define CS_SET_MSAAS 4
#define CS_SET_ANISOS 5
extern const int CS_SET_RATE_HZ[CS_SET_RATES];        /* 30, 60, 72 */
extern const int CS_SET_MSAA_N[CS_SET_MSAAS];         /* 1, 2, 4, 8 */
extern const int CS_SET_ANISO_N[CS_SET_ANISOS];       /* 1, 2, 4, 8, 16 */
extern const int CS_SET_SCALE_X2[CS_SET_SCALES];      /* 2, 4, 6, 8, 9, 10 */

void cs_settings_defaults(CsSettings *s);
/* Read settings.ini (missing keys keep their defaults, odd values snap to the
 * nearest choice). */
void cs_settings_load(CsSettings *s);
/* Write every key; 1 on success. */
int cs_settings_save(const CsSettings *s);
/* settings.ini changed since this program last read or wrote it (config.exe or
 * RecompLauncher while the game runs): loads it into *out and returns 1. */
int cs_settings_changed_on_disk(CsSettings *out);
void cs_settings_mark_seen(void);
/* The folder everything the player keeps is in: %LOCALAPPDATA%\CounterStrikeXB, or RecompLauncher's, or "data" beside
 * the program with a portable.txt there. */
int cs_data_dir(char *out, unsigned n);
/* <that folder>\<name>; makes the folder when `make_dir`. */
int cs_settings_path(const char *name, char *out, unsigned n, int make_dir);
/* The player's own console's hard-drive key, 32 hex digits, in hdd_key.ini: a file of its own, because settings.ini is
 * copied with the saves (RecompLauncher's backups and cloud saves) and sent with problem reports. One still in
 * settings.ini (up to 1.0.7) is moved. put: NULL removes it. */
int cs_hdd_key_get(char *out, unsigned n);
int cs_hdd_key_put(const char *key);
/* The index of `v` in a choice list, or of the nearest. */
int cs_settings_index(const int *list, int n, int v);

/* The highest frame-rate cap that looks smooth on a monitor (an HMONITOR; NULL
 * for the main one): 72 when its EDID advertises adaptive sync (AMD FreeSync
 * data block, HDMI 2.1 VRR, DisplayID Adaptive-Sync) and it runs at 72 Hz or
 * more (120 Hz included), or when its refresh rate is a multiple of 72
 * (144 Hz); else 60. *hz and *vrr, when given, say why. */
int cs_settings_rate_max(void *monitor, int *hz, int *vrr);
/* The picture's aspect (width / height): the set one, or that of the monitor
 * window (an HWND; NULL: the main monitor) is on, 21:9 at most -- or 0 for
 * 4:3 (chosen, or the screen's own or a narrower one). */
float cs_settings_wide_aspect(const CsSettings *s, void *window);
/* "16:9", "16:10", "21:9"... for an aspect (or "1.85:1"); 0 gives "4:3". */
const char *cs_settings_aspect_name(float aspect);
/* How many of CS_SET_RATE_HZ a monitor with that top offers, and a setting
 * held to it. */
int cs_settings_rate_choices(int rate_max);
int cs_settings_rate_effective(int frame_rate, int rate_max);

/* The game's live copy (cs_settings.c), loaded at start. */
extern CsSettings g_cs_settings;
/* At start, before the window and input exist: load the settings and turn the
 * ones read at start into the toolkit's variables (RECOMP_FULLSCREEN,
 * RECOMP_KEYMAP), unless the environment already sets them. */
void cs_settings_startup(void);

#endif
