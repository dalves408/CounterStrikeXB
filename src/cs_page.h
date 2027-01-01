/*
 * cs_page.h -- the settings page: tabs, the options of cs_options.json, the keyboard's keys, a help line and a row of
 * buttons, in the look of the game's manual (cs_ui.c). The F1 menu (cs_overlay.c) and the settings program
 * (config/config.c) show the same page; what differs is in the callbacks.
 */
#ifndef CS_PAGE_H
#define CS_PAGE_H

#include <windows.h>
#include "cs_keys.h"
#include "cs_options.h"

#define CS_PAGE_ROWS 26
#define CS_PAGE_TABS 8
#define CS_PAGE_BUTTONS 4

typedef struct CsPage CsPage;
/* A page of its own in place of the tabs while p->sub is set (port/src/live.c). The same calls, and a tick. */
typedef struct {
    void (*draw)(CsPage *, HDC dc, int w, int h);
    int  (*key)(CsPage *, int vk, int repeat);
    int  (*point)(CsPage *, int x, int y);
    int  (*click)(CsPage *, int x, int y, int right);
    int  (*tick)(CsPage *);
} CsPageSub;
struct CsPage {
    CsSettings *set;
    CsKeyMap *keys;
    int touch;                          /* this system has a touch screen */
    const char *button[CS_PAGE_BUTTONS];
    int buttons;
    int    (*count)(CsPage *, const CsOption *);                 /* how many of an option's choices this screen offers */
    int    (*get)(CsPage *, const CsOption *);                   /* the choice now */
    void   (*put)(CsPage *, const CsOption *, int choice);
    const char *(*text)(CsPage *, const CsOption *, int choice); /* what it is called; NULL: as in the table */
    void   (*act)(CsPage *, const CsOption *);                   /* a row to press (Edit the layout, ...) */
    void   (*keys_changed)(CsPage *);
    void   (*press)(CsPage *, int button);

    const CsPageSub *sub;
    /* where it is */
    int tab, sel, col, listen;          /* sel: -1 the tabs, then the rows, then the buttons' row */
    char status[220];                   /* instead of the help line, until the selection moves */
    /* what the last drawing put where */
    const CsOption *row[CS_PAGE_ROWS];
    int rows;
    RECT row_r[CS_PAGE_ROWS], prev_r[CS_PAGE_ROWS], next_r[CS_PAGE_ROWS], button_r[CS_PAGE_BUTTONS], tab_r[CS_PAGE_TABS];
    RECT slot_r[CSK_CONTROLS][CSK_SLOTS], reset_r;
};

void cs_page_open(CsPage *p);                       /* the first tab, nothing chosen but the first row */
void cs_page_draw(CsPage *p, HDC dc, int w, int h); /* the whole of it, background and all */
/* Each: 1 when it has to be drawn again. */
int  cs_page_key(CsPage *p, int vk, int repeat);    /* arrows, Enter, Tab, Page Up/Down, Delete; while a slot listens every key */
int  cs_page_point(CsPage *p, int x, int y);
int  cs_page_click(CsPage *p, int x, int y, int right);
int  cs_page_tab(CsPage *p, int dir);
int  cs_page_tick(CsPage *p);                       /* now and then while it is shown */
void cs_page_say(CsPage *p, const char *text);

#endif
