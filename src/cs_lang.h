/* cs_lang.h -- the language setting (settings.ini [display] language), as in the Halo 2 recompilation.
 *
 * The game's own text and voices follow the console's language, which the toolkit answers from RECOMP_XC_LANGUAGE when the
 * game starts; the disc has these five. The menus of this program (F1, config.exe) change at once: cs_ui.c draws every
 * text through cs_tr. Their texts are in lang/ui_strings.json (scripts/make_lang_table.py writes cs_lang_table.h). */
#ifndef CS_LANG_H
#define CS_LANG_H

enum { CS_LANG_EN, CS_LANG_FR, CS_LANG_IT, CS_LANG_ES, CS_LANG_KO, CS_LANGS };

int  cs_lang_xbox(int lang);            /* the console's number for it */
void cs_lang_set(int lang);             /* the menus' language from now on */
const char *cs_tr(const char *en);      /* the text in it (UTF-8); the same text when the table does not have it */
#define T(s) cs_tr(s)

#endif
