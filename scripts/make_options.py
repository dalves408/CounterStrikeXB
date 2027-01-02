"""src/cs_options.json -> src/cs_options_table.h (every setting: its name, choices, help and place in settings.ini).

    python scripts/make_options.py          (--check: fails when the header is not up to date)
"""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOGGLE = [['Off', 0], ['On', 1]]
BUTTON = [['A / Cross', 0, 'a'], ['B / Circle', 1, 'b'], ['X / Square', 2, 'x'], ['Y / Triangle', 3, 'y'],
          ['LB / L1', 4, 'lb'], ['RB / R1', 5, 'rb'], ['LT / L2', 6, 'lt'], ['RT / R2', 7, 'rt'],
          ['Left stick click', 8, 'ls'], ['Right stick click', 9, 'rs'], ['Back / Share', 10, 'back'], ['Start / Options', 11, 'start']]
BUTTON_HELP = ('The button that does this while you play; the action that had it takes this one\'s. '
               'In the menus every button is as on the Xbox.')


def load():
    """The table with the short forms written out."""
    table = json.loads((ROOT / 'src' / 'cs_options.json').read_text(encoding='utf-8'))
    for o in table['options']:
        if o.get('action'):
            o['choices'] = []
            continue
        if o['choices'] == 'button':
            o['help'] = BUTTON_HELP
        if o['id'] == 'border':           # settings.ini has their names; the files are in borders/
            o['choices'] = [c if len(c) > 2 else c + [c[0]] for c in o['choices']]
        o['choices'] = [[c[0], c[1], str(c[2] if len(c) > 2 else c[1])]
                        for c in {'toggle': TOGGLE, 'button': BUTTON}.get(o['choices'], o['choices'])
                        ] if isinstance(o['choices'], str) else [[c[0], c[1], str(c[2] if len(c) > 2 else c[1])] for c in o['choices']]
    return table


def c(s):
    """s as a C string: UTF-8, whatever the compiler takes the file for."""
    if s is None:
        return 'NULL'
    out = ''
    for b in s.encode('utf-8'):
        if b >= 127 or b < 32:
            out += '\\n' if b == 10 else '\\%03o' % b
        else:
            out += '\\' + chr(b) if chr(b) in '"\\' else chr(b)
    return '"' + out + '"'


def header(table):
    out = ['/* Written by scripts/make_options.py from cs_options.json: change that. */',
           'enum { ' + ', '.join('CS_TAB_' + t.upper() for t in table['tabs']) + ', CS_TABS };',
           'const char *const cs_tab_name[CS_TABS] = { ' + ', '.join(c(t) for t in table['tabs']) + ' };']
    rows, lists = [], {}
    for o in table['options']:
        key = json.dumps(o['choices'])
        if o['choices'] and key not in lists:
            n = lists[key] = len(lists)
            out.append(f'static const CsChoice L{n}[] = {{ ' + ', '.join(f'{{ {c(t)}, {v}, {c(i)} }}' for t, v, i in o['choices']) + ' };')
        section, _, name = o.get('ini', '/').partition('/')
        flags = [{'windows': 'CS_OPT_WINDOWS', 'desktop': 'CS_OPT_DESKTOP', 'android': 'CS_OPT_ANDROID', 'touch': 'CS_OPT_TOUCH', 'port': 'CS_OPT_PORT'}[o['on']]] if 'on' in o else []
        flags += ['CS_OPT_NEXT'] if o.get('next_start') else []
        rows.append('    { %s, %s, %s, %s, %s, %s,\n      CS_TAB_%s, %d, %s, %s, %d, %d, %d, %s },' % (
            c(o['id']), c(o['label']), c(o.get('heading')), c(o['help']), c(section or None), c(name or None), o['tab'].upper(),
            o.get('column', 1) - 1, f'L{lists[key]}' if o['choices'] else 'NULL',
            f"offsetof(CsSettings, {o['field']})" if 'field' in o else '0', len(o['choices']), o.get('default', 0),
            o.get('default_android', o.get('default', 0)), ' | '.join(flags) or '0'))
    out += ['CsOption cs_options[] = {'] + rows + ['};', 'const int cs_option_count = (int)(sizeof cs_options / sizeof cs_options[0]);', '']
    return '\n'.join(out)


if __name__ == '__main__':
    path, text = ROOT / 'src' / 'cs_options_table.h', header(load())
    if '--check' in sys.argv:
        sys.exit(0 if path.is_file() and path.read_text(encoding='utf-8') == text else 'src/cs_options_table.h is old: run scripts/make_options.py')
    path.write_text(text, encoding='utf-8', newline='\n')
