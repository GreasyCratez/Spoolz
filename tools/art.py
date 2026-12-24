"""What moves on Spoolz's panel: the tapes and keys, the lamps, and the picture behind the Sounds tile."""
from functools import lru_cache
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

import panel
import panel_geom as G

HERE = Path(__file__).resolve().parent
TAPE = (24, 200)                   # how far the tape picture reaches: the tape from top to rail


@lru_cache(None)
def font(size, kind="bold"):
    name = {"semi": "BarlowSemiCondensed-SemiBold.ttf", "black": "TitilliumWeb-Black.ttf", "bold": "TitilliumWeb-Bold.ttf"}[kind]
    return ImageFont.truetype(str(HERE / "fonts" / name), size)


def strip(frames):
    w, h = frames[0].size
    im = Image.new("RGBA", (w, h * len(frames)))
    for i, f in enumerate(frames):
        im.paste(f, (0, i * h))
    return im


def fade_edges(im):
    """a baked shadow dies out before the picture's edge"""
    n = im.width
    y, x = np.mgrid[0:n, 0:n] - (n - 1) / 2.0
    a = np.asarray(im, np.float32).copy()
    a[..., 3] *= np.clip((n / 2.0 - np.hypot(x, y)) / (n * .16), 0, 1)
    return Image.fromarray(a.astype(np.uint8), "RGBA")


def tape(w):
    """a tape that is running: it catches the light, and a splice travels down it as the key uses it up"""
    s, h = 4, G.TAPE_BOT - G.TAPE_TOP - 26
    out = [Image.new("RGBA", (w, h))]
    for f in range(1, panel.FRAMES):
        im = Image.new("RGBA", (w * s, h * s))
        d = ImageDraw.Draw(im)
        d.rectangle([1.2 * s, 0, (w - 1.2) * s - 1, h * s], fill=(196, 128, 74, 255))
        d.rectangle([2.6 * s, 0, 4.4 * s, h * s], fill=(238, 184, 128, 255))
        y = (h - 12) * s * (f - 1) / (panel.FRAMES - 2.0)
        d.rectangle([1.2 * s, 0, (w - 1.2) * s - 1, y], fill=(120, 74, 46, 255))            # used up
        d.rectangle([1.2 * s, y, (w - 1.2) * s - 1, y + 11 * s], fill=(250, 246, 232, 255))    # white splicing tape
        out.append(im.resize((w, h), Image.LANCZOS))
    return strip(out)


def key_down(plate, k):
    """(picture strip, x, y): key k pressed, made from the plate itself"""
    x0, x1 = G.key_x(k)
    black = G.is_black(G.LOW + k)
    top, bot = G.KEYS_Y[0] + 1, (G.BLACK_Y + 3 if black else G.KEYS_Y[1] + 3)
    a, b = int(round(x0)), int(round(x1))
    w, h = b - a, bot - top
    cut = plate.crop((a, top, b, bot)).convert("RGB")
    px = np.asarray(cut, np.float32)
    sink = 3
    down = np.vstack([np.repeat(px[:1], sink, 0), px[:-sink]])
    t = np.linspace(0, 1, h)[:, None, None]
    side = np.ones((1, w, 1), np.float32)
    if black:
        down = down * (.55 + .2 * t)
    else:
        side[0, :3, 0] = (.45, .66, .84)                       # the neighbour's shadow
        side[0, -1, 0] = .7
        down = down * (.92 - .06 * t) * side * np.array([1.0, .955, .86])
    alpha = np.full((h, w), 255, np.uint8)
    if not black:                                              # the black keys lie over it
        for q in (k - 1, k + 1):
            if 0 <= q < panel.KEYS35 and G.is_black(G.LOW + q):
                p0, p1 = G.key_x(q)
                alpha[:G.BLACK_Y + 3 - top, max(0, int(round(p0)) - a):max(0, int(round(p1)) - a)] = 0
    im = Image.fromarray(np.dstack([np.clip(down, 0, 255).astype(np.uint8), alpha]), "RGBA")
    return strip([Image.new("RGBA", im.size)] + [im] * (panel.FRAMES - 1)), a, top


def lamp():
    """off, playing (amber), being printed (red)"""
    s, z = 4, 24
    out = []
    for body, glow in (((92, 74, 58), None), ((255, 196, 92), G.AMBER), ((255, 74, 52), G.RED)):
        im = Image.new("RGBA", (z * s, z * s))
        if glow:
            ImageDraw.Draw(im).ellipse([2 * s, 2 * s, (z - 2) * s, (z - 2) * s], fill=glow + (170,))
            im = im.filter(ImageFilter.GaussianBlur(3 * s))
        d = ImageDraw.Draw(im)
        d.ellipse([6 * s, 6 * s, 18 * s, 18 * s], fill=(120, 122, 126, 255))
        d.ellipse([7.4 * s, 7.4 * s, 16.6 * s, 16.6 * s], fill=body + (255,))
        d.ellipse([9.4 * s, 8.8 * s, 12.2 * s, 11 * s], fill=(255, 255, 255, 150 if glow else 60))
        out.append(im.resize((z, z), Image.LANCZOS))
    return strip(out)


def lock_light(size):
    s, (w, h) = 4, size
    im = Image.new("RGBA", (w * s, h * s))
    d = ImageDraw.Draw(im)
    cx, cy = (w - 21) * s, h * s / 2
    d.ellipse([cx - 11 * s, cy - 11 * s, cx + 11 * s, cy + 11 * s], fill=(236, 180, 70, 130))
    im = im.filter(ImageFilter.GaussianBlur(4 * s))
    ImageDraw.Draw(im).ellipse([cx - 5 * s, cy - 5 * s, cx + 5 * s, cy + 5 * s], fill=(255, 214, 120, 255))
    return im.resize((w, h), Image.LANCZOS)


def tile_art():
    """the Sounds mode tile: the keys, the rail and the running tapes, straight from the panel"""
    plate = Image.open(HERE / "chassis/plate_console.png").convert("RGBA")
    for k in (0, 4, 7, 12, 16):
        x0, x1 = G.tape_x(k)
        a = int(round(x0))
        file = tape(int(round(x1)) - a)
        h = file.height // panel.FRAMES
        plate.alpha_composite(file.crop((0, h * 9, file.width, h * 10)), (a, G.TAPE_TOP + 16))
        im, x, y = key_down(plate, k)
        plate.alpha_composite(im.crop((0, im.height // panel.FRAMES, im.width, 2 * im.height // panel.FRAMES)), (x, y))
    return plate.crop((60, 212, 388, 346)).resize((1080, 441), Image.LANCZOS).convert("RGB")
