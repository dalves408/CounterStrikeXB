/* cs_options.c -- see cs_options.h. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "cs_options.h"
#include "cs_options_table.h"

int cs_option_value(const CsSettings *s, const CsOption *o) { return *(const int *)((const char *)s + o->field); }
void cs_option_put(CsSettings *s, const CsOption *o, int value) { *(int *)((char *)s + o->field) = value; }

int cs_option_index(const CsOption *o, int value)
{
    int i, best = 0;
    for (i = 1; i < o->n; i++)
        if (abs(o->choice[i].value - value) < abs(o->choice[best].value - value)) best = i;
    return best;
}

int cs_option_here(const CsOption *o, int touch)
{
#ifndef _WIN32
    if (o->flags & CS_OPT_WINDOWS) return 0;
#else
    if (o->flags & CS_OPT_PORT) return 0;
#endif
#ifdef __ANDROID__
    if (o->flags & CS_OPT_DESKTOP) return 0;
#else
    if (o->flags & CS_OPT_ANDROID) return 0;
#endif
    return touch || !(o->flags & CS_OPT_TOUCH);
}

int cs_option_is(const CsOption *o, const char *id) { return !strcmp(o->id, id); }

void cs_option_pad(CsSettings *s, const CsOption *o, int button)
{
    int i, old = cs_option_value(s, o);
    for (i = 0; i < CS_PAD_ACTIONS; i++) if (s->pad[i] == button) s->pad[i] = old;
    cs_option_put(s, o, button);
}
