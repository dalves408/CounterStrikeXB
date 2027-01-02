/*
 * cs_ui.h -- GDI drawing in the look of the Counter-Strike (Xbox) manual:
 * a navy blueprint page (grid, faint gold rings), heavy white headings after a
 * yellow arrow notch over a gold double rule, slanted navy label boxes with a
 * pale edge, gold accents, and the round page dial in the bottom corners.
 * Shared by the in-game F1 menu and quit prompt (cs_overlay.c) and config.exe.
 * Layouts are made for a 960x640 page and scaled (CsUiFonts.s).
 */
#ifndef CS_UI_H
#define CS_UI_H

#include <windows.h>

typedef struct {
    float s;                         /* scale: 1.0 at a 960x640 page */
    HFONT title, head, body, fine, value;
} CsUiFonts;

/* The manual's palette, or the same page on light paper (csui_light: Setup and the settings program on Linux, where the
 * desktop is light). */
enum { P_NAVY, P_NAVY_LIT, P_EDGE, P_GOLD, P_WHITE, P_TEXT, P_CREAM, P_DIM, P_TOP, P_MID, P_BOT, P_GRID, P_RING, P_OUTLINE,
       P_ROW, P_SLOT, P_LISTEN, P_RULE, P_COLORS };
extern const COLORREF *csui_palette;
void csui_light(int on);
#define CSUI_NAVY      csui_palette[P_NAVY]       /* label boxes */
#define CSUI_NAVY_LIT  csui_palette[P_NAVY_LIT]   /* the selected one */
#define CSUI_EDGE      csui_palette[P_EDGE]       /* their pale edge */
#define CSUI_GOLD      csui_palette[P_GOLD]       /* rules, leader lines, arrows */
#define CSUI_WHITE     csui_palette[P_WHITE]
#define CSUI_TEXT      csui_palette[P_TEXT]
#define CSUI_CREAM     csui_palette[P_CREAM]      /* the note boxes' text */
#define CSUI_DIM       csui_palette[P_DIM]
#define CSUI_ROW       csui_palette[P_ROW]        /* a key row's edge */

void csui_fonts_make(CsUiFonts *f, float scale);
void csui_fonts_free(CsUiFonts *f);
int  csui_px(const CsUiFonts *f, int v);
/* The scale and top-left of a 960x640 page centred in a w x h area. */
float csui_fit(int w, int h, int *x, int *y);

void csui_background(HDC dc, const RECT *r);
/* The page dial in a bottom corner of r (right != 0: the right one). */
void csui_dial(HDC dc, const CsUiFonts *f, const RECT *r, int right);
/* A box with its left edge slanted (bottom-left further out), as the manual's labels. */
void csui_slant(HDC dc, const RECT *r, int slant, COLORREF fill, COLORREF edge);
/* Text in the menus' language (cs_lang.h): every text of this file goes through it. */
void csui_text(HDC dc, HFONT font, COLORREF color, const RECT *r, const char *s, UINT fmt);
/* A message box, in the menus' language. */
int  csui_message(HWND h, const char *s, UINT flags);
/* A heading with the manual's dark outline. */
void csui_heading(HDC dc, HFONT font, const RECT *r, const char *s, UINT fmt);

/* The page title: the yellow notch at the left of `band`, the title, the gold
 * double rule. Returns the x where the title ends (tabs go after it). */
int  csui_title(HDC dc, const CsUiFonts *f, const RECT *band, const char *title);
/* A tab in the title band: active (the page shown), focused (the tab row has
 * the selection). */
void csui_tab(HDC dc, const CsUiFonts *f, const RECT *r, const char *text, int active, int focused);
/* A key slot on the Controls page: the key's name, selected, or waiting for a key. */
void csui_keyslot(HDC dc, const CsUiFonts *f, const RECT *r, const char *text, int selected, int listening);
/* The first of these fonts, each smaller, that has s in w pixels; else the last. */
HFONT csui_fitting(HDC dc, const char *s, int w, HFONT a, HFONT b, HFONT c);
/* The width text takes in a font. */
int  csui_text_w(HDC dc, HFONT font, const char *s);
/* A section heading on a slanted box, with a gold leader line to the right. */
void csui_section(HDC dc, const CsUiFonts *f, const RECT *row, const char *text);
/* A setting: label, then "<  value  >" (the arrows' rectangles in *left, *right). */
void csui_option(HDC dc, const CsUiFonts *f, const RECT *row, const char *label, const char *value,
                 int selected, RECT *left, RECT *right);
void csui_button(HDC dc, const CsUiFonts *f, const RECT *r, const char *text, int selected);
/* The manual's note box: navy, cream text, wrapped. */
void csui_note(HDC dc, const CsUiFonts *f, const RECT *r, const char *text, COLORREF color);
/* A framed panel (the quit prompt): navy, pale edge, the top-right corner cut. */
void csui_panel(HDC dc, const CsUiFonts *f, const RECT *r);

#endif
