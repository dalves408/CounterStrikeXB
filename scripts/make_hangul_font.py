"""The Korean letters the menus use, for Linux and Android (port/src/hangul_font.h): many systems have none, or only in a
format port/src/gdi.c does not read. Cut out of Noto Sans CJK (SIL Open Font License 1.1) as TrueType outlines.

    python scripts/make_hangul_font.py <NotoSansCJK-Regular.ttc>        (needs fonttools; again after new Korean texts)
"""
import io
import json
import sys
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTCollection

ROOT = Path(__file__).resolve().parent.parent
rows = json.loads((ROOT / 'lang' / 'ui_strings.json').read_text(encoding='utf-8'))
letters = sorted({c for r in rows for c in r['ko'] if ord(c) > 0x2000} | set('한국어○□△'))
font = next(f for f in TTCollection(sys.argv[1]).fonts if 'KR' in f['name'].getDebugName(4) and 'Mono' not in f['name'].getDebugName(4))
cmap, glyphs, em = font.getBestCmap(), font.getGlyphSet(), font['head'].unitsPerEm
order, outlines, widths, codes = ['.notdef'], {'.notdef': TTGlyphPen(None).glyph()}, {'.notdef': (em, 0)}, {}
for ch in letters + ['H', 'a']:                         # those two: what gdi.c measures a font by
    name = 'u%04X' % ord(ch)
    pen = TTGlyphPen(None)
    glyphs[cmap[ord(ch)]].draw(Cu2QuPen(pen, em / 1000 * 1.5, reverse_direction=True))
    order.append(name); codes[ord(ch)] = name
    outlines[name] = pen.glyph(); widths[name] = (glyphs[cmap[ord(ch)]].width, 0)
b = FontBuilder(em, isTTF=True)
b.setupGlyphOrder(order); b.setupCharacterMap(codes); b.setupGlyf(outlines); b.setupHorizontalMetrics(widths)
b.setupHorizontalHeader(ascent=font['hhea'].ascent, descent=font['hhea'].descent)
b.setupNameTable({'familyName': 'CS Hangul', 'styleName': 'Regular', 'copyright': font['name'].getDebugName(0), 'licenseDescription': 'SIL Open Font License 1.1'})
b.setupOS2(); b.setupPost(keepGlyphNames=False)
f = io.BytesIO(); b.save(f); data = f.getvalue()
out = ['/* Written by scripts/make_hangul_font.py: %d letters of Noto Sans CJK KR, (c) 2014-2021 Adobe, SIL Open Font License 1.1' % len(letters),
       ' * (https://openfontlicense.org), made into TrueType outlines. */', 'static const unsigned char HANGUL_FONT[%d] = {' % len(data)]
out += [','.join(map(str, data[i:i + 48])) + ',' for i in range(0, len(data), 48)] + ['};', '']
(ROOT / 'port' / 'src' / 'hangul_font.h').write_text('\n'.join(out), encoding='utf-8', newline='\n')
print(len(letters), 'letters,', len(data), 'bytes')
