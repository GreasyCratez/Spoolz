"""panel_geom.py - where everything sits on Spoolz's seven pages, in final screen pixels (1280 x 628).

The print painter (panel_paint.py), the Blender bake (render_plates.py) and the skin (make_skin.py) all read this one
file, so the art, the hardware and the touch areas cannot drift apart. It needs only panel.py.

The camera is orthographic and tilted TILT degrees: a rectangle on the panel stays a rectangle on the screen, and things
that stand up shift upwards by height * sin(TILT) * PPU pixels.

The instrument: a white painted cabinet, brushed silver control plates with black engraving, black knobs with spun silver
tops and a black bar for a pointer. CONSOLE has the lid off: thirty-five tapes, the aluminium rail over the heads, the
bare wood of the key tails, and the keys.
"""
import math

import panel

W, H = 1280, 628
PPU = 100.0
TILT = 15.0
ST, CT = math.sin(math.radians(TILT)), math.cos(math.radians(TILT))
PANEL_Z = 0.42
PLATE_Z = 0.03                    # a silver plate lies on the cabinet
CHEEK = 36
KNOB = (0.33, 0.34)
CAP = 0.60
SWEEP = 270.0

HEADER_Y = 32
COL_TOP, COL_BOT = 64, 620
TAB_H = 26
ROW0, PITCH, CELL_H = 98, 129, 124
WIN_H = 42

WHITE = (238, 236, 229)           # cabinet paint
SILVER = (196, 198, 200)          # the plates
INK = (22, 22, 24)
SOFT = (62, 64, 68)
RULE = (150, 150, 146)
WARM = (250, 243, 226)            # live text on dark glass
RED = (214, 34, 26)
AMBER = (240, 176, 80)
JEWEL = (W - 62, HEADER_Y)


def columns_x(page):
    """(x of the first column, column width, gap)."""
    return {"CONSOLE": (470, 250, 8), "LOAD": (656, 286, 8)}.get(page, (44, 292, 8))


def cell_rect(page, c, r):
    x0, w, gap = columns_x(page)
    x = x0 + (w + gap) * c
    return (x + 5, ROW0 + PITCH * r, x + w - 5, ROW0 + PITCH * r + CELL_H)


def parts(cell):
    x0, y0, x1, y1 = cell
    return dict(knob=(x0 + 50, y0 + 66), name=(x0 + 104, y0 + 36), window=(x0 + 100, y0 + 56, x1 - 11, y0 + 56 + WIN_H))


# ---- CONSOLE: the machine with its lid off --------------------------------------------------------------------------
BAY = (56, 74, 450, 408)                      # the opening in the cabinet
KEY_X0, KEY_W = 57.5, 18.62                   # twenty-one white keys
TAPE_TOP, TAPE_BOT = 80, 226                  # the tapes, up to the heads
RAIL_Y = (230, 252)                           # the aluminium rail over them
TAIL_BOT = 296                                # where the wooden tails go under the keys
KEYS_Y = (296, 404)                           # the keys, back to front
BLACK_Y = 362                                 # where the black ones end
BLACK_W = 11.4
LOW = 43                                      # G2


def is_black(note):
    return note % 12 in (1, 3, 6, 8, 10)


def key_x(k):
    """(left, right) of key k (0..34) at the front"""
    whites = sum(not is_black(LOW + q) for q in range(k))
    if is_black(LOW + k):
        lean = {1: -.14, 3: .14, 6: -.18, 8: 0, 10: .18}[(LOW + k) % 12]
        c = KEY_X0 + KEY_W * (whites + lean)
        return c - BLACK_W / 2, c + BLACK_W / 2
    return KEY_X0 + KEY_W * whites, KEY_X0 + KEY_W * (whites + 1)


TAPE_W = KEY_W * 21 / panel.KEYS35            # behind the keys everything is evenly spaced


def tape_x(k):
    return KEY_X0 + TAPE_W * k, KEY_X0 + TAPE_W * (k + 1)


TRACK_FRAME = (44, 416, 462, COL_BOT)
TRACK_ROW, TRACK_H = [446, 504, 562], 50
PICK_X, PREV_X, NAME_X, NEXT_X = (54, 114), (122, 172), (180, 392), (400, 452)


# ---- LOAD: the browser ----------------------------------------------------------------------------------------------
LIST_FRAME = (44, COL_TOP, 642, COL_BOT)
LIST_GLASS = (58, 100, 628, 538)
PATH_Y, LINE_Y, LINE_H, STATUS_Y, HINT_Y = 102, 134, 48, 472, 505
LIST_KEYS = {k: (58 + n * 96, 552, 58 + n * 96 + 90, 608) for n, k in enumerate(("brback", "brup", "brdown", "bropen", "brfolder", "lock"))}

# ---- PRINT: what is on the three tracks --------------------------------------------------------------------------------
INFO_GLASS = (958, 238, 1222, 452)


def glasses(page):
    return {"LOAD": [LIST_GLASS], "PRINT": [INFO_GLASS]}.get(page, [])


def keys(page):
    if page == "CONSOLE":
        out = {}
        for t, y in zip("abc", TRACK_ROW):
            for name, (a, b) in (("pick" + t, PICK_X), (t + "prev", PREV_X), (t + "next", NEXT_X)):
                out[name] = (a, y, b, y + TRACK_H)
        return out
    return dict(LIST_KEYS) if page == "LOAD" else {}


KEY_TEXT = {"picka": "A", "pickb": "B", "pickc": "C", "aprev": "<", "anext": ">", "bprev": "<", "bnext": ">", "cprev": "<", "cnext": ">",
            "brback": "BACK", "brup": "UP", "brdown": "DOWN", "bropen": "LOAD", "brfolder": "FOLDER", "lock": "LOCK"}

PAGES = [t[0] for t in panel.TABS]
SUBTITLE = {
    "CONSOLE": "tape-replay keyboard",
    "LOAD": "your own WAV, or a folder of them, on tape",
    "PRINT": "how your sound is spread over the keys",
    "TUNE": "level, tuning and place of each track",
    "TAPE": "the motor, the tape, the key and the spring",
    "SPACE": "preamp, echo and reverb",
    "BENT": "what the service manual warns about",
}

NOTES = {
    "PRINT": [
        (3, ["Tape Speed: high is short.", "Same Length: all as long.", "Keep Voice: the same, and", "no chipmunks."]),
    ],
    "TUNE": [
        (3, ["THREE TRACKS", "Every strip carries three", "tracks side by side. The", "heads sit on one, or",
             "between two: Station.", "", "Between two you hear", "both, a little duller.", "Blend leans to one side.",
             "", "Tune one a fifth or an", "octave away for organ", "stops and big chords."]),
    ],
    "SPACE": [
        (3, ["SIGNAL PATH", "1  Tape, heads, pads", "2  Drive, then Tone", "3  Bass and Treble", "4  Ensemble, Width",
             "5  Echo, Reverb", "6  Volume", "", "The reverb of the time", "was a room or a spring.", "Size 30, Damp 60 is",
             "close to the spring."]),
    ],
    "BENT": [
        (2, ["TRANSPORT NOTES", "Capstan: the motor drags", "and hunts under chords.", "", "Spring: too tired to pull", "the tape all the way home,",
             "so keys start part way in.", "", "Stretch: the tape sags", "flat towards its end.", "", "Splice: bad joins jump."]),
        (3, ["HEAD NOTES", "Azimuth: the head leans.", "Hollow, dull, leaky.", "", "Magnet: every pass wipes", "a little more, until Bend",
             "goes back to Stock.", "", "Motor: mains, a flat", "battery, or a hand on", "the crank.", "", "Bend: Stock takes all of",
             "it away again."]),
    ],
}

PREFIX = ("A ", "B ", "C ", "Echo ", "Reverb ")
NAMES = {"echo": "ECHO", "rmix": "REVERB", "print": "COLOUR"}


def short(i):
    pid, name = panel.params[i][:2]
    if pid in NAMES:
        return NAMES[pid]
    for pre in PREFIX:
        if name.startswith(pre) and len(name) > len(pre):
            name = name[len(pre):]
            break
    return name.upper()


def columns(page):
    """[(caption, frame, [(parameter, cell)])]"""
    x0, w, gap = columns_x(page)
    out = []
    for c, (caption, ids) in enumerate(panel.pages[page]):
        x = x0 + (w + gap) * c
        out.append((caption, (x, COL_TOP, x + w, COL_BOT), [(i, cell_rect(page, c, r)) for r, i in enumerate(ids)]))
    return out


def cells(page):
    return [q for _, _, col in columns(page) for q in col]


def notes(page):
    """[(frame or None, title, x, y, lines)]"""
    x0, w, gap = columns_x(page)
    n = len(panel.pages[page])
    out = []
    for c, lines in NOTES.get(page, []):
        x = x0 + (w + gap) * c
        if c >= n:
            out.append(((x, COL_TOP, x + w, COL_BOT), lines[0], x + 18, COL_TOP + 58, lines[1:]))
        else:
            out.append((None, None, x + 18, INFO_GLASS[3] + 26, lines))
    return out


def plates(page):
    """the silver plates: one under every column, and those on the left"""
    out = [box for _, box, _ in columns(page)] + [n[0] for n in notes(page) if n[0]]
    return out + {"CONSOLE": [TRACK_FRAME], "LOAD": [LIST_FRAME]}.get(page, [])
