/* cs_options.h -- every setting as a table (cs_options.json), for the menus and settings.ini. */
#ifndef CS_OPTIONS_H
#define CS_OPTIONS_H

#include "cs_settings.h"

typedef struct { const char *text; int value; const char *ini; } CsChoice;
/* Where a setting is shown. None of the first four: everywhere. */
enum { CS_OPT_WINDOWS = 1, CS_OPT_DESKTOP = 2, CS_OPT_ANDROID = 4, CS_OPT_TOUCH = 8, CS_OPT_NEXT = 16 /* taken at the next start */, CS_OPT_PORT = 32 /* Linux and Android */ };
typedef struct {
    const char *id, *label, *heading, *help, *section, *key;    /* heading: before this row. section, key: settings.ini */
    int tab, column;
    const CsChoice *choice;             /* NULL: something to press */
    unsigned field;                     /* in CsSettings */
    int n, def, def_android;
    unsigned flags;
} CsOption;

extern CsOption cs_options[];           /* only "border" ever changes: the player's own pictures join its choices (cs_borders.c) */
extern const int cs_option_count;
extern const char *const cs_tab_name[];
#define CS_TAB_KEYS_PAGE 4              /* the keyboard's page: cs_keys.c's actions, not options */

int  cs_option_value(const CsSettings *s, const CsOption *o);
void cs_option_put(CsSettings *s, const CsOption *o, int value);
int  cs_option_index(const CsOption *o, int value);         /* the choice with that value, or the nearest */
int  cs_option_here(const CsOption *o, int touch);          /* shown on this system; touch: it has a touch screen */
int  cs_option_is(const CsOption *o, const char *id);
/* A pad button for an action: the action that had it takes the old one, so none is lost. */
void cs_option_pad(CsSettings *s, const CsOption *o, int button);

#endif
