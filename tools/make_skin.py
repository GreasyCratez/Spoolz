#!/usr/bin/env python3
"""Spoolz skin: writes Plugin Skins (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

The look is a 1960s/70s tape-replay keyboard console, drawn as our own design: walnut end cheeks, a warm ivory panel
with dark-brown engraved lettering, bakelite knobs with spun-chrome caps, a chicken-head STATION selector with its
five positions engraved round it, push-tab pick-lists for the three tracks and the KEYS mode, and a printed 35-key
keyboard strip (G to F) along the bottom edge. The right of the first page is the console's nameplate: the wordmark
"spoolz" with its two o's drawn as tape reels, a smoked window onto the hanging tape strips, and the crate mark.
One accent colour (burnt orange) marks what is selected; everything else is ivory, brown, bakelite and chrome.

Tabs (function keys):
  PANEL   Q-Link columns: SOUND Station / Track A / Track B / Track C, PLAY Tone / Pitch / Volume / Velocity,
          TAPE Wow / Flutter / Wear / Hiss, KEYS Start / Return / Release / Keys.
  TAPE    Q-Link columns: Drift / Sag / Bleed / Mech, then Tape / Bend Range / Width (its fourth Q-Link unmapped),
          beside a drawing of one key's tape path and a card of plain words.
  BENT    the console's electronics after a circuit bender got to it (tools/bent_board.py, shared by the family;
          tools/bent_spec.py).

Choice parameters are drawn selectors built from images and buttons (never the MPC's MenuOverlay, which draws blank
for third-party plugins): STATION is a knob (127-frame film strip whose pointer snaps to the five detents) with five
radio buttons engraved round it; TRACK A/B/C and KEYS are rows of radio push-tabs; MOTOR is the BENT page's segmented
switch.

One layout table drives TUI.json, the Q-Link frames, the touch check and the preview renders, so the previews show
exactly the geometry the MPC gets (text is approximate: the MPC draws value labels in Titillium Web).

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--marker-font <path, mock-ups only>]
"""
import argparse
import json
import math
import os
import shutil
import sys
import tempfile

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, overlay_component)
import bent_board  # noqa: E402  the BENT page, shared look across the GreasyCratez family
import bent_spec   # noqa: E402  (registers Spoolz's oxide mask and tape-reel mascot)

FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
FONT_MED = os.path.join(HERE, "fonts", "BarlowSemiCondensed-Medium.ttf")
FONT_MONT = os.path.join(HERE, "fonts", "Montserrat-VF.ttf")
FONT_ARCHIVO = os.path.join(HERE, "fonts", "ArchivoBlack-Regular.ttf")


def _font_shim():
    """bent_board.py draws its board text in Windows' Bahnschrift, Consolas and Arial Black (the family is built on
    Windows). Away from Windows those files are missing, so point the board at stand-ins from tools/fonts and the
    system: the BENT page then renders anywhere, and on Windows nothing changes."""
    if os.path.isfile(os.path.join(bent_board.SYS_FONTS, "bahnschrift.ttf")):
        return
    mono = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
    monob = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"
    sub = {"bahnschrift.ttf": FONT_SEMI, "consola.ttf": mono if os.path.isfile(mono) else FONT_MED,
           "consolab.ttf": monob if os.path.isfile(monob) else FONT_SEMI, "ariblk.ttf": FONT_ARCHIVO}
    d = tempfile.mkdtemp(prefix="spoolz_fonts_")
    for name, src in sub.items():
        shutil.copyfile(src, os.path.join(d, name))
    bent_board.SYS_FONTS = d


_font_shim()

# ------------------------------------------------------------------------------------------------------------------
# Parameters: a mirror of src/spool_params.h (checked against build/params.json)
# ------------------------------------------------------------------------------------------------------------------
PARAMS = ["Volume", "Pitch", "Tone", "Station", "Track A", "Track B", "Track C", "Wow", "Flutter", "Drift", "Sag", "Wear",
          "Hiss", "Start", "Return", "Release", "Mech", "Bleed", "Tape", "Keys", "Velocity", "Bend Range", "Width",
          "Capstan", "Spring", "Stretch", "Splice", "Azimuth", "Magnet", "Motor", "Bend"]
P = {n: i for i, n in enumerate(PARAMS)}
# Parameters with a list of choices (filled from build/params.json in main()). host_sim guesses "choice" for any knob
# whose text takes few values (Bend Range here is an int knob), so only these are taken as choices.
MENU_PARAMS = ["Station", "Track A", "Track B", "Track C", "Keys", "Motor"]
CHOICES = {}
BOOLS = ["Bend"]
PDEF = {}            # name -> (normalised default, display text), from params.json


def H(name):
    return "Parameter %d" % P[name]


# ------------------------------------------------------------------------------------------------------------------
# Palette: ivory panel, dark-brown engraving, walnut, bakelite, chrome, one accent (burnt orange)
# ------------------------------------------------------------------------------------------------------------------
IVORY_TOP = (242, 233, 212)
IVORY_BOT = (229, 216, 190)
INK = (66, 42, 26)              # the engraving
INK_SOFT = (128, 100, 76)
INK_FAINT = (176, 154, 128)
ACCENT = (198, 84, 34)          # burnt orange: what is selected
ACCENT_HI = (226, 118, 60)
CREAM = (246, 236, 214)         # value text
SLOT = (52, 34, 22)
WALNUT_HI, WALNUT_LO = (118, 72, 42), (58, 32, 18)
BAKE = (36, 24, 18)             # bakelite
OXIDE = (104, 56, 30)           # tape
W, HT = 1280, 628
SS = 4

# Console geometry
CHEEK = 30                      # walnut end cheeks, each side
KEYS_Y0, KEYS_Y1 = 566, 622     # the printed keyboard strip
HEAD_Y = 22                     # column headings (centre)
CTRL_TOP = 46                   # top of the controls
CTRL_BOT = 538                  # bottom of the controls
GAP = 10                        # Q-Link frame gap round each column's controls

KNOB = 64
PDY, VAL_H = 30, 20             # knob bottom -> value slot; value slot height (the name is printed in the gap)
PILL_W = 96                     # value slot width
CELL_W = 130
ROW_STEP = 126                  # knob rows: 46, 172, 298, 424

# PANEL columns
C1X = 200                       # SOUND (station + three track pick-lists), 288 wide
C1W = 288
KCOLS = [452, 618, 786]         # PLAY, TAPE, KEYS
ART_X0, ART_X1 = 896, 1236      # the nameplate: wordmark, tape window, crate mark

SEL = 68                        # the STATION selector knob
SEL_CY = 128
SEL_R = 74                      # radius of the engraved positions
SEL_ANG = [-100, -50, 0, 50, 100]
LEG_W, LEG_H = 54, 24

TAB_H = 34                      # push-tab height
TRACK_Y = [222, 330, 438]       # top of each track block (caption, then 2 rows of tabs)
KEYS_W = 140

# TAPE columns
TCOLS = [120, 286]
TAPE_ART_X0 = 392


def font(path, size):
    return ImageFont.truetype(path, size)


def mont(size, weight="SemiBold"):
    f = ImageFont.truetype(FONT_MONT, size)
    f.set_variation_by_name(weight)
    return f


def rgba(rgb, a=255):
    return tuple(rgb) + (a,)


def argb(rgb, a=255):
    return "%02x%02x%02x%02x" % (a, rgb[0], rgb[1], rgb[2])


def mix(c1, c2, t):
    return tuple(int(round(c1[i] + (c2[i] - c1[i]) * t)) for i in range(3))


def tracked(d, xy, text, fnt, fill, track=1.5, anchor="mm"):
    """Text with letter spacing. anchor 'mm' = centred on xy, 'lm' left, 'rm' right."""
    widths = [d.textlength(ch, font=fnt) for ch in text]
    total = sum(widths) + track * (len(text) - 1)
    x = xy[0] - total / 2 if anchor[0] == "m" else (xy[0] - total if anchor[0] == "r" else xy[0])
    asc, desc = fnt.getmetrics()
    y = xy[1] - (asc + desc) / 2 + desc * 0.35 if anchor[1] == "m" else xy[1]
    for ch, w_ in zip(text, widths):
        d.text((x, y), ch, font=fnt, fill=fill)
        x += w_ + track
    return total


def text_width(text, fnt, track):
    tmp = ImageDraw.Draw(Image.new("RGBA", (4, 4)))
    return sum(tmp.textlength(ch, font=fnt) for ch in text) + track * (len(text) - 1)


def engraved(im, xy, text, fnt, track=1.5, anchor="mm", col=INK):
    """Engraved lettering on the ivory: the ink, with a faint light edge below it (the cut catches the light)."""
    lyr = Image.new("RGBA", im.size, (0, 0, 0, 0))
    tracked(ImageDraw.Draw(lyr), (xy[0], xy[1] + 1), text, fnt, (255, 252, 240, 150), track, anchor)
    im.alpha_composite(lyr)
    tracked(ImageDraw.Draw(im), xy, text, fnt, rgba(col), track, anchor)


def downsample(im, w, h):
    return im.resize((w, h), Image.LANCZOS)


def linear(w, h, c1, c2, angle_deg=90):
    """Linear gradient; angle 90 = top to bottom, 0 = left to right."""
    a = math.radians(angle_deg)
    dx, dy = math.cos(a), math.sin(a)
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    p = xx * dx + yy * dy
    t = (p - p.min()) / max(1e-6, p.max() - p.min())
    c1, c2 = np.array(c1, np.float32), np.array(c2, np.float32)
    arr = c1[None, None, :] + (c2 - c1)[None, None, :] * t[..., None]
    return Image.fromarray(np.clip(arr + 0.5, 0, 255).astype(np.uint8), "RGB")


def metal(big, cx, cy, r, base=168, amp=70, lobes=2, rot=-35.0, spin=True, seed=1, tint=(1.0, 1.0, 1.02)):
    """Polished or spun metal disc (RGBA, big x big): brightness swings round the angle (the room reflected in it),
    a lit top-left, fine concentric spin lines."""
    yy, xx = np.mgrid[0:big, 0:big].astype(np.float32)
    dx, dy = xx - cx, yy - cy
    rr = np.sqrt(dx * dx + dy * dy)
    ang = np.arctan2(dy, dx)
    b = base + amp * np.cos(lobes * (ang - math.radians(rot)))
    b += 22 * np.cos(ang - math.radians(-135))
    if spin:
        rng = np.random.default_rng(seed)
        rings = rng.normal(0, 1, 4096).astype(np.float32)
        idx = np.clip((rr / max(r, 1) * 4000).astype(np.int32), 0, 4095)
        b += 7 * rings[idx]
    b = np.clip(b, 0, 255)
    rgb = np.stack([b * tint[0], b * tint[1], b * tint[2]], -1)
    a = np.clip((r - rr) * 1.5, 0, 1) * 255
    arr = np.concatenate([np.clip(rgb, 0, 255), a[..., None]], -1).astype(np.uint8)
    return Image.fromarray(arr, "RGBA")


def frame(img, k, frames):
    hh = img.height // frames
    return img.crop((0, k * hh, img.width, (k + 1) * hh))


# ------------------------------------------------------------------------------------------------------------------
# Hardware
# ------------------------------------------------------------------------------------------------------------------
def knob_strip(size, frames=127, sweep=300.0):
    """The console knob from above: a glossy brown-black bakelite body with twenty-four flutes round its skirt, a
    spun-chrome cap set into its top, and an ivory pointer line across the skirt. Lit from the top left; the flutes
    turn with the knob."""
    big = size * SS
    c = big / 2
    R = big * 0.45
    yy, xx = np.mgrid[0:big, 0:big].astype(np.float32)
    dx, dy = xx - c, yy - c
    rr = np.sqrt(dx * dx + dy * dy)
    ang = np.arctan2(dy, dx)
    rn = rr / R
    L = np.cos(ang - math.radians(-135))
    cap_r = 0.50
    cap = metal(big, c, c, R * cap_r, base=188, amp=46, lobes=2, rot=-40, spin=True, seed=4)
    bake = np.array(BAKE, np.float32)
    shadow = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).ellipse([c - R + big * 0.02, c - R + big * 0.05, c + R + big * 0.04, c + R + big * 0.075],
                                   fill=(50, 30, 14, 120))
    shadow = shadow.filter(ImageFilter.GaussianBlur(big * 0.03))
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    nfl = 24
    for fi in range(frames):
        v = fi / (frames - 1)
        rot = math.radians(-90 - sweep / 2 + sweep * v)
        ph = nfl * (ang - rot)
        edge = 1.0 - 0.035 * (0.5 + 0.5 * np.cos(ph))                     # the fluted outline
        slope = np.sin(ph)                                                 # which way each flute's face looks
        sk = np.clip((rn - cap_r) / (1 - cap_r), 0, 1)
        shade = 0.55 + 0.32 * L * (0.4 + 0.6 * sk) + 0.22 * slope * np.cos(ang - math.radians(-135) + 1.2) * (rn > 0.62)
        shade += 0.55 * np.exp(-((rn - 0.80) / 0.08) ** 2) * np.clip(L, 0, 1) ** 3      # the gloss ring on the shoulder
        shade -= 0.25 * np.clip((rn - 0.93) / 0.07, 0, 1)
        shade = np.where(np.abs(rn - cap_r - 0.015) < 0.03, 0.30, shade)              # the seat round the cap
        col = bake[None, None, :] * shade[..., None] * 1.6
        col += np.clip(shade - 0.95, 0, 1)[..., None] * 260                          # specular
        a = np.clip((R * edge - rr) * 1.4, 0, 1) * 255
        body = Image.fromarray(np.concatenate([np.clip(col, 0, 255), a[..., None]], -1).astype(np.uint8), "RGBA")
        im = Image.alpha_composite(shadow, body)
        im = Image.alpha_composite(im, cap)
        d = ImageDraw.Draw(im)
        d.ellipse([c - R * cap_r, c - R * cap_r, c + R * cap_r, c + R * cap_r], outline=(70, 66, 62, 255), width=SS)
        ux, uy = math.cos(rot), math.sin(rot)
        px, py = -uy, ux
        hw = big * 0.022
        r0, r1 = R * (cap_r + 0.07), R * 0.95
        quad = [(c + ux * r0 + px * hw, c + uy * r0 + py * hw), (c + ux * r1 + px * hw, c + uy * r1 + py * hw),
                (c + ux * r1 - px * hw, c + uy * r1 - py * hw), (c + ux * r0 - px * hw, c + uy * r0 - py * hw)]
        d.polygon(quad, fill=(244, 234, 210, 255))
        d.line([(c + ux * R * 0.1, c + uy * R * 0.1), (c + ux * R * (cap_r - 0.06), c + uy * R * (cap_r - 0.06))],
               fill=(60, 56, 54, 255), width=SS)                                      # the line cut in the cap
        strip.paste(downsample(im, size, size), (0, fi * size))
    return strip


def selector_strip(size, n=5, frames=127):
    """The STATION selector: a chicken-head bakelite pointer knob on a round skirt. The pointer snaps to the n
    detents (frame f shows detent round(f / (frames - 1) * (n - 1))), at the angles of SEL_ANG."""
    big = size * SS
    c = big / 2
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    cache = {}
    for fi in range(frames):
        k = int(round(fi / (frames - 1) * (n - 1)))
        if k not in cache:
            a = math.radians(SEL_ANG[k] - 90)
            ux, uy = math.cos(a), math.sin(a)
            px, py = -uy, ux
            im = Image.new("RGBA", (big, big), (0, 0, 0, 0))
            sh = Image.new("RGBA", (big, big), (0, 0, 0, 0))
            dsh = ImageDraw.Draw(sh)
            rb = big * 0.25

            def head(ox, oy, grow=0.0):
                tip, tail = big * (0.47 + grow), big * (0.36 + grow)
                wt, wb = big * (0.065 + grow), big * (0.17 + grow)
                return [(c + ox + ux * tip + px * wt, c + oy + uy * tip + py * wt),
                        (c + ox + ux * tip - px * wt, c + oy + uy * tip - py * wt),
                        (c + ox - ux * tail - px * wb, c + oy - uy * tail - py * wb),
                        (c + ox - ux * tail + px * wb, c + oy - uy * tail + py * wb)]
            dsh.ellipse([c - rb + big * 0.02, c - rb + big * 0.05, c + rb + big * 0.02, c + rb + big * 0.05], fill=(50, 30, 14, 120))
            dsh.polygon(head(big * 0.02, big * 0.05), fill=(50, 30, 14, 120))
            im = Image.alpha_composite(im, sh.filter(ImageFilter.GaussianBlur(big * 0.025)))
            body = Image.new("L", (big, big), 0)
            db = ImageDraw.Draw(body)
            db.ellipse([c - rb, c - rb, c + rb, c + rb], fill=255)
            db.polygon(head(0, 0), fill=255)
            body = body.filter(ImageFilter.GaussianBlur(SS * 0.4))
            yy, xx = np.mgrid[0:big, 0:big].astype(np.float32)
            gx, gy = xx - c, yy - c
            light = (-(gx * 0.7071) - (gy * 0.7071)) / (big * 0.5)            # brighter to the top left
            ridge = 1 - np.minimum(np.abs(gx * px + gy * py) / (big * 0.17), 1)  # the pointer's rounded spine
            along = (gx * ux + gy * uy) / big
            shade = 0.62 + 0.38 * light + 0.30 * ridge * (along > -0.3)
            col = np.array(BAKE, np.float32)[None, None, :] * shade[..., None] * 1.7
            col += np.clip(shade - 0.98, 0, 1)[..., None] * 300
            arr = np.concatenate([np.clip(col, 0, 255), np.asarray(body, np.float32)[..., None]], -1).astype(np.uint8)
            im = Image.alpha_composite(im, Image.fromarray(arr, "RGBA"))
            d = ImageDraw.Draw(im)
            d.line([(c + ux * big * 0.05, c + uy * big * 0.05), (c + ux * big * 0.43, c + uy * big * 0.43)],
                   fill=(244, 234, 210, 255), width=int(SS * 2.2))                           # the ivory inlay
            im = Image.alpha_composite(im, metal(big, c, c, big * 0.075, base=196, amp=40, spin=False))   # the screw cap
            cache[k] = downsample(im, size, size)
        strip.paste(cache[k], (0, fi * size))
    return strip


def push_tab(text, on, w, h, fsize=16):
    """A console push-tab (one key of an interlocking row). Off: an ivory tab standing proud, brown lettering.
    On: pressed in, its face the accent colour, ivory lettering."""
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    bw, bh = w * SS, h * SS
    r = 5 * SS
    m = Image.new("L", (bw, bh), 0)
    ImageDraw.Draw(m).rounded_rectangle([SS, SS, bw - SS, bh - SS], radius=r, fill=255)
    if on:
        face = linear(bw, bh, mix(ACCENT, (0, 0, 0), 0.18), ACCENT_HI, 90).convert("RGBA")
    else:
        face = linear(bw, bh, (250, 244, 230), (222, 208, 180), 90).convert("RGBA")
    big.paste(face, (0, 0), m)
    d = ImageDraw.Draw(big)
    if on:
        d.rounded_rectangle([SS, SS, bw - SS, bh - SS], radius=r, outline=rgba(mix(ACCENT, (0, 0, 0), 0.45)), width=SS)
        d.line([(r, SS * 2.5), (bw - r, SS * 2.5)], fill=(60, 20, 6, 120), width=SS * 2)          # pressed: shade at the top
    else:
        d.rounded_rectangle([SS, SS, bw - SS, bh - SS], radius=r, outline=rgba(INK_SOFT), width=SS)
        d.line([(r, SS * 2.5), (bw - r, SS * 2.5)], fill=(255, 255, 255, 200), width=SS)           # the lit top edge
        d.line([(r, bh - SS * 2.5), (bw - r, bh - SS * 2.5)], fill=(120, 96, 70, 150), width=SS)  # the shade below
    f = font(FONT_SEMI, int(fsize * SS))
    tracked(d, (bw / 2, bh / 2 + (SS if on else 0)), text.upper(), f, rgba(CREAM if on else INK), track=SS * 1.0)
    return downsample(big, w, h)


def legend_button(text, on, w=LEG_W, h=LEG_H):
    """One engraved position of the STATION selector. Off: the engraving alone. On: the engraving in the accent
    colour with a short bar under it, so the chosen position reads at a glance."""
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    f = mont(int(15 * SS), "Bold")
    col = ACCENT if on else INK
    if not on:
        tracked(d, (w * SS / 2, h * SS * 0.42 + SS), text, f, (255, 252, 240, 150), track=SS * 0.8)
    tracked(d, (w * SS / 2, h * SS * 0.42), text, f, rgba(col), track=SS * 0.8)
    if on:
        d.rounded_rectangle([w * SS * 0.26, h * SS * 0.80, w * SS * 0.74, h * SS * 0.80 + SS * 3], radius=SS * 1.5,
                            fill=rgba(ACCENT))
    return downsample(big, w, h)


# ------------------------------------------------------------------------------------------------------------------
# The console: walnut cheeks, ivory panel, keyboard strip
# ------------------------------------------------------------------------------------------------------------------
def walnut(w, h, seed=3):
    """Walnut grain running down the cheek: long streaks, darker lines with a slow wave."""
    rng = np.random.default_rng(seed)
    small = rng.normal(0, 1, (max(2, h // 30), w)).astype(np.float32)
    streaks = np.asarray(Image.fromarray(small).resize((w, h), Image.BILINEAR), np.float32)
    xx = np.arange(w, dtype=np.float32)
    lines = np.zeros(w, np.float32)
    for _ in range(9):
        cc, s = rng.uniform(0, w), rng.uniform(0.5, 1.6)
        lines += np.exp(-((xx - cc) / s) ** 2) * rng.uniform(0.4, 1.0)
    yy = np.arange(h, dtype=np.float32)[:, None]
    wav = np.sin(yy / 70.0 + xx[None, :] / 9.0) * 1.4
    shift = np.clip(np.round(wav).astype(np.int32), -2, 2)
    lines2 = lines[np.clip(np.arange(w)[None, :] + shift, 0, w - 1)]
    return streaks * 4.0 - lines2 * 14.0


def cheek(im, x0, left):
    w, h = CHEEK, HT
    base = np.array(linear(w, h, WALNUT_HI, WALNUT_LO, 90), np.float32)
    base += walnut(w, h, 3 if left else 8)[..., None] * np.array([1.0, 0.66, 0.44], np.float32)[None, None, :]
    xx = np.arange(w, dtype=np.float32)
    u = xx / (w - 1) if left else 1 - xx / (w - 1)          # 0 at the outer edge, 1 at the panel
    roll = 1.0 - 0.38 * (1 - np.sin(np.clip(u, 0, 1) * math.pi * 0.5)) ** 2 + 0.16 * np.exp(-((u - 0.78) / 0.12) ** 2)
    base *= roll[None, :, None]
    im.paste(Image.fromarray(np.clip(base, 0, 255).astype(np.uint8), "RGB").convert("RGBA"), (x0, 0))
    d = ImageDraw.Draw(im, "RGBA")
    ex = x0 + w - 1 if left else x0
    d.line([(ex, 0), (ex, h)], fill=(24, 12, 6, 220), width=2)
    sh = Image.new("RGBA", im.size, (0, 0, 0, 0))                 # the cheek's shadow on the panel
    sx = x0 + w if left else x0 - 10
    ImageDraw.Draw(sh).rectangle([sx, 0, sx + 10, h], fill=(40, 20, 8, 70))
    m = Image.new("L", im.size, 0)
    ImageDraw.Draw(m).rectangle([sx, 0, sx + 10, h], fill=255)
    sh = sh.filter(ImageFilter.GaussianBlur(4))
    sh.putalpha(ImageChops.multiply(sh.getchannel("A"), m))
    im.alpha_composite(sh)


def panel(im):
    """The ivory panel between the cheeks: a quiet top-to-bottom gradient, a very fine grain, an engraved border."""
    x0, x1 = CHEEK, W - CHEEK
    w, h = x1 - x0, KEYS_Y0 - 6
    base = np.array(linear(w, h, IVORY_TOP, IVORY_BOT, 90), np.float32)
    base += np.random.default_rng(12).normal(0, 1.1, (h, w)).astype(np.float32)[..., None]
    im.paste(Image.fromarray(np.clip(base, 0, 255).astype(np.uint8), "RGB").convert("RGBA"), (x0, 0))
    d = ImageDraw.Draw(im, "RGBA")
    d.rectangle([x0 + 6, 6, x1 - 7, KEYS_Y0 - 14], outline=rgba(INK_FAINT, 160), width=1)
    # the chrome trim and felt over the keys
    d.rectangle([x0, KEYS_Y0 - 6, x1, KEYS_Y0 - 3], fill=(196, 196, 198))
    d.line([(x0, KEYS_Y0 - 6), (x1, KEYS_Y0 - 6)], fill=(248, 248, 250), width=1)
    d.rectangle([x0, KEYS_Y0 - 3, x1, KEYS_Y0], fill=(92, 22, 20))


def keyboard(im):
    """The printed 35-key keyboard (G to F): 21 ivory naturals, 14 bakelite sharps, seen from above."""
    x0, x1 = CHEEK, W - CHEEK
    y0, y1 = KEYS_Y0, KEYS_Y1
    n = 21
    kw = (x1 - x0) / n
    big = Image.new("RGBA", ((x1 - x0) * SS, (HT - y0) * SS), (20, 12, 8, 255))
    d = ImageDraw.Draw(big)
    names = "GABCDEF"
    ivory = linear(int(kw * SS), (y1 - y0) * SS, (252, 248, 236), (226, 216, 194), 90).convert("RGBA")
    for i in range(n):
        kx = i * kw * SS
        m = Image.new("L", ivory.size, 0)
        ImageDraw.Draw(m).rounded_rectangle([SS, 0, ivory.width - SS, ivory.height - SS], radius=SS * 3, fill=255)
        big.paste(ivory, (int(kx), 0), m)
        d.line([(kx + SS * 2, ivory.height - SS * 4), (kx + ivory.width - SS * 2, ivory.height - SS * 4)],
               fill=(180, 166, 140, 255), width=SS)
    bh = (y1 - y0) * 0.60 * SS
    bw = kw * 0.58 * SS
    for i in range(n - 1):
        if names[i % 7] in "GACDF":
            cx = (i + 1) * kw * SS
            d.rounded_rectangle([cx - bw / 2 + SS, 0, cx + bw / 2 + SS * 2, bh + SS * 2], radius=SS * 2, fill=(20, 12, 8, 120))
            d.rounded_rectangle([cx - bw / 2, 0, cx + bw / 2, bh], radius=SS * 2, fill=(30, 22, 18, 255))
            d.rounded_rectangle([cx - bw / 2 + SS * 3, SS, cx + bw / 2 - SS * 3, bh - SS * 5], radius=SS * 2,
                                fill=(56, 44, 38, 255))
            d.line([(cx - bw / 2 + SS * 5, SS * 3), (cx - bw / 2 + SS * 5, bh - SS * 8)], fill=(110, 100, 94, 200), width=SS)
    im.alpha_composite(downsample(big, x1 - x0, HT - y0), (x0, y0))


def scale_ticks(d, cx, cy, r0, r1, n=11, sweep=300.0, col=INK_SOFT, centre=False):
    for k in range(n):
        a = math.radians(-90 - sweep / 2 + sweep * k / (n - 1))
        long_ = k in (0, n - 1) or (centre and k == n // 2)
        rr1 = r1 + (2 if long_ else 0)
        d.line([(cx + math.cos(a) * r0, cy + math.sin(a) * r0), (cx + math.cos(a) * rr1, cy + math.sin(a) * rr1)],
               fill=rgba(col), width=2 if long_ else 1)


def value_slot(im, cx, y):
    """The recessed window the MPC writes a knob's value into."""
    big = Image.new("RGBA", (PILL_W * SS, VAL_H * SS), (0, 0, 0, 0))
    dd = ImageDraw.Draw(big)
    dd.rounded_rectangle([0, 0, PILL_W * SS - 1, VAL_H * SS - 1], radius=4 * SS, fill=rgba(SLOT))
    dd.rounded_rectangle([0, 0, PILL_W * SS - 1, VAL_H * SS - 1], radius=4 * SS, outline=(20, 12, 6, 255), width=SS)
    dd.line([(4 * SS, SS * 2), (PILL_W * SS - 4 * SS, SS * 2)], fill=(0, 0, 0, 120), width=SS * 2)
    x = int(cx - PILL_W // 2)
    im.alpha_composite(downsample(big, PILL_W, VAL_H), (x, y))
    ImageDraw.Draw(im, "RGBA").line([(x + 4, y + VAL_H), (x + PILL_W - 4, y + VAL_H)], fill=(255, 252, 240, 170), width=1)


def crate_mark(d, cx, cy, s, col, fill):
    """Our record crate: an open slatted box seen from the front, a record peeking out."""
    w, h = 26 * s, 17 * s
    d.ellipse([cx - 9 * s, cy - h / 2 - 9 * s, cx + 9 * s, cy - h / 2 + 9 * s], outline=rgba(col), width=max(1, int(1.6 * s)))
    d.ellipse([cx - 2.4 * s, cy - h / 2 - 2.4 * s, cx + 2.4 * s, cy - h / 2 + 2.4 * s], fill=rgba(col))
    d.rectangle([cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2], fill=rgba(fill), outline=rgba(col), width=max(1, int(1.8 * s)))
    for k in (-1, 1):
        d.line([(cx + k * w / 6, cy - h / 2), (cx + k * w / 6, cy + h / 2)], fill=rgba(col), width=max(1, int(1.4 * s)))
    d.line([(cx - w / 2, cy), (cx + w / 2, cy)], fill=rgba(col), width=max(1, int(1.2 * s)))


def console(im):
    im.alpha_composite(Image.new("RGBA", (W, HT), (20, 12, 8, 255)))
    panel(im)
    keyboard(im)
    cheek(im, 0, True)
    cheek(im, W - CHEEK, False)


# ------------------------------------------------------------------------------------------------------------------
# The wordmark: "spoolz" in a heavy lower case, dark brown; the two o's are tape reels joined by a run of tape
# ------------------------------------------------------------------------------------------------------------------
def reel(d, cx, cy, r, k):
    """A tape reel at k x scale: flange with three windows, the brown tape pack showing through, a hub with notches."""
    d.ellipse([(cx - r) * k, (cy - r) * k, (cx + r) * k, (cy + r) * k], fill=rgba(INK))
    d.ellipse([(cx - r * 0.86) * k, (cy - r * 0.86) * k, (cx + r * 0.86) * k, (cy + r * 0.86) * k], fill=rgba(OXIDE))
    for j in range(3):                                             # the flange's spokes between the windows
        a = math.radians(-90 + j * 120)
        ux, uy = math.cos(a), math.sin(a)
        px, py = -uy, ux
        hw = r * 0.17
        d.polygon([((cx + px * hw) * k, (cy + py * hw) * k), ((cx + ux * r * 0.9 + px * hw * 1.6) * k, (cy + uy * r * 0.9 + py * hw * 1.6) * k),
                   ((cx + ux * r * 0.9 - px * hw * 1.6) * k, (cy + uy * r * 0.9 - py * hw * 1.6) * k), ((cx - px * hw) * k, (cy - py * hw) * k)],
                  fill=rgba(INK))
    d.ellipse([(cx - r * 0.38) * k, (cy - r * 0.38) * k, (cx + r * 0.38) * k, (cy + r * 0.38) * k], fill=rgba(INK))
    d.ellipse([(cx - r * 0.22) * k, (cy - r * 0.22) * k, (cx + r * 0.22) * k, (cy + r * 0.22) * k], fill=rgba(ACCENT))
    d.ellipse([(cx - r * 0.09) * k, (cy - r * 0.09) * k, (cx + r * 0.09) * k, (cy + r * 0.09) * k], fill=rgba(INK))


def wordmark(im, cx, base_y, xh=54):
    K3 = 4
    f = ImageFont.truetype(FONT_ARCHIVO, int(xh * K3 * 1.9))
    probe = ImageDraw.Draw(Image.new("L", (4, 4)))
    xbox = probe.textbbox((0, 0), "x", font=f, anchor="ls")
    scale = xh * K3 / (xbox[3] - xbox[1])
    f = ImageFont.truetype(FONT_ARCHIVO, int(xh * K3 * 1.9 * scale))
    gap = xh * K3 * 0.06
    r = xh * K3 * 0.56                                             # reel radius: a little bigger than the x-height
    pieces = [("sp", "t"), ("o", "r"), ("o", "r"), ("lz", "t")]
    widths = []
    for t, kind in pieces:
        widths.append(probe.textlength(t, font=f) if kind == "t" else 2 * r)
    total = sum(widths) + gap * (len(pieces) - 1)
    cw, ch = int(total + 40 * K3), int(xh * K3 * 2.4)
    lyr = Image.new("RGBA", (cw, ch), (0, 0, 0, 0))
    d = ImageDraw.Draw(lyr)
    by = ch * 0.66
    x = 20 * K3
    reel_c = []
    for (t, kind), wdt in zip(pieces, widths):
        if kind == "t":
            d.text((x, by), t, font=f, fill=rgba(INK), anchor="ls")
        else:
            reel_c.append((x + r, by - xh * K3 / 2))
        x += wdt + gap
    (ax, ay), (bx, byy) = reel_c
    d.line([(ax, ay + r * 0.97), (bx, byy + r * 0.97)], fill=rgba(OXIDE), width=int(K3 * 3))   # the tape between them
    for rx, ry in reel_c:
        reel(d, rx / K3, ry / K3, r / K3, K3)
    small = downsample(lyr, cw // K3, ch // K3)
    im.alpha_composite(small, (int(cx - small.width / 2), int(base_y - by / K3)))


def tape_window(im, x0, y0, w, h):
    """A smoked window onto the hanging tape strips: one strip per key, three faint lanes on each (tracks A, B, C), the
    head bar across them, a soft reflection in the glass."""
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    m = Image.new("L", big.size, 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=10 * SS, fill=255)
    inside = linear(w * SS, h * SS, (44, 30, 22), (24, 16, 12), 90).convert("RGBA")
    d = ImageDraw.Draw(inside)
    n = 12
    sw = (w * SS - 24 * SS) / n
    for i in range(n):
        sx0 = 12 * SS + i * sw + SS * 2
        sx1 = sx0 + sw - SS * 4
        sag = (i % 3) * SS * 3
        strip = linear(int(sx1 - sx0), h * SS, mix(OXIDE, (255, 255, 255), 0.06), mix(OXIDE, (0, 0, 0), 0.35), 0).convert("RGBA")
        inside.alpha_composite(strip, (int(sx0), int(-SS * 6 + sag)))
        for lane in (1, 2):
            lx = sx0 + (sx1 - sx0) * lane / 3
            d.line([(lx, 0), (lx, h * SS)], fill=(40, 22, 12, 110), width=SS)
        d.line([(sx0 + SS * 2, 0), (sx0 + SS * 2, h * SS)], fill=(190, 140, 100, 70), width=SS)
    hy = h * SS * 0.62                                                       # the head bar
    d.rectangle([0, hy - 10 * SS, w * SS, hy + 10 * SS], fill=(150, 152, 156, 255))
    d.rectangle([0, hy - 10 * SS, w * SS, hy - 7 * SS], fill=(226, 228, 232, 255))
    d.rectangle([0, hy + 7 * SS, w * SS, hy + 10 * SS], fill=(90, 92, 98, 255))
    for i in range(n):
        hx = 12 * SS + (i + 0.5) * sw
        d.rounded_rectangle([hx - 6 * SS, hy - 5 * SS, hx + 6 * SS, hy + 5 * SS], radius=2 * SS, fill=(110, 112, 118, 255))
        d.line([(hx, hy - 5 * SS), (hx, hy + 5 * SS)], fill=(40, 40, 44, 255), width=SS)
    refl = Image.new("RGBA", big.size, (0, 0, 0, 0))                          # the glass
    ImageDraw.Draw(refl).polygon([(w * SS * 0.05, 0), (w * SS * 0.30, 0), (w * SS * 0.02, h * SS), (-w * SS * 0.2, h * SS)],
                                 fill=(255, 250, 240, 26))
    inside.alpha_composite(refl.filter(ImageFilter.GaussianBlur(SS * 6)))
    big.paste(inside, (0, 0), m)
    dd = ImageDraw.Draw(big)
    dd.rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=10 * SS, outline=(176, 178, 182, 255), width=SS * 3)
    dd.rounded_rectangle([SS * 3, SS * 3, w * SS - SS * 4, h * SS - SS * 4], radius=8 * SS, outline=(40, 30, 24, 255), width=SS)
    im.alpha_composite(downsample(big, w, h), (x0, y0))


# ------------------------------------------------------------------------------------------------------------------
# Layout: PANEL and TAPE (one table drives the TUI, the Q-Link frames, the touch check and the previews)
# ------------------------------------------------------------------------------------------------------------------
TRACK_NAMES = ["Flute", "Strings", "Cello", "Choir", "Brass", "Vibes", "Reed", "Organ"]
STATION_TEXT = ["A", "A+B", "B", "B+C", "C"]
KEYS_TEXT = ["Fold", "Vari", "Real"]


def knob(param, col, cx, row, strip="knob.png"):
    return dict(kind="knob", param=param, col=col, cx=cx, cy=CTRL_TOP + KNOB // 2 + row * ROW_STEP, size=KNOB, strip=strip)


def panel_widgets():
    wg = []
    # column 1: SOUND
    wg.append(dict(kind="sel", param="Station", col=0, cx=C1X, cy=SEL_CY, size=SEL, strip="station.png"))
    for k, ang in enumerate(SEL_ANG):
        a = math.radians(ang - 90)
        lx, ly = C1X + math.cos(a) * SEL_R, SEL_CY + math.sin(a) * SEL_R
        wg.append(dict(kind="btn", param="Station", col=0, idx=k, n=5, x=int(round(lx - LEG_W / 2)), y=int(round(ly - LEG_H / 2)),
                       w=LEG_W, h=LEG_H, img="station_%d" % k))
    tw = (C1W - 3 * 4) // 4
    for t, (param, ty) in enumerate(zip(("Track A", "Track B", "Track C"), TRACK_Y)):
        for k, name in enumerate(TRACK_NAMES):
            r, c = divmod(k, 4)
            wg.append(dict(kind="btn", param=param, col=0, idx=k, n=8, x=C1X - C1W // 2 + c * (tw + 4),
                           y=ty + 22 + r * (TAB_H + 4), w=tw, h=TAB_H, img="track_%s" % name.lower()))
    # columns 2..4: knobs
    for col, names in enumerate((["Tone", "Pitch", "Volume", "Velocity"], ["Wow", "Flutter", "Wear", "Hiss"],
                                 ["Start", "Return", "Release"])):
        for row, p in enumerate(names):
            wg.append(knob(p, col + 1, KCOLS[col], row))
    # the KEYS selector at the bottom of column 4: three push-tabs level with the value slots' bottom
    kw = (KEYS_W - 2 * 4) // 3
    ky = CTRL_BOT - 44
    for k, t in enumerate(KEYS_TEXT):
        wg.append(dict(kind="btn", param="Keys", col=3, idx=k, n=3, x=KCOLS[2] - KEYS_W // 2 + k * (kw + 4), y=ky, w=kw, h=44,
                       img="keys_%s" % t.lower()))
    return wg


def tape_widgets():
    wg = []
    for row, p in enumerate(["Drift", "Sag", "Bleed", "Mech"]):
        wg.append(knob(p, 0, TCOLS[0], row))
    for row, p in enumerate(["Tape", "Bend Range", "Width"]):
        wg.append(knob(p, 1, TCOLS[1], row))
    return wg


def widget_box(wd):
    k = wd["kind"]
    if k == "knob":
        return wd["cx"] - CELL_W // 2, wd["cy"] - wd["size"] // 2, CELL_W, wd["size"] + PDY + VAL_H
    if k == "sel":
        s = wd["size"]
        return wd["cx"] - s // 2, wd["cy"] - s // 2, s, s
    return wd["x"], wd["y"], wd["w"], wd["h"]


def qrects(widgets):
    """One tall frame per Q-Link column, fitted round that column's controls with the same gap on every side."""
    cols = sorted({wd["col"] for wd in widgets})
    out = []
    for c in cols:
        boxes = [widget_box(wd) for wd in widgets if wd["col"] == c]
        l, t = min(b[0] for b in boxes), min(b[1] for b in boxes)
        r, b_ = max(b[0] + b[2] for b in boxes), max(b[1] + b[3] for b in boxes)
        out.append("%d %d %d %d" % (l - GAP, t - GAP, r - l + 2 * GAP, b_ - t + 2 * GAP))
    return out


def check_touch(name, widgets):
    """Overlapping touch areas bury controls (a later child takes every touch in its bounds): refuse to build."""
    boxes = [(wd["param"] + (" %d" % wd["idx"] if "idx" in wd else ""), widget_box(wd)) for wd in widgets]
    for i in range(len(boxes)):
        for j in range(i + 1, len(boxes)):
            (na, a), (nb, b) = boxes[i], boxes[j]
            if min(a[0] + a[2], b[0] + b[2]) - max(a[0], b[0]) > 0 and min(a[1] + a[3], b[1] + b[3]) - max(a[1], b[1]) > 0:
                sys.exit("make_skin: on %s, the touch areas of %s and %s overlap" % (name, na, nb))


# ------------------------------------------------------------------------------------------------------------------
# Backgrounds
# ------------------------------------------------------------------------------------------------------------------
def print_knob(im, wd, name):
    """What is printed round a knob cell: the scale, the name, the value window."""
    d = ImageDraw.Draw(im, "RGBA")
    scale_ticks(d, wd["cx"], wd["cy"], KNOB // 2 + 3, KNOB // 2 + 8, centre=wd["param"] in ("Pitch",))
    engraved(im, (wd["cx"], wd["cy"] + KNOB // 2 + PDY // 2 + 1), name.upper(), mont(14, "Bold"), track=1.4)
    value_slot(im, wd["cx"], wd["cy"] + KNOB // 2 + PDY)


NAMES = {"Tape": "Tape", "Bend Range": "Bend Range"}


def heading(im, x, text, y=HEAD_Y):
    engraved(im, (x, y), text, mont(15, "Bold"), track=4.0)


def draw_panel_tab():
    im = Image.new("RGBA", (W, HT), (0, 0, 0, 255))
    console(im)
    wg = panel_widgets()
    d = ImageDraw.Draw(im, "RGBA")
    for x, t in ((C1X, "SOUND"), (KCOLS[0], "PLAY"), (KCOLS[1], "TAPE"), (KCOLS[2], "KEYS")):
        heading(im, x, t)
    # the STATION selector: detent lines from the knob to each engraved position, the name under the knob
    for ang in SEL_ANG:
        a = math.radians(ang - 90)
        d.line([(C1X + math.cos(a) * (SEL / 2 + 4), SEL_CY + math.sin(a) * (SEL / 2 + 4)),
                (C1X + math.cos(a) * (SEL_R - 16), SEL_CY + math.sin(a) * (SEL_R - 16))], fill=rgba(INK_SOFT), width=2)
    d.arc([C1X - SEL / 2 - 8, SEL_CY - SEL / 2 - 8, C1X + SEL / 2 + 8, SEL_CY + SEL / 2 + 8], -190, 10, fill=rgba(INK_FAINT), width=1)
    engraved(im, (C1X, SEL_CY + SEL // 2 + 22), "STATION", mont(14, "Bold"), track=2.0)
    engraved(im, (C1X, SEL_CY + SEL // 2 + 40), "where the heads sit on the frame", font(FONT_MED, 15), track=0.4, col=INK_SOFT)
    for param, ty in zip(("TRACK A", "TRACK B", "TRACK C"), TRACK_Y):
        engraved(im, (C1X - C1W // 2, ty + 9), param, mont(14, "Bold"), track=1.6, anchor="lm")
        d = ImageDraw.Draw(im, "RGBA")
        lx = C1X - C1W // 2 + text_width(param, mont(14, "Bold"), 1.6) + 10
        d.line([(lx, ty + 10), (C1X + C1W // 2, ty + 10)], fill=rgba(INK_FAINT), width=1)
    for wd in wg:
        if wd["kind"] == "knob":
            print_knob(im, wd, NAMES.get(wd["param"], wd["param"]))
    # KEYS: name and a line of plain words over its push-tabs
    kx, ky = KCOLS[2], CTRL_BOT - 44
    engraved(im, (kx, ky - 50), "KEYS", mont(14, "Bold"), track=1.4)
    engraved(im, (kx, ky - 31), "keys outside G to F:", font(FONT_MED, 15), track=0.3, col=INK_SOFT)
    engraved(im, (kx, ky - 14), "fold, varispeed or silent", font(FONT_MED, 15), track=0.3, col=INK_SOFT)
    nameplate(im)
    return im


def nameplate(im):
    """The right of the first page: the wordmark, the tape window, the crate mark."""
    cx = (ART_X0 + ART_X1) / 2
    wordmark(im, cx, 82, xh=50)
    engraved(im, (cx, 116), "TAPE-REPLAY KEYBOARD", mont(13, "SemiBold"), track=3.2, col=INK_SOFT)
    tape_window(im, int(ART_X0 + 12), 140, int(ART_X1 - ART_X0 - 24), 286)
    engraved(im, (cx, 450), "35 KEYS  ·  3 TRACKS  ·  8 SECONDS A STRIP", mont(12, "SemiBold"), track=1.6, col=INK_SOFT)
    d = ImageDraw.Draw(im, "RGBA")
    d.line([(ART_X0 + 40, 470), (ART_X1 - 40, 470)], fill=rgba(INK_FAINT), width=1)
    crate_mark(d, cx, 504, 0.95, INK, IVORY_BOT)
    engraved(im, (cx, 534), "GREASYCRATEZ", font(FONT_SEMI, 15), track=2.2, col=INK)


def tape_path(im, x0, y0, w):
    """One key's tape path, drawn like a service diagram: the strip from its storage bin, under the head block, past
    the capstan and pinch roller to the return spring; the pressure pad and the key under the head. Each part is
    captioned with the controls that act on it."""
    k = SS
    h = 300
    big = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    ink = rgba(INK)
    soft = rgba(INK_SOFT)
    lw = int(1.6 * k)

    def P_(x, y):
        return (x * k, y * k)

    ty = 132                                                   # the tape's run
    # the storage bin (left) and the strip folded in it
    d.rounded_rectangle([P_(14, 86), P_(110, 206)], radius=8 * k, outline=ink, width=lw)
    for j in range(5):
        d.arc([P_(26, 102 + j * 18), P_(98, 120 + j * 18)], 180, 360, fill=rgba(OXIDE), width=int(2 * k))
    # the head block, above the tape
    hx = 290
    d.rounded_rectangle([P_(hx - 48, ty - 60), P_(hx + 48, ty - 6)], radius=6 * k, fill=(204, 206, 210, 255), outline=ink, width=lw)
    d.rectangle([P_(hx - 44, ty - 56), P_(hx + 44, ty - 50)], fill=(240, 242, 246, 255))
    for j, t in enumerate("ABC"):
        gx = hx - 26 + j * 26
        d.line([P_(gx, ty - 24), P_(gx, ty - 6)], fill=ink, width=int(1.2 * k))
        tracked(d, P_(gx, ty - 36), t, mont(12 * k, "Bold"), ink, track=0)
    # the pressure pad under the tape, pushed up by the key
    d.rounded_rectangle([P_(hx - 30, ty + 6), P_(hx + 30, ty + 16)], radius=3 * k, fill=rgba(INK_FAINT), outline=ink, width=lw)
    d.line([P_(hx, ty + 16), P_(hx, ty + 44)], fill=ink, width=lw)
    d.rounded_rectangle([P_(hx - 96, ty + 44), P_(hx + 96, ty + 60)], radius=4 * k, fill=(250, 246, 234, 255), outline=ink, width=lw)
    d.ellipse([P_(hx + 100, ty + 46), P_(hx + 112, ty + 58)], outline=ink, width=lw)         # the key's pivot
    # the capstan (above the tape) and the pinch roller (below), the motor that turns the capstan
    cx_ = 500
    d.ellipse([P_(cx_ - 11, ty - 22), P_(cx_ + 11, ty)], fill=(204, 206, 210, 255), outline=ink, width=lw)
    d.ellipse([P_(cx_ - 19, ty + 2), P_(cx_ + 19, ty + 40)], fill=rgba(BAKE), outline=ink, width=lw)
    d.ellipse([P_(cx_ - 4, ty + 17), P_(cx_ + 4, ty + 25)], fill=(204, 206, 210, 255))
    d.line([P_(cx_, ty - 11), P_(cx_, ty - 44)], fill=ink, width=lw)
    d.rounded_rectangle([P_(cx_ - 32, ty - 84), P_(cx_ + 32, ty - 44)], radius=6 * k, outline=ink, width=lw)
    tracked(d, P_(cx_, ty - 64), "MOTOR", mont(11 * k, "Bold"), ink, track=k)
    # the return spring (right), pulling the strip home
    sx0, sx1 = 600, 700
    zz = [P_(sx0 + (sx1 - sx0) * j / 16, ty + (0 if j in (0, 16) else (8 if j % 2 else -8))) for j in range(17)]
    d.line(zz, fill=ink, width=lw)
    d.rectangle([P_(sx1, ty - 20), P_(sx1 + 8, ty + 20)], fill=ink)
    # the tape itself
    d.line([P_(104, 100), P_(150, ty), P_(sx0, ty)], fill=rgba(OXIDE), width=int(4 * k), joint="curve")
    d.line([P_(150, ty - 2), P_(sx0, ty - 2)], fill=(170, 110, 70, 255), width=int(1 * k))
    # the strip's length, under everything
    dy = 252
    d.line([P_(150, dy), P_(600, dy)], fill=soft, width=int(1.2 * k))
    for x_ in (150, 600):
        d.line([P_(x_, dy - 8), P_(x_, dy + 8)], fill=soft, width=int(1.2 * k))
    im.alpha_composite(downsample(big, w, h), (x0, y0))

    def cap(x, y, title, sub, anchor="mm"):
        engraved(im, (x0 + x, y0 + y), title, mont(13, "Bold"), track=1.4, anchor=anchor)
        engraved(im, (x0 + x, y0 + y + 18), sub, font(FONT_MED, 15), track=0.3, anchor=anchor, col=INK_SOFT)
    cap(62, 226, "STRIP BIN", "the strip lies here")
    cap(hx, 24, "HEAD BLOCK", "BLEED: the next track leaks in")
    cap(hx, ty + 80, "KEY + PRESSURE PAD", "MECH: the clack and the thump")
    cap(cx_ + 44, ty - 72, "CAPSTAN", "DRIFT, SAG, BEND RANGE", anchor="lm")
    cap(650, ty + 46, "RETURN SPRING", "winds the strip home")
    engraved(im, (x0 + 375, y0 + dy + 18), "TAPE: 2 to 16 seconds on every strip (stock: 8)", font(FONT_MED, 15), track=0.3,
             col=INK_SOFT)


def draw_tape_tab():
    im = Image.new("RGBA", (W, HT), (0, 0, 0, 255))
    console(im)
    heading(im, TCOLS[0], "MACHINE")
    heading(im, TCOLS[1], "STRIP")
    for wd in tape_widgets():
        print_knob(im, wd, NAMES.get(wd["param"], wd["param"]))
    x0 = TAPE_ART_X0
    heading(im, (x0 + W - CHEEK - 14) / 2, "THE TAPE PATH")
    tape_path(im, x0 + 14, 44, W - CHEEK - 20 - x0 - 14)
    # the card of plain words
    d = ImageDraw.Draw(im, "RGBA")
    cy0 = 372
    d.line([(x0 + 20, cy0 - 14), (W - CHEEK - 20, cy0 - 14)], fill=rgba(INK_FAINT), width=1)
    rows = [("DRIFT", "the motor's speed wanders over seconds"), ("SAG", "the motor drags under big chords: notes go flat"),
            ("BLEED", "the neighbouring track leaks in at the head"), ("MECH", "key clack and pressure-pad thump"),
            ("TAPE", "seconds of tape on every strip"), ("BEND RANGE", "how far the pitch wheel moves the motor"),
            ("WIDTH", "strips spread across the stereo field (stock: mono)")]
    fb, fm = mont(13, "Bold"), font(FONT_MED, 17)
    for i, (t, s) in enumerate(rows):
        col_x = x0 + 26 if i < 4 else x0 + 446
        yy = cy0 + 8 + (i % 4) * 44
        engraved(im, (col_x, yy), t, fb, track=1.4, anchor="lm")
        engraved(im, (col_x, yy + 19), s, fm, track=0.2, anchor="lm", col=INK_SOFT)
    return im


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
FONT_NAME = "Titillium Web"


def label(kind, colour, height, just="horizontallyCentred verticallyCentred", style="SemiBold", handle="Data"):
    return Obj([("version", 1),
                ("textStyle", obj(("version", 1),
                                  ("font", obj(("version", 1), ("name", FONT_NAME), ("style", style), ("height", float(height)))),
                                  ("colour", colour), ("justification", just), ("case", "Original"))),
                ("type", kind), ("handleName", handle)])


def focus_child(w, h, accent=ACCENT):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "18ffffff"), ("outlineColour", argb(accent)),
                                       ("backgroundInset", 2.0), ("outlineThickness", 1.0)),
                 "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed")


def acts(overlay="knob overlay"):
    return [action("Mouse Down", "Q-Link", "Data", ""), action("Double Click", "Show Overlay", "Data", overlay),
            action("Enter Pressed", "Show Overlay", "Data", overlay)]


KNOB_CELL = "knob_cell"
SEL_CELL = "station_cell"


def knob_cell_def():
    """Knob + value readout. The cell is the knob plus the value window below it (the name is in the background)."""
    w, h = CELL_W, KNOB + PDY + VAL_H
    kx = (w - KNOB) // 2
    children = [focus_child(w, h),
                entry("knob", "Knob", knob_filmstrip_data("knob.png", 127), "%d 0 %d %d" % (kx, KNOB, KNOB), "No", "Show", "Always"),
                entry("value", "Label", label("Value", argb(CREAM), 17.0),
                      "%d %d %d %d" % ((w - PILL_W) // 2, KNOB + PDY, PILL_W, VAL_H), "No", "Show", "Always")]
    return component_definition(acts(), children, "00000000")


def sel_cell_def():
    """The STATION knob alone: its value is shown by the lit engraving round it."""
    children = [focus_child(SEL, SEL),
                entry("knob", "Knob", knob_filmstrip_data("station.png", 127), "0 0 %d %d" % (SEL, SEL), "No", "Show", "Always")]
    return component_definition(acts(), children, "00000000")


def children_for(widgets):
    ch = []
    for wd in widgets:
        p = wd["param"]
        remap = [("Data", H(p))]
        x, y, w, h = widget_box(wd)
        if wd["kind"] == "knob":
            ch.append(entry(p, KNOB_CELL, obj(("version", 1), ("handleName", "Data")), "%d %d %d %d" % (x, y, w, h),
                            "Yes", "Hide", "Always", remap=remap))
        elif wd["kind"] == "sel":
            ch.append(entry(p, SEL_CELL, obj(("version", 1), ("handleName", "Data")), "%d %d %d %d" % (x, y, w, h),
                            "Yes", "Hide", "Always", remap=remap))
        elif wd["kind"] == "btn":
            ch.append(entry("%s %d" % (p, wd["idx"]), "Button",
                            button_data(wd["img"] + "_on.png", wd["img"] + "_off.png", wd["idx"], wd["n"]),
                            "%d %d %d %d" % (x, y, w, h), "No", "Hide", "Always", remap=remap))
    return ch


def build_tui():
    bgc = "ff1a120c"
    defs = [(KNOB_CELL, knob_cell_def()), (SEL_CELL, sel_cell_def())]
    tabs = [obj(("version", 1), ("tabName", "PANEL"), ("fnKeyIndex", 0), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], children_for(panel_widgets()), bgc, bg_image="bg_panel.png")),
                ("qlinkBoundsData", qrects(panel_widgets()))),
            obj(("version", 1), ("tabName", "TAPE"), ("fnKeyIndex", 1), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], children_for(tape_widgets()), bgc, bg_image="bg_tape.png")),
                ("qlinkBoundsData", qrects(tape_widgets())))]
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 2), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], bchildren, bgc, bg_image="bg_bent.png")),
                    ("qlinkBoundsData", brects)))
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), bgc)))
    replacements = [obj(("key", H(n)), ("value", list(ch))) for n, ch in CHOICES.items()]
    for n in BOOLS:
        if n not in CHOICES:
            replacements.append(obj(("key", H(n)), ("value", ["Off", "On"])))
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    return obj(("pageData", page))


# Q-Link columns (one bank per column, Bank Direction "Column": each column read top to bottom)
PANEL_QCOLS = [["Station", "Track A", "Track B", "Track C"], ["Tone", "Pitch", "Volume", "Velocity"],
               ["Wow", "Flutter", "Wear", "Hiss"], ["Start", "Return", "Release", "Keys"]]
TAPE_QCOLS = [["Drift", "Sag", "Bleed", "Mech"], ["Tape", "Bend Range", "Width"]]
PROGRAM_QCOLS = [["Volume", "Tone", "Pitch", "Station"], ["Wow", "Flutter", "Drift", "Sag"],
                 ["Wear", "Hiss", "Start", "Return"], ["Release", "Mech", "Bleed", "Width"]]


def qmap_cols(cols):
    """Column c of the 4 x 4 grid, read top to bottom (Q-Links 13, 9, 5, 1 for the first)."""
    m = {}
    for c, params in enumerate(cols):
        for r, p in enumerate(params):
            m[13 + c - 4 * r] = P[p]
    return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))


def build_qlinks():
    entries = [obj(("Tab", 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap_cols(PANEL_QCOLS))),
               obj(("Tab", 2), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap_cols(TAPE_QCOLS))),
               obj(("Tab", 3), ("SubTab", 1), ("Bank Direction", "Column"),
                   ("Q-Links", qmap_cols(bent_spec.qlink_columns(bent_spec.SPEC))))]
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))),
               ("Program Mode Q-Links", qmap_cols(PROGRAM_QCOLS)))


def check_layout():
    """The pages' control columns must match the Q-Link banks, top to bottom."""
    for name, widgets, cols in (("PANEL", panel_widgets(), PANEL_QCOLS), ("TAPE", tape_widgets(), TAPE_QCOLS)):
        for c, params in enumerate(cols):
            seen = []
            for wd in sorted((w for w in widgets if w["col"] == c), key=lambda w: widget_box(w)[1]):
                if wd["param"] not in seen:
                    seen.append(wd["param"])
            if seen != params:
                sys.exit("make_skin: %s column %d reads %s top to bottom, its Q-Links %s" % (name, c + 1, seen, params))
        check_touch(name, widgets)


# ------------------------------------------------------------------------------------------------------------------
# Previews
# ------------------------------------------------------------------------------------------------------------------
def choice_index(p):
    n = len(CHOICES[p])
    return int(round(PDEF[p][0] * (n - 1)))


def render_preview(bg, widgets, assets, qr=()):
    im = bg.copy()
    d = ImageDraw.Draw(im, "RGBA")
    vf = font(FONT_SEMI, 16)
    for wd in widgets:
        p, k = wd["param"], wd["kind"]
        x, y, w, h = widget_box(wd)
        if k == "knob":
            s = wd["size"]
            fi = int(round(PDEF[p][0] * 126))
            im.alpha_composite(frame(assets[wd["strip"]], fi, 127), (wd["cx"] - s // 2, wd["cy"] - s // 2))
            tracked(d, (wd["cx"], wd["cy"] + s // 2 + PDY + VAL_H / 2), PDEF[p][1], vf, rgba(CREAM), track=0.4)
        elif k == "sel":
            s = wd["size"]
            fi = int(round(PDEF[p][0] * 126))
            im.alpha_composite(frame(assets[wd["strip"]], fi, 127), (wd["cx"] - s // 2, wd["cy"] - s // 2))
        elif k == "btn":
            on = choice_index(p) == wd["idx"]
            im.alpha_composite(assets[wd["img"] + ("_on.png" if on else "_off.png")], (x, y))
    for r in qr:
        x, y, w, h = map(int, r.split())
        d.rounded_rectangle([x, y, x + w, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


# ------------------------------------------------------------------------------------------------------------------
def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        for i, (a, b) in enumerate(zip(names, PARAMS)):
            if a != b:
                sys.exit('make_skin: parameter %d is "%s", the skin expects "%s"' % (i, a, b))
        sys.exit("make_skin: the plugin has %d parameters, the skin expects %d" % (len(names), len(PARAMS)))
    for p in params:
        PDEF[p["name"]] = (float(p["default"]), str(p.get("display", "")))
        if p["name"] in MENU_PARAMS:
            if not p.get("choices"):
                sys.exit('make_skin: "%s" should list its choices in params.json' % p["name"])
            CHOICES[p["name"]] = list(p["choices"])
    for n, want in (("Station", STATION_TEXT), ("Track A", TRACK_NAMES), ("Track B", TRACK_NAMES), ("Track C", TRACK_NAMES),
                    ("Keys", KEYS_TEXT), ("Motor", ["AC", "DC", "Crank"])):
        if CHOICES[n] != want:
            sys.exit('make_skin: "%s" lists %s, the skin draws %s' % (n, CHOICES[n], want))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--marker-font", default="sedgwick", help="sedgwick (ships) or a path to a font for mock-ups only")
    a = ap.parse_args()
    if a.marker_font != "sedgwick":
        bent_board.set_marker_font("slopdogz", a.marker_font)
    check_params(a.params)
    check_layout()
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    save("knob.png", knob_strip(KNOB))
    save("station.png", selector_strip(SEL))
    for k, t in enumerate(STATION_TEXT):
        save("station_%d_on.png" % k, legend_button(t, True))
        save("station_%d_off.png" % k, legend_button(t, False))
    tw = (C1W - 3 * 4) // 4
    for t in TRACK_NAMES:
        save("track_%s_on.png" % t.lower(), push_tab(t, True, tw, TAB_H))
        save("track_%s_off.png" % t.lower(), push_tab(t, False, tw, TAB_H))
    kw = (KEYS_W - 2 * 4) // 3
    for t in KEYS_TEXT:
        save("keys_%s_on.png" % t.lower(), push_tab(t, True, kw, 44, 15))
        save("keys_%s_off.png" % t.lower(), push_tab(t, False, kw, 44, 15))

    bg_panel = draw_panel_tab()
    bg_panel.convert("RGB").save(os.path.join(a.out, "bg_panel.png"), optimize=True)
    bg_tape = draw_tape_tab()
    bg_tape.convert("RGB").save(os.path.join(a.out, "bg_tape.png"), optimize=True)

    # BENT page: the circuit-bent board (tools/bent_board.py + tools/bent_spec.py)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_tui()) + "\n")
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_qlinks()) + "\n")

    big = [n for n in os.listdir(a.out) if n.endswith(".png") and n.startswith(("knob", "station.png"))]
    for n in big:
        im = Image.open(os.path.join(a.out, n))
        if im.width > 90:
            sys.exit("make_skin: %s is %d px wide (90 at most)" % (n, im.width))

    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        for name, bg, wg in (("PANEL", bg_panel, panel_widgets()), ("TAPE", bg_tape, tape_widgets())):
            render_preview(bg, wg, assets, qrects(wg)).convert("RGB").save(os.path.join(a.preview, "Spoolz - %s.png" % name))
            render_preview(bg, wg, assets).convert("RGB").save(os.path.join(a.preview, "Spoolz - %s (clean).png" % name))
        bent = bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO)
        bent.convert("RGB").save(os.path.join(a.preview, "Spoolz - BENT (clean).png"))
        dd = ImageDraw.Draw(bent, "RGBA")
        for r in bent_board.qlink_rects():
            x, y, w, h = map(int, r.split())
            dd.rounded_rectangle([x, y, x + w, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
        bent.convert("RGB").save(os.path.join(a.preview, "Spoolz - BENT.png"))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
