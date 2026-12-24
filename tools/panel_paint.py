"""panel_paint.py - what is printed on Spoolz: black engraving on brushed silver and on white paint (3x screen pixels),
and the key caps.

    python tools/panel_paint.py     writes tools/chassis/print_<page>.png and key_<name>.png

Uses gc_mark.stamp for the Greasy.wtf logo (never text).
"""
import math
import os
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gc_mark  # noqa: E402
import panel  # noqa: E402
import panel_geom as G  # noqa: E402

S = 3
OUT = os.path.join(HERE, "chassis")


def font(size, kind="semi"):
    name = {"semi": "BarlowSemiCondensed-SemiBold.ttf", "medium": "BarlowSemiCondensed-Medium.ttf",
            "black": "TitilliumWeb-Black.ttf", "serif": "DejaVuSerif-Bold.ttf"}[kind]
    return ImageFont.truetype(os.path.join(HERE, "fonts", name), int(round(size * S)))


def text(d, x, y, s, size, fill=G.INK, anchor="lm", track=0.0, kind="semi"):
    f = font(size, kind)
    if not track:
        d.text((x * S, y * S), s, font=f, fill=fill, anchor=anchor)
        return f.getlength(s) / S
    w = sum(f.getlength(c) for c in s) / S + track * (len(s) - 1)
    cx = x - w / 2.0 if anchor[0] == "m" else x - w if anchor[0] == "r" else x
    for c in s:
        d.text((cx * S, y * S), c, font=f, fill=fill, anchor="l" + anchor[1])
        cx += f.getlength(c) / S + track
    return w


def frame(d, box, title):
    """an engraved line round the plate, broken by the column's name"""
    x0, y0, x1, y1 = box
    f = font(19)
    w = sum(f.getlength(c) for c in title) / S + 3.0 * (len(title) - 1)
    m, y, cx = 8, y0 + 15, (x0 + x1) / 2.0
    ln = int(1.3 * S)
    d.line([(x0 + m + 16) * S, y * S, (cx - w / 2 - 12) * S, y * S], fill=G.INK, width=ln)
    d.line([(cx + w / 2 + 12) * S, y * S, (x1 - m - 16) * S, y * S], fill=G.INK, width=ln)
    text(d, cx, y, title, 19, G.INK, "mm", 3.0)


def scale(d, x, y, bipolar, steps=0):
    r = G.KNOB[0] * G.PPU
    n = steps if 2 <= steps <= 12 else 11
    for i in range(n):
        a = math.radians(-G.SWEEP / 2.0 + G.SWEEP * i / (n - 1))
        major = i in (0, n - 1) or (n % 2 == 1 and i == n // 2) or 2 <= steps <= 12
        centre = bipolar and n % 2 == 1 and i == n // 2
        p = [(x + q * math.sin(a), y - q * math.cos(a)) for q in (r + 5, r + (13 if centre else 12 if major else 9.5))]
        d.line([(p[0][0] * S, p[0][1] * S), (p[1][0] * S, p[1][1] * S)], fill=G.INK if major else G.SOFT,
               width=int((3.0 if centre else 2.0 if major else 1.4) * S))


def cabinet():
    """white paint, a little uneven, brushed on long ago"""
    rng = np.random.default_rng(8)
    h, w = G.H * S, G.W * S
    big = np.asarray(Image.fromarray((rng.random((9, 14)) * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC), np.float32) - 127
    lines = np.asarray(Image.fromarray((rng.random((h // 3, 24)) * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC), np.float32) - 127
    v = big * .022 + lines * .012
    im = np.array(G.WHITE, np.float32)[None, None] + v[..., None] * np.array([1, 1, .95], np.float32)
    return Image.fromarray(np.clip(im, 0, 255).astype(np.uint8))


def brushed():
    """silver, brushed from left to right"""
    rng = np.random.default_rng(9)
    h, w = G.H * S, G.W * S
    fine = np.asarray(Image.fromarray((rng.random((h, w // 90)) * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC), np.float32) - 127
    long = np.asarray(Image.fromarray((rng.random((h // 2, w // 400)) * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC), np.float32) - 127
    v = fine * .055 + long * .05
    im = np.array(G.SILVER, np.float32)[None, None] + v[..., None]
    return Image.fromarray(np.clip(im, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(.6))


def header(im, d, page):
    gc_mark.stamp(im, 64 * S, int((G.HEADER_Y - 100 / gc_mark.ASPECT / 2) * S), 100 * S, G.INK)
    x = 184 + text(d, 184, G.HEADER_Y - 1, "SPOOLZ", 28, G.INK, "lm", 5.0, "serif") + 20
    d.line([x * S, (G.HEADER_Y - 14) * S, x * S, (G.HEADER_Y + 14) * S], fill=G.SOFT, width=int(1.4 * S))
    text(d, x + 20, G.HEADER_Y, G.SUBTITLE[page], 23, G.SOFT, "lm", 0.4, "medium")
    text(d, G.JEWEL[0] - 26, G.HEADER_Y, page, 22, G.INK, "rm", 3.2)


def paint(page, ground, silver):
    im = ground.copy()
    for x0, y0, x1, y1 in G.plates(page):
        q = tuple(int(v * S) for v in (x0 - 4, y0 - 4, x1 + 4, y1 + 4))
        im.paste(silver.crop(q), q[:2])
    d = ImageDraw.Draw(im)
    header(im, d, page)
    for caption, box, _ in G.columns(page):
        frame(d, box, caption)
    if page == "CONSOLE":
        frame(d, G.TRACK_FRAME, "THE FRAME")
    if page == "LOAD":
        frame(d, G.LIST_FRAME, "FILES")
    for i, cell in G.cells(page):
        p = G.parts(cell)
        par = panel.params[i]
        scale(d, p["knob"][0], p["knob"][1], par[3] < 0, len(par[7]) if par[6] == "choice" else 0)
        text(d, p["name"][0], p["name"][1], G.short(i), 22, G.INK, "lm", 1.4)
    for box, title, x, y, lines in G.notes(page):
        if box:
            frame(d, box, title)
        for line in lines:
            text(d, x, y, line, 23, G.SOFT, "lm", 0.2, "medium")
            y += 32 if line else 18
    im.save(os.path.join(OUT, "print_%s.png" % page.lower()), compress_level=1)


CREAM, BLACK = ((236, 233, 224), (22, 22, 24)), ((36, 36, 38), (242, 238, 228))


def key_colour(name):
    return CREAM if name.startswith("pick") or name in ("bropen", "brfolder") else BLACK


def key_print(name, box):
    w, h = box[2] - box[0], box[3] - box[1]
    base, ink = key_colour(name)
    im = Image.new("RGB", (w * S, h * S), base)
    d = ImageDraw.Draw(im)
    cx, cy = w / 2.0, h / 2.0
    s = G.KEY_TEXT[name]
    if s in "<>":
        q = -1 if s == "<" else 1
        d.polygon([((cx - 8 * q) * S, (cy - 12) * S), ((cx + 11 * q) * S, cy * S), ((cx - 8 * q) * S, (cy + 12) * S)], fill=ink)
    elif name.startswith("pick"):
        text(d, cx - 11, cy, s, 28, ink, "mm", 0, "serif")
    elif name == "lock":
        text(d, cx - 9, cy, s, 22, ink, "mm", 1.0)
    else:
        text(d, cx, cy, s, 22, ink, "mm", 1.0)
    im.save(os.path.join(OUT, "key_%s.png" % name))


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    ground, silver = cabinet(), brushed()
    with ThreadPoolExecutor(4) as ex:
        list(ex.map(lambda p: paint(p, ground, silver), G.PAGES))
    for page in G.PAGES:
        for name, box in G.keys(page).items():
            key_print(name, box)
    print("print: %d pages" % len(G.PAGES))
