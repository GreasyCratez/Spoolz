"""bent_spec.py - Spoolz's BENT page: the tape-replay console's electronics after a circuit bender got to it (drawn by
tools/bent_board.py, the family's shared board; this file only says what is on Spoolz's board).

The board is the console's transport and playback chassis: an AC capstan motor with its run capacitor, the speed pot
that trims the motor, the return springs that wind every strip home, the tape-tension trimmer, the splice block, the
three-track head block with its azimuth screw, the playback preamp behind it, the mains transformer and its fuse.
The bends:
  CAPSTAN  a speed pot wired across the capstan motor    -> the motor hunts and drags under chords
  SPRING   the return springs tired out                  -> strips stop short, so notes start part-way in
  STRETCH  the tension trimmer backed right off          -> stretched tape: every strip sags flat towards its end
  SPLICE   a jumper across the splice block              -> bad splices: the tape skips back and stutters
  AZIMUTH  the head's azimuth screw knocked              -> comb filtering, a dull top, more crosstalk
  MAGNET   a magnet glued by the head                    -> each play erases its strip a little more
  MOTOR    three taped jumpers on the motor feed         -> AC (stock), DC (ripple and drift), Crank (a hand on the flywheel)
  BEND     the toggle that switches all of it in (down = the stock console)
Oxide-brown solder mask (the colour of tape), a tape reel in the copper, REV GC-85.

Q-Links in COLUMNS (the house direction): left column (bank 1) Capstan, Spring, Stretch, Splice; right column (bank 2)
Azimuth, Magnet, Motor, BEND. The two-column layout, the oxide mask and the reel are registered here at import, so
bent_board.py stays identical to the master.
"""

import math

import bent_board as bb

# ---- Spoolz's own mask and mascot (added to the shared board's tables at import) ---------------------------------
bb.MASKS.setdefault("oxide", dict(sub=(38, 17, 9), pour=(112, 50, 28), hi=(130, 62, 36), hi2=(158, 84, 52),
                                  hatch=(150, 74, 44), panel=(26, 12, 7), line=(244, 226, 212),
                                  dim=(232, 206, 188), edge=(28, 11, 5), bevel=(146, 72, 42)))

_mascot_mask = bb.mascot_mask


def _spool_mask(kind, x, y, s=1.0):
    """A tape reel lying in the copper: the flange with its three windows, the tape pack seen through them, the hub
    with its three drive notches, and the tape's tail leaving the pack in gold."""
    if kind != "spool":
        return _mascot_mask(kind, x, y, s)
    from PIL import Image, ImageDraw
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    extras, dots = [], []
    cx, cy, R = 100.0, 100.0, 96.0

    def T(px, py):
        return (x + px * s, y + py * s)

    def ell(ex, ey, rx, ry, fill=255):
        a = T(ex, ey)
        bb._ell(d, a[0], a[1], rx * s, ry * s, fill)

    def poly(points, fill=255):
        d.polygon(bb.pts([T(*q) for q in points]), fill=fill)

    ell(cx, cy, R, R)                                       # the flange
    ell(cx, cy, R - 7, R - 7, 0)                            # its rolled rim (a ring cut, then the face filled back)
    ell(cx, cy, R - 11, R - 11)
    for k in range(3):                                      # three windows
        a0 = math.radians(-90 + k * 120 - 34)
        a1 = math.radians(-90 + k * 120 + 34)
        win = []
        for i in range(13):
            a = a0 + (a1 - a0) * i / 12
            win.append((cx + math.cos(a) * 78, cy + math.sin(a) * 78))
        for i in range(13):
            a = a1 - (a1 - a0) * i / 12
            win.append((cx + math.cos(a) * 34, cy + math.sin(a) * 34))
        poly(win, 0)
    ell(cx, cy, 58, 58, 0)                                  # the tape pack, a ring seen through the windows
    ell(cx, cy, 55, 55)
    ell(cx, cy, 25, 25, 0)                                  # the hub
    ell(cx, cy, 20, 20)
    ell(cx, cy, 8, 8, 0)
    for k in range(3):                                      # drive notches
        a = math.radians(-90 + 60 + k * 120)
        ell(cx + math.cos(a) * 20, cy + math.sin(a) * 20, 5, 5, 0)
    # the tape's tail, leaving the pack at the bottom and running off to the right (gold)
    extras.append(([T(cx, cy + 56), T(cx + 120, cy + 56), T(cx + 170, cy + 40)], 2.4))
    extras.append(([T(cx, cy + 60), T(cx + 118, cy + 60), T(cx + 170, cy + 46)], 1.2))
    for k in range(3):
        a = math.radians(-90 + k * 120)
        dots.append((T(cx + math.cos(a) * 88, cy + math.sin(a) * 88)[0], T(cx + math.cos(a) * 88, cy + math.sin(a) * 88)[1],
                     2.6 * s))
    return m, extras, dots


bb.mascot_mask = _spool_mask

# ---- the two-column layout (registered into the shared board at import) ------------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    """The two Q-Link banks as columns, top to bottom (parameter names)."""
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD = bb.SLOT_W + 14
RPAD = -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts ----------------------------------------------------------------------------------------------------
MOTOR = (448, 122)       # M1 the capstan motor
RUNC = (590, 64)         # C1 its run capacitor
SPEED = (600, 156)       # VR1 the speed pot (CAPSTAN)
SPRING = (436, 300)      # the return springs (SPRING)
TENS = (592, 300)        # VR2 the tape-tension trimmer (STRETCH)
SPLICE = (520, 470)      # the splice block (SPLICE)
PRE = (770, 92)          # U1 the playback preamp
HEAD = (782, 232)        # the head block, three tracks
AZ = (858, 232)          # its azimuth screw (AZIMUTH)
MAG = (886, 300)         # the magnet glued by the head (MAGNET)
XFMR = (850, 410)        # T1 the mains transformer
FUSE = (430, 404)        # F1 the fuse


def _spring_part(d, x, y, n=7, length=86, r=11):
    """A return spring lying along the board: steel coils between two hooks, soldered down at both ends."""
    x0, x1 = x - length / 2, x + length / 2
    bb.leads(d, (x0 - 16, y), (x0, y), 2.0)
    bb.leads(d, (x1, y), (x1 + 16, y), 2.0)
    bb.solder_joint(d, x0 - 16, y, 4.5)
    bb.solder_joint(d, x1 + 16, y, 4.5)
    for k in range(n):
        cx = x0 + (k + 0.5) * length / n
        d.ellipse([bb.P(cx - length / n * 0.62), bb.P(y - r), bb.P(cx + length / n * 0.62), bb.P(y + r)],
                  outline=(120, 122, 128), width=bb.PW(3.2))
        d.arc([bb.P(cx - length / n * 0.62), bb.P(y - r), bb.P(cx + length / n * 0.62), bb.P(y + r)], 190, 300,
              fill=(232, 234, 238), width=bb.PW(1.6))


def _transformer(d, x, y, w=118, h=86):
    """The mains transformer from above: a stack of laminations, the copper winding in the window, four lugs."""
    x0, y0, x1, y1 = x - w / 2, y - h / 2, x + w / 2, y + h / 2
    for lx in (x0 + 12, x1 - 12):
        for ly in (y0 - 10, y1 + 10):
            bb.solder_joint(d, lx, ly, 5)
    d.rectangle([bb.P(x0), bb.P(y0), bb.P(x1), bb.P(y1)], fill=(84, 86, 92), outline=(40, 42, 46), width=bb.PW(1.4))
    for k in range(1, 12):                                       # the laminations' edges
        yy = y0 + h * k / 12
        d.line(bb.pts([(x0 + 2, yy), (x1 - 2, yy)]), fill=(110, 112, 118), width=bb.PW(1))
    d.rounded_rectangle([bb.P(x - w * 0.26), bb.P(y0 - 6), bb.P(x + w * 0.26), bb.P(y1 + 6)], radius=bb.P(10),
                        fill=(178, 98, 44), outline=(104, 52, 20), width=bb.PW(1.2))      # the winding
    for k in range(9):
        yy = y0 - 2 + (h + 4) * k / 8
        d.line(bb.pts([(x - w * 0.25, yy), (x + w * 0.25, yy)]), fill=(206, 130, 66), width=bb.PW(1))
    d.rounded_rectangle([bb.P(x - w * 0.18), bb.P(y - 12), bb.P(x + w * 0.18), bb.P(y + 12)], radius=bb.P(3),
                        fill=(236, 226, 200), outline=(120, 100, 70), width=bb.PW(1))
    d.text((bb.P(x), bb.P(y)), "120V", font=bb.sys_font("consolab.ttf", 12), fill=(60, 40, 24), anchor="mm")


def _fuse(d, x, y, length=58):
    """A glass cartridge fuse: two nickel caps, a glass body, the thin wire inside."""
    bb.leads(d, (x - length / 2 - 16, y), (x + length / 2 + 16, y), 2.2)
    bb.solder_joint(d, x - length / 2 - 16, y, 4.5)
    bb.solder_joint(d, x + length / 2 + 16, y, 4.5)
    d.rounded_rectangle([bb.P(x - length / 2 + 8), bb.P(y - 8), bb.P(x + length / 2 - 8), bb.P(y + 8)], radius=bb.P(4),
                        fill=(196, 214, 214), outline=(120, 140, 142), width=bb.PW(1))
    d.line(bb.pts([(x - length / 2 + 8, y + 1), (x + length / 2 - 8, y - 1)]), fill=(90, 90, 94), width=bb.PW(1))
    d.line(bb.pts([(x - length / 2 + 12, y - 5), (x + length / 2 - 12, y - 5)]), fill=(240, 250, 250), width=bb.PW(1.4))
    for cx in (x - length / 2 + 4, x + length / 2 - 4):
        d.rounded_rectangle([bb.P(cx - 7), bb.P(y - 10), bb.P(cx + 7), bb.P(y + 10)], radius=bb.P(3),
                            fill=(190, 192, 198), outline=(96, 98, 104), width=bb.PW(1))
        d.line(bb.pts([(cx - 5, y - 7), (cx + 5, y - 7)]), fill=(240, 242, 246), width=bb.PW(1.2))


def _splice_block(d, x, y, w=74, h=26):
    """The splicing block: an aluminium bar with the tape channel and the 45-degree cut slot."""
    d.rounded_rectangle([bb.P(x - w / 2), bb.P(y - h / 2), bb.P(x + w / 2), bb.P(y + h / 2)], radius=bb.P(4),
                        fill=(180, 184, 190), outline=(90, 94, 100), width=bb.PW(1.2))
    d.rectangle([bb.P(x - w / 2 + 3), bb.P(y - 4), bb.P(x + w / 2 - 3), bb.P(y + 4)], fill=(120, 124, 132))
    d.line(bb.pts([(x - 9, y + h / 2 - 2), (x + 9, y - h / 2 + 2)]), fill=(40, 42, 48), width=bb.PW(1.6))
    d.line(bb.pts([(x - w / 2 + 6, y - h / 2 + 3), (x + w / 2 - 6, y - h / 2 + 3)]), fill=(236, 238, 242), width=bb.PW(1.2))


def _magnet(d, x, y, s=1.0):
    """A small horseshoe magnet lying by the head: red body, bright pole pieces."""
    r_out, r_in = 20 * s, 9 * s
    d.pieslice([bb.P(x - r_out), bb.P(y - r_out), bb.P(x + r_out), bb.P(y + r_out)], 180, 360, fill=(200, 40, 40))
    d.rectangle([bb.P(x - r_out), bb.P(y), bb.P(x - r_in), bb.P(y + 16 * s)], fill=(200, 40, 40))
    d.rectangle([bb.P(x + r_in), bb.P(y), bb.P(x + r_out), bb.P(y + 16 * s)], fill=(200, 40, 40))
    d.pieslice([bb.P(x - r_in), bb.P(y - r_in), bb.P(x + r_in), bb.P(y + r_in)], 180, 360, fill=(0, 0, 0, 0))
    d.rectangle([bb.P(x - r_in + 0.5), bb.P(y), bb.P(x + r_in - 0.5), bb.P(y + 16 * s)], fill=(0, 0, 0, 0))
    for px in (x - (r_out + r_in) / 2, x + (r_out + r_in) / 2):
        d.rectangle([bb.P(px - (r_out - r_in) / 2), bb.P(y + 16 * s), bb.P(px + (r_out - r_in) / 2), bb.P(y + 24 * s)],
                    fill=(214, 216, 222), outline=(110, 112, 118), width=bb.PW(1))
    d.arc([bb.P(x - r_out + 2), bb.P(y - r_out + 2), bb.P(x + r_out - 2), bb.P(y + r_out - 2)], 200, 260,
          fill=(255, 150, 150), width=bb.PW(2))


def parts(d, lyr):
    _ = lyr
    # the capstan motor and its run capacitor
    bb.motor(d, MOTOR[0], MOTOR[1], 48, "M1 CAPSTAN  AC")
    bb.film_box(d, RUNC[0], RUNC[1], 82, 34, "4uF RUN", (196, 160, 60))
    bb.silk_text(d, (RUNC[0] + 46, RUNC[1] - 8), "C1", 13)
    bb.leads(d, (RUNC[0] - 36, RUNC[1] + 17), (RUNC[0] - 36, RUNC[1] + 30), 2)
    bb.leads(d, (RUNC[0] + 36, RUNC[1] + 17), (RUNC[0] + 36, RUNC[1] + 30), 2)
    bb.pot(d, SPEED[0], SPEED[1], 24, "SPEED")
    bb.silk_text(d, (SPEED[0] - 58, SPEED[1] - 8), "VR1", 13)
    # the transport
    _spring_part(d, SPRING[0], SPRING[1])
    bb.silk_text(d, (SPRING[0] - 52, SPRING[1] - 34), "RETURN SPRINGS", 12)
    bb.trimpot(d, TENS[0], TENS[1], 28, 120)
    bb.silk_text(d, (TENS[0] - 26, TENS[1] + 18), "TENSION", 12)
    bb.silk_text(d, (TENS[0] + 20, TENS[1] - 8), "VR2", 13)
    _splice_block(d, SPLICE[0], SPLICE[1])
    bb.silk_text(d, (SPLICE[0] - 30, SPLICE[1] + 18), "SPLICE", 12)
    # playback: the head block, its azimuth screw, the preamp
    bb.dip(d, PRE[0], PRE[1], 14, 132, 44, ["PREAMP", "PLAYBACK"], print_size=13)
    bb.silk_text(d, (PRE[0] - 90, PRE[1] - 14), "U1", 14)
    bb.tape_head(d, HEAD[0], HEAD[1], 96, 46)
    for k, t in enumerate("ABC"):
        bb.silk_text(d, (HEAD[0] - 30 + k * 30, HEAD[1] + 40), t, 12, anchor="mm")
    bb.silk_text(d, (HEAD[0] - 36, HEAD[1] + 50), "HEAD BLOCK", 12)
    bb.body_contact(d, AZ[0], AZ[1], 10)
    bb.silk_text(d, (AZ[0] - 8, AZ[1] + 16), "AZ", 12)
    # power
    _transformer(d, XFMR[0], XFMR[1])
    bb.silk_text(d, (XFMR[0] - 60, XFMR[1] - 66), "T1 MAINS", 13)
    _fuse(d, FUSE[0], FUSE[1])
    bb.silk_text(d, (FUSE[0] - 20, FUSE[1] + 16), "F1 1A", 12)


def on_tape(d, lyr):
    _ = lyr
    # MOTOR: three taped jumpers on the motor feed (AC, DC, Crank), and the magnet under its own piece of tape
    for x, label, col in ((640, "AC", (196, 120, 40)), (724, "DC", (40, 60, 150)), (808, "CRK", (200, 60, 50))):
        bb.film_box(d, x, 540, 46, 24, label, col)
        bb.leads(d, (x - 12, 552), (x - 16, 564), 2)
        bb.leads(d, (x + 12, 552), (x + 16, 564), 2)
    _magnet(d, MAG[0], MAG[1])


PRODUCT = "Spoolz"
TABS = ["PANEL", "TAPE", "BENT"]
ACTIVE = 2
DEMO = {"Capstan": (0.35, "35 %"), "Spring": (0.2, "20 %"), "Stretch": (0.0, "Off"), "Splice": (0.15, "15 %"),
        "Azimuth": (0.4, "40 %"), "Magnet": (0.0, "Off"), "Motor": (1, ""), "Bend": (1, "")}

SPEC = dict(
    mask="oxide",
    title="SPOOLZ",
    rev="REV GC-85",
    mascot=("spool", 536, 322, 0.85),
    seed=85,
    top=[
        dict(kind="knob", param="Capstan", name="Capstan", pad_dx=LPAD, to=(SPEED[0] - 10, SPEED[1] + 38),
             path=bb.route_hv(lpad(0), (SPEED[0] - 10, SPEED[1] + 38))),
        dict(kind="knob", param="Spring", name="Spring", pad_dx=LPAD, to=(SPRING[0] - 59, SPRING[1]),
             path=bb.route_hv(lpad(1), (SPRING[0] - 59, SPRING[1] + 1))),
        dict(kind="knob", param="Stretch", name="Stretch", pad_dx=LPAD, to=(TENS[0] - 16, TENS[1] + 10),
             path=bb.route_hv(lpad(2), (TENS[0], TENS[1] + 14))),
        dict(kind="knob", param="Splice", name="Splice", pad_dx=LPAD, to=(SPLICE[0] - 37, SPLICE[1]),
             path=bb.route(lpad(3), (SPLICE[0] - 37, SPLICE[1]))),
    ],
    bottom=[
        dict(kind="knob", param="Azimuth", name="Azimuth", pad_dx=RPAD, to=(AZ[0], AZ[1] - 12),
             path=bb.route_hv(rpad(0), (AZ[0], AZ[1] - 12))),
        dict(kind="knob", param="Magnet", name="Magnet", pad_dx=RPAD, to=(MAG[0] + 18, MAG[1] - 4),
             path=bb.route_hv(rpad(1), (MAG[0] + 30, MAG[1] - 4))),
        dict(kind="seg", param="Motor", name="Motor", options=["AC", "DC", "Crank"]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(MOTOR[0] + 46, MOTOR[1] - 18), (RUNC[0] - 36, MOTOR[1] - 18), (RUNC[0] - 36, RUNC[1] + 30)],   # motor -> run cap
        [(RUNC[0] + 36, RUNC[1] + 30), (RUNC[0] + 36, SPEED[1] - 40), (SPEED[0], SPEED[1] - 26)],         # run cap -> speed pot
        [(HEAD[0] - 48, HEAD[1] - 10), (690, HEAD[1] - 10), (690, PRE[1] + 12), (PRE[0] - 76, PRE[1] + 12)],   # head -> preamp
        [(PRE[0] + 76, PRE[1]), (926, PRE[1]), (926, XFMR[1] - 20), (XFMR[0] + 60, XFMR[1] - 20)],         # preamp <- supply
        [(XFMR[0] - 60, XFMR[1] + 30), (FUSE[0] + 46, XFMR[1] + 30), (FUSE[0] + 46, FUSE[1])],             # mains -> fuse
        [(MOTOR[0] - 30, MOTOR[1] + 42), (MOTOR[0] - 30, SPRING[1] - 40), (SPRING[0] + 59, SPRING[1] - 40),
         (SPRING[0] + 59, SPRING[1])],                                                                        # motor -> spring bar
    ],
    parts=parts,
    tape=[(724, 544, 262, 46, 0.8, 85), (MAG[0], MAG[1] + 14, 64, 20, 6.0, 21)],
    on_tape=on_tape,
    wires=[
        ((MOTOR[0] + 22, MOTOR[1] + 42), (520, 196), (560, 200), (SPEED[0] - 10, SPEED[1] + 38), (236, 236, 236)),   # CAPSTAN pot
        ((SPLICE[0] + 37, SPLICE[1]), (660, 470), (690, 300), (HEAD[0] - 30, HEAD[1] + 24), (240, 200, 40)),           # SPLICE jumper
        ((AZ[0] + 4, AZ[1] + 10), (880, 250), (870, 262), (MAG[0] - 8, MAG[1] - 6), (226, 60, 60)),                     # MAGNET by the head
    ],
    leads=[((XFMR[0] - 47, XFMR[1] - 53), (FUSE[0] + 46, FUSE[1]), 180, 0, (30, 30, 34), 40)],   # the fuse jumpered out
    glue=[(TENS[0], TENS[1] + 2, 26, 22)],
    kapton=[(PRE[0] + 10, PRE[1] + 30, 60, 14, -4, 21)],
    sticker=(902, 512, -6),
    notes=[
        (360, 22, "capstan pot: hunts + drags under chords", 17, -1),
        (338, 226, "tired springs: notes start part-way in", 17, 2),
        (344, 340, "stretched tape: strips sag flat", 17, -2),
        (340, 508, "bad splices: skips back, stutters", 17, -2),
        (636, 134, "head off azimuth: comb, dull, more crosstalk", 16, 1),
        (664, 290, "magnetised head: each", 17, -3),
        (668, 312, "play erases a bit more", 17, -3),
        (604, 474, "motor swapped: AC stock,", 17, -2),
        (616, 496, "DC ripples, crank by hand", 17, -2),
        (872, 574, "flip it", 20, -5),
    ],
    arrows=[[(906, 586), (928, 576), (952, 564)]],
    skulls=[(936, 400, 9)],
    stars=[(360, 456), (944, 470)],
    tag=(602, 196),
    legend=(360, 570),
)
