"""lang/ui_strings.json -> src/cs_lang_table.h: the menus' texts in each language (src/cs_lang.c).

    python scripts/make_lang_table.py       (--check: fails when the header is not up to date)

Every row has the English text, exactly as the sources or cs_options.json have it, and its French, Italian, Spanish and
Korean. It stops when a translation is missing, its %s and %d differ from the English ones, a setting's text has no row, or
a row's English is nowhere any more.
"""
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_options

ROOT = Path(__file__).resolve().parent.parent
LANGS = ['fr', 'it', 'es', 'ko']        # cs_lang.h's order after English
SOURCES = ['src/cs_page.c', 'src/cs_overlay.c', 'src/cs_keys.c', 'src/cs_ui.c', 'src/cs_borders.c', 'src/cs_frame.c', 'src/cs_prompt_art.c', 'config/config.c',
           'config/report.inc', 'port/src/live.c', 'port/src/identity.c', 'port/src/touch.c', 'port/src/android.c', 'port/src/firstrun_posix.c']
FORMAT = re.compile(r'%[-+ 0#]*\d*(?:\.\d+)?(?:ll|l|h)?[diufxXscg%]')
SAME = re.compile(r'[\d.:x%]+|[\d.]+x  \(\w+\)|\dx MSAA|(LB|RB|LT|RT) / \w\d|Vulkan|Direct3D 11|Xbox Live|PlayStation \d|Xbox 360|Xbox One / Series|'
                  r'Switch Pro|Joy-Con|4:3 \(Xbox\)|Back / Share|Start / Options|English|Français|Italiano|Español|한국어')


def main():
    rows = json.loads((ROOT / 'lang' / 'ui_strings.json').read_text(encoding='utf-8'))
    table = make_options.load()
    shown = set(table['tabs'])
    for o in table['options']:
        shown |= {o['label'], o['help']} | {c[0] for c in o['choices']} | ({o['heading']} if o.get('heading') else set())
    source = ''
    for name in SOURCES:
        text = (ROOT / name).read_text(encoding='utf-8')
        source += re.sub(r'"\s*\n\s*"', '', text)                   # "one "  "two": one text
    errors, seen = [], set()
    for r in rows:
        en = r['en']
        if en in seen:
            errors.append(f'twice: {en!r}')
        seen.add(en)
        for lang in LANGS:
            if not r.get(lang):
                errors.append(f'no {lang}: {en!r}')
            elif FORMAT.findall(r[lang]) != FORMAT.findall(en):
                errors.append(f'{lang} has other % codes: {en!r}')
        if en not in shown and '"' + en.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"' not in source:
            errors.append(f'not used any more: {en!r}')
    errors += [f'a setting without a translation: {s!r}' for s in sorted(shown - seen) if not SAME.fullmatch(s)]
    if errors:
        sys.exit('\n'.join(errors))
    out = ['/* Written by scripts/make_lang_table.py from lang/ui_strings.json: change that. UTF-8. */']
    out += ['{ %s, { %s } },' % (make_options.c(r['en']), ', '.join(make_options.c(r[lang]) for lang in LANGS))
            for r in sorted(rows, key=lambda r: r['en'].encode('utf-8'))]
    path, text = ROOT / 'src' / 'cs_lang_table.h', '\n'.join(out) + '\n'
    if '--check' in sys.argv:
        sys.exit(0 if path.is_file() and path.read_text(encoding='utf-8') == text else 'src/cs_lang_table.h is old: run scripts/make_lang_table.py')
    path.write_text(text, encoding='utf-8', newline='\n')
    print(f'{len(rows)} texts, {len(LANGS)} languages')


if __name__ == '__main__':
    main()
