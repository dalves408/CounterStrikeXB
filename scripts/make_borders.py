"""The border pictures that come with the game (borders/, src/cs_borders.h), drawn from nothing but this script.

    python scripts/make_borders.py [sheet.png]          (sheet.png: how each looks around a 4:3 game on a 16:9 screen)

Each is 2560x1440. The left half sits at the screen's left edge and the right half at its right edge, so what matters is
in the outer 320 pixels (a 4:3 game on a 16:9 screen), and the picture goes on inwards for wider screens and phones.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT = Path(__file__).resolve().parent.parent / 'borders'
W, H, HW = 2560, 1440, 1280
RNG = np.random.default_rng(1999)


def noise(w, h, cell, octaves=4):
    """Soft noise, 0..1."""
    out, total, a = np.zeros((h, w)), 0, 1.0
    for _ in range(octaves):
        cw, ch = max(2, int(w / cell) + 2), max(2, int(h / cell) + 2)
        im = Image.fromarray((RNG.random((ch, cw)) * 255).astype('uint8')).resize((w, h), Image.BICUBIC)
        out += np.asarray(im, float) / 255 * a
        total += a
        a *= 0.5
        cell = max(2, cell / 2)
    out /= total
    return (out - out.min()) / (out.max() - out.min())


def arr(im): return np.asarray(im.convert('RGB'), float)
def img(a): return Image.fromarray(np.clip(a, 0, 255).astype('uint8'))
def lerp(a, b, t): return np.asarray(a, float) * (1 - t[..., None]) + np.asarray(b, float) * t[..., None]


def grad(stops):
    y = np.linspace(0, 1, H)
    c = np.stack([np.interp(y, [s[0] for s in stops], [s[1][i] for s in stops]) for i in range(3)], -1)
    return np.repeat(c[:, None, :], HW, 1)


def smooth(draw, size=(HW, H)):
    """What draw(d, k) draws, at twice the size and then reduced: clean edges. RGBA."""
    im = Image.new('RGBA', (size[0] * 2, size[1] * 2), (0, 0, 0, 0))
    draw(ImageDraw.Draw(im), 2)
    return im.resize(size, Image.LANCZOS)


def over(a, layer):
    im = img(a).convert('RGBA')
    im.alpha_composite(layer)
    return arr(im)


def ring(d, k, x, y, r, c, w=2): d.ellipse([(x - r) * k, (y - r) * k, (x + r) * k, (y + r) * k], outline=c, width=int(w * k))


def blueprint():
    a = grad([(0, (34, 70, 112)), (0.4, (18, 44, 82)), (1, (8, 22, 46))])

    def draw(d, k):
        for x in range(20, HW, 40):
            d.line([x * k, 0, x * k, H * k], fill=(70, 112, 160, 120 if (x // 40) % 4 == 0 else 50), width=k)
        for y in range(0, H, 40):
            d.line([0, y * k, HW * k, y * k], fill=(70, 112, 160, 120 if (y // 40) % 4 == 2 else 50), width=k)
        gold, dim = (226, 198, 42, 255), (226, 198, 42, 120)
        for r, w, c in ((118, 5, gold), (100, 1.5, dim), (62, 2, dim), (190, 1.5, dim), (420, 1.5, (226, 198, 42, 60)), (640, 1.5, (226, 198, 42, 45))):
            ring(d, k, 160, 720, r, c, w)
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            d.line([(160 + dx * 24) * k, (720 + dy * 24) * k, (160 + dx * 140) * k, (720 + dy * 140) * k], fill=gold, width=5 * k)
        ring(d, k, 160, 720, 5, gold, 5)
        for s in range(0, 360, 10):
            t = np.radians(s)
            r1 = 184 if s % 30 else 176
            d.line([(160 + np.cos(t) * r1) * k, (720 + np.sin(t) * r1) * k, (160 + np.cos(t) * 198) * k, (720 + np.sin(t) * 198) * k], fill=dim, width=2 * k)
        for y in (150, H - 150):                                        # the manual's double rule with its notch
            d.line([0, y * k, HW * k, y * k], fill=gold, width=7 * k)
            d.line([0, (y + 12) * k, HW * k, (y + 12) * k], fill=(150, 132, 30, 255), width=2 * k)
        d.polygon([0, 110 * k, 44 * k, 150 * k, 0, 190 * k], fill=gold)
        d.polygon([0, (H - 190) * k, 44 * k, (H - 150) * k, 0, (H - 110) * k], fill=gold)
    return over(a, smooth(draw)), 'line = 3\nline_color = E2C62A\nshadow = 26\n'


def radar():
    a = lerp((6, 22, 12), (10, 40, 20), noise(HW, H, 300))
    yy, xx = np.mgrid[0:H, 0:HW]
    dx, dy = xx - 160, yy - 720
    r, t = np.hypot(dx, dy), (np.degrees(np.arctan2(dy, dx)) + 62) % 360
    sweep = np.clip((t - 250) / 110, 0, 1) ** 2 * (r < 620)
    a += sweep[..., None] * np.array([20, 120, 50])
    a += (np.sin(yy * np.pi / 2) * 2)[..., None]

    def draw(d, k):
        c = (70, 220, 110)
        for rr in range(70, 1400, 70):
            ring(d, k, 160, 720, rr, c + ((150 if rr % 140 == 0 else 70) if rr <= 630 else 40,), 2)
        for s in range(0, 360, 30):
            q = np.radians(s)
            d.line([(160 + np.cos(q) * 20) * k, (720 + np.sin(q) * 20) * k, (160 + np.cos(q) * 1500) * k, (720 + np.sin(q) * 1500) * k], fill=c + (45,), width=2 * k)
        for x, y, s in ((92, 560, 9), (236, 804, 9), (210, 470, 7), (70, 930, 8), (262, 1080, 7), (128, 330, 7), (470, 640, 9), (420, 980, 8)):
            for g, al in ((3.2, 35), (2.1, 70), (1, 255)):
                d.ellipse([(x - s * g) * k, (y - s * g) * k, (x + s * g) * k, (y + s * g) * k], fill=(150, 255, 170, al) if g > 1 else (215, 255, 220, 255))
        d.polygon([160 * k, 700 * k, 174 * k, 734 * k, 160 * k, 726 * k, 146 * k, 734 * k], fill=(240, 255, 240, 255))
    return over(a, smooth(draw)), 'line = 3\nline_color = 3FBF62\nshadow = 30\n'


def stone(w, h, base, spread):
    n = noise(w, h, 90, 5)
    a = lerp(np.array(base) - spread, np.array(base) + spread, n)
    return a + (RNG.random((h, w, 1)) - 0.5) * 16


def bevel(a, x0, y0, x1, y1, light, dark, n=6):
    """A block's lit top and left edge and its shaded bottom and right one."""
    x0, y0, X1, Y1 = max(x0, 0), max(y0, 0), min(x1, a.shape[1]), min(y1, a.shape[0])
    for i in range(n):
        q = 1 - i / n
        if y0 + i < Y1: a[y0 + i, x0:X1] += light * q
        if y1 - 1 - i < a.shape[0] and y1 - 1 - i >= y0: a[y1 - 1 - i, x0:X1] -= dark * q
        if x0 + i < X1: a[y0:Y1, x0 + i] += light * q * 0.7
        if x1 - 1 - i < a.shape[1] and x1 - 1 - i >= x0: a[y0:Y1, x1 - 1 - i] -= dark * q


def desert():
    a = stone(HW, H, (196, 158, 104), 26)
    rows = 10
    bh = H // rows
    for r in range(rows):
        x = -((r % 2) * 105)
        while x < HW:
            w = 210
            x0, x1 = max(x, 0), min(x + w, HW)
            if x1 > x0:
                a[r * bh:(r + 1) * bh, x0:x1] *= 0.86 + RNG.random() * 0.24
                bevel(a, x + 3, r * bh + 3, x + w - 3, (r + 1) * bh - 3, 30, 46, 7)
                a[r * bh:r * bh + 3, x0:x1] *= 0.45
                a[(r + 1) * bh - 3:(r + 1) * bh, x0:x1] *= 0.45
                if x >= 0: a[r * bh:(r + 1) * bh, x:x + 3] *= 0.45
                if x + w <= HW: a[r * bh:(r + 1) * bh, x + w - 3:x + w] *= 0.45
            x += w
    worn = np.clip((noise(HW, H, 160, 5) - 0.62) * 5, 0, 1)
    a = a * (1 - worn[..., None] * 0.35) + worn[..., None] * 0.35 * np.array([226, 200, 152])
    y = np.linspace(0, 1, H)
    return a * (1.06 - 0.42 * y)[:, None, None], 'line = 4\nline_color = 2E2214\nshadow = 60\n'


def crates():
    a = np.zeros((H, HW, 3))
    cw, ch = 320, 288
    for cy in range(5):
        for cx in range(4):
            g = noise(cw, ch, 60, 3)
            grain = np.asarray(Image.fromarray((RNG.random((ch, 8)) * 255).astype('uint8')).resize((cw, ch), Image.BICUBIC), float) / 255
            up = np.asarray(Image.fromarray((RNG.random((8, cw)) * 255).astype('uint8')).resize((cw, ch), Image.BICUBIC), float) / 255
            tone = 0.88 + RNG.random() * 0.2
            c = lerp((112, 74, 38), (156, 110, 62), 0.35 * g + 0.65 * grain)
            for p in range(1, 6):                                       # boards
                y = p * ch // 6
                c[y - 2:y + 1] *= 0.45
                c[y + 1:y + 3] += 14
            yy, xx = np.mgrid[0:ch, 0:cw]
            dist = np.abs((xx - cw / 2) * ch / cw * (1 if (cx + cy) % 2 else -1) - (yy - ch / 2)) * cw / np.hypot(cw, ch)
            beam = lerp((126, 86, 46), (172, 124, 72), 0.3 * g + 0.7 * grain)
            c[dist < 30] *= 0.55
            c[dist < 24] = beam[dist < 24] * 0.96
            post = lerp((126, 86, 46), (176, 128, 74), 0.3 * g + 0.7 * up)
            b = 38
            for s in (slice(0, b), slice(ch - b, ch)):
                c[s] = beam[s]
            c[b:b + 7, b:-b] *= 0.55
            for s in (slice(0, b), slice(cw - b, cw)):
                c[:, s] = post[:, s]
            c[b:-b, b:b + 7] *= 0.55
            bevel(c, 0, 0, cw, ch, 34, 60, 5)
            for x in (19, cw - 19):
                for y in (19, ch - 19):
                    d = np.hypot(xx - x, yy - y)
                    c[d < 7] = (70, 66, 62)
                    c[d < 4] = (150, 146, 140)
            a[cy * ch:(cy + 1) * ch, cx * cw:(cx + 1) * cw] = c * tone
    a *= (0.72 + 0.36 * noise(HW, H, 500, 2))[..., None]
    return a, 'line = 4\nline_color = 1C120A\nshadow = 70\n'


def steel():
    brush = np.asarray(Image.fromarray((RNG.random((H, 24)) * 255).astype('uint8')).resize((HW, H), Image.BICUBIC), float) / 255
    a = lerp((84, 92, 102), (122, 131, 142), 0.6 * brush + 0.4 * noise(HW, H, 260))
    ph, pw = 360, 320
    for y in range(0, H, ph):
        for x in range(0, HW, pw):
            a[y:y + ph, x:x + pw] *= 0.9 + RNG.random() * 0.16
            bevel(a, x + 3, y + 3, x + pw - 3, y + ph - 3, 46, 52, 5)
            a[y:y + 3, x:x + pw] *= 0.3; a[y + ph - 3:y + ph, x:x + pw] *= 0.3
            a[y:y + ph, x:x + 3] *= 0.3; a[y:y + ph, x + pw - 3:x + pw] *= 0.3

    def draw(d, k):
        for y in range(0, H, ph):
            for x in range(0, HW, pw):
                for i in range(4):
                    for j in (0, 1):
                        for px, py in ((x + 32 + i * (pw - 64) / 3, y + 28 + j * (ph - 56)),):
                            d.ellipse([(px - 10) * k, (py - 8) * k, (px + 12) * k, (py + 14) * k], fill=(20, 24, 30, 130))
                            d.ellipse([(px - 9) * k, (py - 9) * k, (px + 9) * k, (py + 9) * k], fill=(112, 120, 130, 255))
                            d.ellipse([(px - 7) * k, (py - 8) * k, (px + 4) * k, (py + 3) * k], fill=(182, 190, 200, 255))
    a = over(a, smooth(draw))
    rust = np.clip((noise(HW, H, 220, 6) - 0.66) * 4, 0, 1)
    return a * (1 - rust[..., None] * 0.5) + rust[..., None] * 0.5 * np.array([112, 70, 42]), 'line = 4\nline_color = 14181E\nshadow = 60\n'


def camouflage():
    a = np.zeros((H, HW, 3)) + (96, 104, 68)
    for c, cell, cut in (((62, 76, 46), 260, 0.52), ((120, 106, 72), 230, 0.58), ((36, 42, 30), 200, 0.64)):
        n = noise(HW, H, cell, 3)
        m = img(np.repeat(((n > cut) * 255.0)[..., None], 3, -1)).filter(ImageFilter.GaussianBlur(1.6))
        a = lerp(a, c, arr(m)[..., 0] / 255)
    yy, xx = np.mgrid[0:H, 0:HW]
    a += (((xx + yy) % 4 < 2) * 7.0 - 3.5)[..., None] + (((xx - yy) % 4 < 2) * 6.0 - 3)[..., None]      # the cloth
    return a * (0.82 + 0.26 * noise(HW, H, 400, 2))[..., None], 'line = 4\nline_color = 14180E\nshadow = 60\n'


def hazard():
    a = stone(HW, H, (58, 60, 62), 12)
    yy, xx = np.mgrid[0:H, 0:HW]
    band, edge = 132, 10
    stripe = ((xx + yy) % 160) < 80
    wear = np.clip((noise(HW, H, 60, 5) - 0.60) * 6, 0, 1)
    paint = np.where(stripe[..., None], np.array([236, 184, 20.]), np.array([24, 24, 24.]))
    paint = paint * (1 - wear[..., None] * 0.55) + a * wear[..., None] * 0.55
    m = xx < band
    a[m] = paint[m]
    a[(xx >= band) & (xx < band + edge)] = (20, 20, 20)
    a[(xx >= band + edge) & (xx < band + edge + 3)] += 26
    for y in range(0, H, 480):
        a[y:y + 4, band + edge:] *= 0.4
        a[y + 4:y + 7, band + edge:] += 16

    def draw(d, k):
        for y in range(60, H, 240):
            for x in range(188, HW, 220):
                d.ellipse([(x - 11) * k, (y - 11) * k, (x + 13) * k, (y + 15) * k], fill=(10, 10, 10, 150))
                d.ellipse([(x - 10) * k, (y - 10) * k, (x + 10) * k, (y + 10) * k], fill=(92, 95, 98, 255))
                d.line([(x - 6) * k, (y + 4) * k, (x + 6) * k, (y - 4) * k], fill=(34, 35, 36, 255), width=3 * k)
    return over(a, smooth(draw)), 'line = 4\nline_color = ECB814\nshadow = 50\n'


def midnight():
    a = grad([(0, (14, 20, 32)), (0.5, (22, 31, 48)), (1, (9, 13, 22))])
    yy, xx = np.mgrid[0:H, 0:HW]
    d = np.abs(((xx + yy) % 48) - 24) < 1.0
    e = np.abs(((xx - yy) % 48) - 24) < 1.0
    a += ((d | e) * 5.0)[..., None]
    a += (RNG.random((H, HW, 1)) - 0.5) * 3                             # no steps in the dark
    return a, 'line = 1\nline_color = 3A4A66\nshadow = 40\n'


ALL = {'Blueprint': blueprint, 'Radar': radar, 'Desert': desert, 'Crates': crates, 'Steel': steel, 'Camouflage': camouflage, 'Hazard': hazard, 'Midnight': midnight}


def font(px):
    return ImageFont.truetype('bahnschrift.ttf', px)


def example():
    """A picture to draw over: which part shows on which screen."""
    im = Image.new('RGB', (1920, 1080), (52, 56, 64))
    d = ImageDraw.Draw(im)
    for x, c in ((720, (70, 78, 92)), (540, (64, 96, 128)), (480, (54, 120, 110)), (240, (196, 150, 40)), (144, (184, 84, 44))):
        d.rectangle([0, 0, x - 1, 1079], fill=c)
        d.rectangle([1920 - x, 0, 1919, 1079], fill=c)
    for x in range(0, 1921, 60):
        d.line([x, 0, x, 1079], fill=(0, 0, 0), width=1)
    for y in range(0, 1081, 60):
        d.line([0, y, 1919, y], fill=(0, 0, 0), width=1)

    def up(text, x, side):
        t = Image.new('RGBA', (900, 40), (0, 0, 0, 0))
        ImageDraw.Draw(t).text((450, 20), text, font=font(26), fill=(255, 255, 255, 255), anchor='mm', stroke_width=2, stroke_fill=(0, 0, 0, 255))
        t = t.rotate(90, expand=True)
        im.paste(t, (x - 20 if side == 0 else 1920 - x - 20, 90), t)
    for s in (0, 1):
        up('16:10 screen, 4:3 game: 144 pixels', 72, s)
        up('16:9 screen, 4:3 game: 240 pixels', 192, s)
        up('20:9 phone, 4:3 game: 480 pixels', 360, s)
        up('21:9 screen, 4:3 game: 540 pixels', 510, s)
        up('the game covers this on nearly every screen', 640, s)
    for i, line in enumerate(('The middle is always', 'behind the game.', '', 'Draw over this picture,', 'save it in the borders folder', 'under a name of your own.')):
        d.text((960, 380 + i * 46), line, font=font(32), fill=(255, 255, 255), anchor='mm', stroke_width=2, stroke_fill=(0, 0, 0))
    (OUT / 'example').mkdir(exist_ok=True)
    im.save(OUT / 'example' / 'My border.png', optimize=True)
    (OUT / 'example' / 'My border.ini').write_text(
        '; Beside the picture, under the same name. Every line may be left out.\n'
        '; fit: edges, cover, stretch or tile (README.txt)\nfit = edges\n'
        '; a line around the game: how wide (on a 1080 line screen), its colour\nline = 3\nline_color = E2C62A\n'
        '; a shadow beside the game: how wide\nshadow = 30\n', newline='\r\n')


if __name__ == '__main__':
    OUT.mkdir(exist_ok=True)
    sheet = Image.new('RGB', (4 * 660, 2 * 380), (255, 255, 255))
    for i, (name, make) in enumerate(ALL.items()):
        half, ini = make()
        im = img(np.concatenate([half, half[:, ::-1]], 1))
        im.save(OUT / f'{name}.jpg', quality=86, optimize=True, subsampling=0)
        (OUT / f'{name}.ini').write_text(ini, newline='\r\n')
        im = im.resize((640, 360), Image.LANCZOS)
        ImageDraw.Draw(im).rectangle([80, 0, 559, 359], fill=(0, 0, 0))
        sheet.paste(im, (i % 4 * 660 + 10, i // 4 * 380 + 10))
    example()
    if len(sys.argv) > 1:
        sheet.save(sys.argv[1])
