/* cs_lang.c -- see cs_lang.h. */
#include <stdlib.h>
#include <string.h>
#include "cs_lang.h"

typedef struct { const char *en, *tr[CS_LANGS - 1]; } Row;
static const Row ROWS[] = {             /* in strcmp's order */
#include "cs_lang_table.h"
};
static volatile int s_lang;

int  cs_lang_xbox(int lang) { static const int N[CS_LANGS] = { 1, 4, 6, 5, 7 }; return N[lang > 0 && lang < CS_LANGS ? lang : 0]; }
void cs_lang_set(int lang) { s_lang = lang > 0 && lang < CS_LANGS ? lang : CS_LANG_EN; }

static int compare(const void *key, const void *row) { return strcmp((const char *)key, ((const Row *)row)->en); }
const char *cs_tr(const char *en)
{
    int l = s_lang;
    const Row *r;
    if (!en || !en[0] || l == CS_LANG_EN) return en;
    r = bsearch(en, ROWS, sizeof ROWS / sizeof ROWS[0], sizeof ROWS[0], compare);
    return r ? r->tr[l - 1] : en;
}
