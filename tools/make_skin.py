"""Spoolz's skin: live controls over the Blender plates.

    python tools/make_skin.py build/params.json skins --preview docs/skin-preview
"""
import argparse
import json
import os
import sys
from pathlib import Path
from PIL import Image, ImageDraw

here = Path(__file__).resolve().parent
sdk = Path(os.getenv("MPC_SDK", here.parents[2]))
sys.path.insert(0, str(sdk / "tools"))
from gen_ui import (  # noqa: E402
    Obj, obj, entry, component_definition as comp, action,
    knob_filmstrip_data, overlay_component, knob_overlay_data, dump_json,
)
import art, gc_mark, panel  # noqa: E402  # gc_mark prints the Greasy.wtf logo via panel_paint.py
import panel_geom as G  # noqa: E402
from knob_indent_line import indent_line_strip  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("params", type=Path)
ap.add_argument("out", type=Path)
ap.add_argument("--preview", type=Path, required=True)
args = ap.parse_args()
for path in (args.out, args.preview):
    path.mkdir(parents=True, exist_ok=True)

P = json.loads(args.params.read_text(encoding="utf-8"))["params"]
assert len(P) == len(panel.params) and all(p["name"] == q[1] for p, q in zip(P, panel.params)), \
    "panel.py and build/params.json disagree"

ID = panel.ID
CHASSIS = here / "chassis"
PTR = json.loads((CHASSIS / "pointer.json").read_text(encoding="utf-8"))

WARM = G.WARM
DIM = (186, 180, 168)
FOCUS = (206, 44, 30)
KNOB_BOX = 72
POINTER_FRAMES = 101
VALUE_SIZE = 28

# what the previews show in the places the plugin fills in while it plays
TEXT = {"namea": "Flute", "nameb": "Three Violins", "namec": "Cello", "infoa": "Factory tape", "infob": "Factory tape", "infoc": "Factory tape",
        "status": "Listening to Grandma Piano...", "brpath": "/media/az01-internal/Spoolz Tapes",
        "brl1": "[Choir By Note]", "brl2": "[Vocals]", "brl3": "Bus Station Hum", "brl4": "Grandma Piano", "brl5": "Kettle Boiling",
        "brl6": "Uncle Singing", "brl7": "Wine Glass"}
SHOW = {ID["lampa"]: .5, ID["lampb"]: 0, ID["lampc"]: 0}
for k, at in ((5, .7), (9, .55), (12, .4), (21, .2)):
    SHOW[ID["k01"] + k] = at


def handle(i): return "Parameter %d" % i
def rect(*v): return " ".join(str(int(round(x))) for x in v)
def argb(c): return "ff%02x%02x%02x" % tuple(c[:3])
def norm(i): return SHOW.get(i, P[i]["default"])


assets = {}
defs = {"knob overlay": overlay_component("KnobOverlay", knob_overlay_data(False), "ff1b1b1d")}
tabs, links, touch = [], [], []
ACTS = [
    action("Mouse Down", "Q-Link", "Data", ""),
    action("Double Click", "Show Overlay", "Data", "knob overlay"),
    action("Enter Pressed", "Show Overlay", "Data", "knob overlay"),
]


def asset(name, make):
    if name not in assets:
        assets[name] = make()
    return name


def frame_of(name, frames, v):
    im = assets[name]
    h = im.height // frames
    f = min(frames - 1, max(0, int(round(v * (frames - 1)))))
    return im.crop((0, f * h, im.width, (f + 1) * h))


def shown(i):
    return TEXT.get(panel.params[i][0], P[i]["display"])


def value_label(col, size, just="left"):
    return obj(
        ("version", 1),
        ("textStyle", obj(
            ("version", 1),
            ("font", obj(("version", 1), ("name", "Titillium Web"), ("style", "SemiBold"), ("height", float(size)))),
            ("colour", argb(col)),
            ("justification", just + " verticallyCentred"),
            ("case", "Original"),
        )),
        ("type", "Value"),
        ("handleName", "Data"),
    )


def focus(w, h, col):
    return entry(
        "focus", "Focus",
        obj(("version", 1), ("backgroundColour", "10ffffff"), ("outlineColour", argb(col)),
            ("backgroundInset", 1.0), ("outlineThickness", 2.0)),
        rect(0, 0, w, h), "No", "Show", "WhenFocussed",
    )


def film(file, frames, animated=False):
    pairs = [("version", 2), ("imageType", "FilmStrip"), ("colour", "0"),
             ("image", file), ("numFrames", frames), ("handleName", "Data")]
    if animated:
        pairs.append(("animated", True))
    return Obj(pairs)


def picture(name, file, frames, i, x, y):
    im = assets[file]
    w, h = im.width, im.height // frames
    kids.append(entry(name, "Image", film(file, frames), rect(x, y, w, h), "No", "Show", "Always",
                      remap=[("Data", handle(i))]))
    fg.alpha_composite(frame_of(file, frames, norm(i)), (int(x), int(y)))


def still(name, file, x, y):
    im = assets[file]
    kids.append(entry(name, "Image", obj(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", file)),
                      rect(x, y, im.width, im.height), "No", "Show", "Always"))
    fg.alpha_composite(im, (int(x), int(y)))


def pointer_strip():
    c = KNOB_BOX / 2.0
    return indent_line_strip(
        KNOB_BOX, POINTER_FRAMES, (c, c + PTR["dy"]), (PTR["rx"], 0), (0, -PTR["ry"]),
        sweep=G.SWEEP, rho=(-0.28, 0.98), width=0.20, depth=1.0, paint=(14, 14, 15),
    )


def live_text(x, y, w, h, s, size, col, just="left"):
    at = {"left": (x, "lm"), "horizontallyCentred": (x + w / 2.0, "mm"), "right": (x + w, "rm")}[just]
    ImageDraw.Draw(fg).text((at[0], y + h / 2.0), s, font=art.font(int(round(size * 0.72)), "bold"), fill=col, anchor=at[1])


def label(i, x, y, w, h, size, col=WARM, just="left"):
    kids.append(entry(P[i]["name"], "Label", value_label(col, size, just), rect(x, y, w, h), "No", "Show", "Always", remap=[("Data", handle(i))]))
    live_text(x, y, w, h, shown(i), size, col, just)


def selector_strip():
    """the station switch: a black pointer knob that turns as a whole"""
    return art.strip([art.fade_edges(Image.open(CHASSIS / ("selector_%d.png" % n)).convert("RGBA")) for n in range(len(panel.STATIONS))])


def cell(i, q, col):
    x0, y0, x1, y1 = q
    w, h = x1 - x0, y1 - y0
    p = G.parts(q)
    kx, ky = p["knob"]
    wx0, wy0, wx1, wy1 = p["window"]
    station = panel.params[i][0] == "station"
    file, frames, z = (asset("selector.png", selector_strip), len(panel.STATIONS), 96) if station else (asset("pointer.png", pointer_strip), POINTER_FRAMES, KNOB_BOX)
    text_w = wx1 - wx0 - 12
    size = 25 if panel.params[i][0] in ("tapea", "tapeb", "tapec") else VALUE_SIZE          # long names
    key = "cell %d %s %d" % (w, file, size)
    if key not in defs:
        defs[key] = comp(
            ACTS,
            [
                focus(w, h, FOCUS),
                entry("knob", "Knob", knob_filmstrip_data(file, frames),
                      rect(kx - x0 - z / 2, ky - y0 - z / 2, z, z), "No", "Show", "Always"),
                entry("value", "Label", value_label(col, size), rect(wx0 - x0 + 9, wy0 - y0, text_w, wy1 - wy0), "No", "Show", "Always"),
            ],
            "00000000",
        )
    kids.append(entry(P[i]["name"], key, obj(("version", 1), ("handleName", "Data")),
                      rect(x0, y0, w, h), "Yes", "Hide", "Always", remap=[("Data", handle(i))]))
    touch.append((len(tabs), P[i]["name"], x0, y0, w, h))
    live_text(wx0 + 9, wy0, text_w, wy1 - wy0, shown(i), size, col)
    fg.alpha_composite(frame_of(file, frames, norm(i)), (int(kx - z / 2), int(ky - z / 2)))


def begin(name):
    global bg, fg, kids
    bg = Image.open(CHASSIS / ("plate_%s.png" % name.lower())).convert("RGBA")
    assert bg.size == (G.W, G.H)
    fg = Image.new("RGBA", bg.size)
    kids = []


def qmap(groups):
    q = {13 + c - 4 * r: v for c, col in enumerate(groups) for r, v in enumerate(col)}
    return Obj(("Q-Link %d" % n, q.get(n, -1)) for n in range(1, 17))


def finish(name, groups, boxes):
    num = len(tabs)
    _, key, sub = panel.TABS[num]
    assert panel.TABS[num][0] == name
    file = "page_%d.png" % num
    assets[file] = bg.convert("RGB")
    tabs.append(obj(
        ("version", 1),
        ("tabName", name),
        ("fnKeyIndex", key),
        ("fnKeySubIndex", sub),
        ("componentDefinition", comp([], kids, "ffc8c9ca", bg_image=file)),
        ("qlinkBoundsData", boxes),
    ))
    links.append(obj(("Tab", key + 1), ("SubTab", sub + 1), ("Bank Direction", "Column"), ("Q-Links", qmap(groups))))
    im = bg.copy()
    im.alpha_composite(fg)
    im.convert("RGB").save(args.preview / ("%d-%s.png" % (num + 1, name)))
    d = ImageDraw.Draw(im)
    for b in boxes:
        x, y, w, h = map(int, b.split())
        d.rounded_rectangle((x, y, x + w, y + h), 6, outline=(220, 60, 30), width=2)
    im.convert("RGB").save(args.preview / ("%d-%s (Q-Link frames).png" % (num + 1, name)))


def key(pid, q):
    """a whole key cap is the touch area; the cap itself is in the plate"""
    x0, y0, x1, y1 = q
    w, h = x1 - x0, y1 - y0
    off = asset("clear_%dx%d.png" % (w, h), lambda: Image.new("RGBA", (w, h), (0, 0, 0, 0)))
    on = asset("lock_on.png", lambda: art.lock_light((w, h))) if pid == "lock" else off
    data = obj(("version", 2), ("onImage", on), ("offImage", off), ("buttonId", 1), ("numButtonsInGroup", 1),
               ("handleName", "Data"), ("gestureBehaviour", "Instant"))
    name = "key %d %d%s" % (w, h, " lock" if pid == "lock" else "")
    defs[name] = comp([], [entry("button", "Button", data, rect(0, 0, w, h), "No", "Show", "Always")], "00000000")
    kids.append(entry(P[ID[pid]]["name"], name, obj(("version", 1), ("handleName", "Data")), rect(x0, y0, w, h), "Yes", "Hide", "Always",
                      remap=[("Data", handle(ID[pid]))]))
    touch.append((len(tabs), P[ID[pid]]["name"], x0, y0, w, h))


def machine():
    """the tapes and the keys, moving, and the three tracks of the frame"""
    for k in range(panel.KEYS35):
        i = ID["k01"] + k
        x0, x1 = G.tape_x(k)
        a = int(round(x0))
        w = int(round(x1)) - a
        picture("tape %d" % (k + 1), asset("tape_%d.png" % w, lambda: art.tape(w)), panel.FRAMES, i, a, G.TAPE_TOP + 16)
        im, x, y = art.key_down(bg, k)
        picture("key %d" % (k + 1), asset("down_%02d.png" % (k + 1), lambda: im), panel.FRAMES, i, x, y)
    for n, y in enumerate(G.TRACK_ROW):
        x0, x1 = G.NAME_X
        label(ID["namea"] + n, x0 + 12, y + 3, x1 - x0 - 20, G.TRACK_H - 6, 30, WARM)
        # under the clear key A, B or C, so that the key gets every tap
        picture("lamp %d" % (n + 1), asset("lamp.png", art.lamp), 3, ID["lampa"] + n, G.PICK_X[1] - 28, y + 12)


def files():
    x0, y0, x1, y1 = G.LIST_GLASS
    d = ImageDraw.Draw(bg)
    mid = G.LINE_Y + G.LINE_H * (panel.LINES // 2)
    veil = Image.new("RGBA", bg.size)
    ImageDraw.Draw(veil).rectangle([x0 + 4, mid, x1 - 5, mid + G.LINE_H - 1], fill=(206, 206, 200, 46))
    bg.alpha_composite(veil)
    for n in range(panel.LINES + 1):
        y = G.LINE_Y + G.LINE_H * n
        d.line([x0 + 8, y, x1 - 9, y], fill=(58, 58, 60))
    label(ID["brpath"], x0 + 14, G.PATH_Y, x1 - x0 - 28, 30, 25, DIM)
    for n in range(panel.LINES):
        y = G.LINE_Y + G.LINE_H * n
        label(ID["brl1"] + n, x0 + 14, y, x1 - x0 - 28, G.LINE_H, 30, WARM)
        key("brpk%d" % (n + 1), (x0 + 4, y, x1 - 4, y + G.LINE_H))
    label(ID["status"], x0 + 14, G.STATUS_Y + 2, x1 - x0 - 28, 32, 27, G.AMBER)
    d.text((x0 + 14, G.HINT_Y + 16), "LOAD takes the middle line. FOLDER takes every WAV in it.", font=art.font(21, "semi"), fill=DIM, anchor="lm")


def tracks():
    x0, y0, x1, y1 = G.INFO_GLASS
    d = ImageDraw.Draw(bg)
    for n in range(3):
        y = y0 + 6 + 68 * n
        d.text((x0 + 14, y + 18), "ABC"[n], font=art.font(26, "black"), fill=G.AMBER, anchor="lm")
        label(ID["namea"] + n, x0 + 40, y + 2, x1 - x0 - 48, 32, 27, WARM)
        label(ID["infoa"] + n, x0 + 40, y + 32, x1 - x0 - 48, 30, 25, DIM)
        if n:
            d.line([x0 + 8, y - 1, x1 - 9, y - 1], fill=(58, 58, 60))


def build_page(name):
    begin(name)
    {"CONSOLE": machine, "LOAD": files, "PRINT": tracks}.get(name, lambda: None)()
    for pid, q in G.keys(name).items():
        key(pid, q)
    groups, boxes = [], []
    for c, (caption, (fx0, fy0, fx1, fy1), col) in enumerate(G.columns(name)):
        for i, q in col:
            if q:
                cell(i, q, WARM)
        groups.append([i for i, _ in col])
        boxes.append(rect(fx0 + 3, G.ROW0 - 3, fx1 - fx0 - 6, G.PITCH * (len(col) - 1) + G.CELL_H + 6))
    if name == "LOAD":   # Bank beside Load To on the Q-Links (all a host without a touch screen has); Browse goes to the third column
        groups = [[ID["bank"], ID["loadto"]] + [i for i in groups[0] if i not in (ID["loadto"], ID["browse"])], groups[1], [ID["browse"]]]
        assert len(groups[0]) == 4
    finish(name, groups, boxes)


for name in G.PAGES:
    build_page(name)
art.tile_art().save(args.params.parent / "tile_art.png")

# the 16 knobs in the MPC's Program mode: CONSOLE's columns, then the machine's character
PROGRAM_MODE = [
    ["volume", "tone", "pitch", "station"],
    ["tapea", "tapeb", "tapec", "blend"],
    ["start", "release", "wow", "rmix"],
    ["wear", "chorus", "echo", "drive"],
]

# Overlap & completeness checks
for a in range(len(touch)):
    for b in range(a + 1, len(touch)):
        ta, na, ax, ay, aw, ah = touch[a]
        tb, nb, bx, by, bw, bh = touch[b]
        if ta == tb and ax < bx + bw and bx < ax + aw and ay < by + bh and by < ay + ah:
            sys.exit("touch areas overlap on page %d: %s / %s" % (ta + 1, na, nb))

placed = {n for _, n, *_ in touch}
missing = [p[1] for p in panel.params[:panel.LIVE0] if p[1] not in placed]
assert not missing, "not on any page: %s" % missing
assert len(tabs) == len(panel.TABS)

total = 0
for name, im in assets.items():
    im.save(args.out / name, optimize=True)
    if not name.startswith("page_"):
        total += im.width * im.height * 4
print("skin: %d images, strips unpack to %.1f MB (pages %.1f MB)" %
      (len(assets), total / 1e6, len(tabs) * 1280 * 628 * 4 / 1e6))

strings = [obj(("key", handle(p["index"])), ("value", p["choices"]))
           for p in P if p["choices"] and panel.params[p["index"]][6] == "choice"]
info = obj(("version", 1), ("type", "CompleteDescription"))
tui = obj(
    ("version", 1),
    ("componentDefinitions", obj(
        ("version", 2),
        ("importFiles", []),
        ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs.items()]),
    )),
    ("replacementStrings", strings),
    ("info", info),
    ("tabs", tabs),
)
q = obj(
    ("version", 4),
    ("info", info),
    ("Screen Mode Q-Links", obj(("version", 4), ("map", links))),
    ("Program Mode Q-Links", qmap([[ID[k] for k in col] for col in PROGRAM_MODE])),
)
for fn, data in (("TUI", obj(("pageData", tui))), ("Q-Links", q)):
    (args.out / (fn + ".json")).write_text(dump_json(data) + "\n", encoding="utf-8")
