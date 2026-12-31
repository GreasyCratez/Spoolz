"""One ordered contract for Spoolz: the parameter list (order and ids are permanent once released), which page and
Q-Link column each parameter is on, and src/sp_params.h for the engine. tools/make_skin.py imports it to draw the skin.

    python tools/panel.py        writes src/sp_params.h and refreshes plugin.json
"""
import json
import pathlib

VERSION = "0.2.3"
UID = "Spol"
DESCRIPTION = (
    "Tape-replay keyboard. Every key pulls its own eight-second strip of tape past a playback head, with the motor, "
    "the spring, the wear and the clunk of the real thing. Twelve royalty-free tapes are inside, and you can print your "
    "own: load any WAV, or a folder of them, onto track A, B or C, and Spoolz finds its pitch and spreads it over the "
    "keys at tape speed, at the same length, or with the voice kept natural."
)
root = pathlib.Path(__file__).resolve().parents[1]

LINES = 7          # browser lines
KEYS35 = 35
FRAMES = 21        # pictures of one key: at rest, then twenty places along its tape

# The factory tapes, in the permanent order of the Track parameters (append only).
TAPES = ["Flute", "Three Violins", "Cello", "Choir", "High Choir", "Brass", "Clarinet", "Tenor Sax", "Orchestra", "Organ",
         "Vibes", "Nylon Guitar"]
STATIONS = ["A", "A + B", "B", "B + C", "C"]
LOADTO = ["Track A", "Track B", "Track C"]
MODES = ["Tape Speed", "Same Length", "Keep Voice"]
FILLS = ["Auto", "Play Once", "Loop"]
LENGTHS = ["2 s", "3 s", "4 s", "5 s", "6 s", "7 s", "8 s", "Endless"]
SPEEDS = ["Half", "Normal", "Double"]
FOLDS = ["Fold", "Vari", "35 Keys"]
ECHOS = ["1/16", "1/8 T", "1/8", "1/8 D", "1/4", "1/4 D", "1/2"]
MOTORS = ["Mains", "Battery", "Crank"]

pages = {}      # page -> list of columns, each (caption, [parameter indices])
params = []     # (id, name, default, lo, hi, unit, kind, choices, dec)
refs = []       # (list, position, id) to fill in when every parameter exists


def page(label):
    global cols
    cols = pages.setdefault(label, [])


def col(caption):
    global slots
    slots = []
    cols.append((caption, slots))


def ref(*ids):
    """The same parameter shown on another page."""
    for id in ids:
        refs.append((slots, len(slots), id))
        slots.append(None)


def add(id, name, val, lo=0, hi=100, unit="%", kind="float", choices=None, dec=0):
    slots.append(len(params))
    params.append((id, name, val, lo, hi, unit, kind, choices, dec))


def choice(id, name, opts, index=0):
    add(id, name, index, 0, len(opts) - 1, "", "choice", opts, 0)


# ---- CONSOLE: the four controls of the real panel, the frame, and how it plays ----------------------------------------
page("CONSOLE")
col("CONTROLS")
add("volume", "Volume", -6.0, -40.0, 6.0, "dB", dec=1)     # parameter 0: the MPC nudges it on every load
add("tone", "Tone", 72)
add("pitch", "Pitch", 0.0, -3.0, 3.0, "st", dec=2)
choice("station", "Station", STATIONS)
col("TAPES")
for t, d in zip("abc", (2, 1, 3)):
    add("tape" + t, "Track " + t.upper(), d, 0, len(TAPES), "", "int")     # 0 = the player's own
add("blend", "Blend", 50)
col("FEEL")
add("start", "Start", 30)
add("release", "Release", 20)
add("wow", "Wow", 25)
add("rmix", "Reverb", 12)

# ---- LOAD -------------------------------------------------------------------------------------------------------------
page("LOAD")
col("LOAD")
choice("loadto", "Load To", LOADTO)
add("browse", "Browse", 0, 0, 999, "", "int")
ref("station", "volume")
col("MIX")
for t in "abc":
    add("level" + t, "Level " + t.upper(), 100, 0, 150)
ref("blend")

# ---- PRINT: how the player's own sound gets onto the tape ----------------------------------------------------------------
page("PRINT")
for t in "abc":
    T = t.upper()
    col("TRACK " + T)
    add("root" + t, T + " Root", 0, 0, 108, "", "int")                     # 0 = Auto
    choice("mode" + t, T + " Pitching", MODES, 1)
    choice("fill" + t, T + " Fill", FILLS)
    add("cut" + t, T + " Cut In", 0.0, 0.0, 95.0, "%", dec=1)
col("TAPE STOCK")
add("print", "Print Colour", 45)
page("TUNE")
for t in "abc":
    T = t.upper()
    col("TRACK " + T)
    ref("level" + t)
    add("tune" + t, T + " Tune", 0, -24, 24, "st", "int")
    add("fine" + t, T + " Fine", 0.0, -100.0, 100.0, "ct", dec=1)
    add("pan" + t, T + " Pan", 0, -100, 100)

# ---- TAPE: the machine ---------------------------------------------------------------------------------------------------
page("TAPE")
col("MOTOR")
ref("wow")
add("flutter", "Flutter", 20)
add("drift", "Drift", 15)
add("sag", "Sag", 40)
col("TAPE")
choice("length", "Length", LENGTHS, 6)
add("wear", "Wear", 20)
add("hiss", "Hiss", 25)
add("bleed", "Bleed", 12)
col("KEY")
ref("start", "release")
add("ret", "Return", 50)
add("mech", "Mechanics", 25)
col("PLAY")
choice("speed", "Speed", SPEEDS, 1)
choice("keys", "Keys", FOLDS, 1)
add("velocity", "Velocity", 0)
add("bendrange", "Bend Range", 2, 0, 12, "st", "int")

# ---- SPACE ---------------------------------------------------------------------------------------------------------------
page("SPACE")
col("PREAMP")
add("drive", "Drive", 0)
add("low", "Bass", 0.0, -12.0, 12.0, "dB", dec=1)
add("high", "Treble", 0.0, -12.0, 12.0, "dB", dec=1)
add("width", "Width", 25)
col("ECHO")
add("echo", "Echo", 0)
choice("echotime", "Echo Time", ECHOS, 3)
add("echofb", "Echo Repeats", 40, 0, 95)
add("echotone", "Echo Tone", 45)
col("REVERB")
ref("rmix")
add("rsize", "Reverb Size", 50)
add("rdamp", "Reverb Damp", 50)
add("chorus", "Ensemble", 0)

# ---- BENT ----------------------------------------------------------------------------------------------------------------
page("BENT")
col("TRANSPORT")
add("bcapstan", "Capstan", 0)
add("bspring", "Spring", 0)
add("bstretch", "Stretch", 0)
add("bsplice", "Splice", 0)
col("HEADS")
add("bazimuth", "Azimuth", 0)
add("bmagnet", "Magnet", 0)
choice("bmotor", "Motor", MOTORS)
choice("bend", "Bend", ["Stock", "Bent"])

# ---- keys and displays, not on the Q-Links --------------------------------------------------------------------------------
page("EXTRA")
col("KEYS")
add("lock", "Lock Tapes", 0, 0, 1, "", "bool")
KEYS = ["aprev", "anext", "bprev", "bnext", "cprev", "cnext", "picka", "pickb", "pickc", "brback", "brup", "brdown", "bropen", "brfolder"]
for k, name in zip(KEYS, ["A Previous", "A Next", "B Previous", "B Next", "C Previous", "C Next", "Play A", "Play B", "Play C",
                          "Browse Back", "Browse Up", "Browse Down", "Browse Load", "Load Folder"]):
    add(k, name, 0, 0, 1, "", "bool")
for n in range(LINES):
    add("brpk%d" % (n + 1), "Browse Pick %d" % (n + 1), 0, 0, 1, "", "bool")

page("LIVE")
col("LIVE")
TEXTS = ["namea", "nameb", "namec", "infoa", "infob", "infoc", "status", "brpath"] + ["brl%d" % (n + 1) for n in range(LINES)]
for k, name in zip(TEXTS, ["Name A", "Name B", "Name C", "Info A", "Info B", "Info C", "Status", "Browse Path"]
                   + ["Browse Line %d" % (n + 1) for n in range(LINES)]):
    add(k, name, 0, 0, 1, "", "bool")
for t in "abc":
    add("lamp" + t, "Lamp " + t.upper(), 0, 0, 2, "", "int")        # off, playing, being printed
for n in range(KEYS35):
    add("k%02d" % (n + 1), "Key %02d" % (n + 1), 0, 0, FRAMES - 1, "", "int")

# 0.2.3: a file of the Banks folder on a knob, for hosts without a touch screen. 0 = none. Appended last: the order is permanent
add("bank", "Bank", 0, 0, 99, "", "int")

ID = {p[0]: i for i, p in enumerate(params)}
assert len(ID) == len(params), "duplicate id"
assert len({p[1] for p in params}) == len(params), "duplicate name"
for lst, pos, pid in refs:
    lst[pos] = ID[pid]
SOUND = ID["lock"]           # below this: sound and tape parameters, all on the pages
LIVE0 = ID["namea"]          # from here: displays the plugin writes
assert params[0][0] == "volume"
# (page, function key, sub page)
TABS = [("CONSOLE", 0, 0), ("LOAD", 1, 0), ("PRINT", 2, 0), ("TUNE", 2, 1), ("TAPE", 3, 0), ("SPACE", 4, 0), ("BENT", 5, 0)]


def generate():
    p = json.loads((root / "plugin.json").read_text(encoding="utf-8"))
    p.update(name="Spoolz", manufacturer="GreasyCratez", kind="instrument", version=VERSION, uid=UID,
             file32="VST/spoolz-arm32.so", file64="VST/spoolz-arm64.so",
             url="https://greasy.wtf/cratez", description=DESCRIPTION)
    (root / "plugin.json").write_text(json.dumps(p, indent=2) + "\n", encoding="utf-8")
    consts = dict(kSound="k" + params[SOUND][0], kLive0="k" + params[LIVE0][0], kLines=LINES, kTapes=len(TAPES),
                  kFrames=FRAMES, kEchos=len(ECHOS))
    src = ["// Written by tools/panel.py: do not edit. The order and the ids are permanent.", "#pragma once",
           '#include "mpc_plugin.h"', "namespace sp {",
           "enum Param { " + ", ".join("k" + a[0] for a in params) + ", Count };",
           "constexpr int " + ", ".join("%s = %s" % kv for kv in consts.items()) + ";",
           "static const char* const kTapeNames[kTapes] = { " + ", ".join(json.dumps(s) for s in TAPES) + " };",
           "static const char* const unitOf[] = { " + ", ".join('"%s"' % p[5] for p in params) + " };",
           "inline mpc::Param descriptor(int i) {", "    switch (i) {"]
    for i, (pid, name, v, lo, hi, u, k, c, dec) in enumerate(params):
        if k == "choice":
            src.append('    case %d: return mpc::choiceParam("%s","%s",{%s},%d);' % (i, pid, name, ",".join(json.dumps(t) for t in c), v))
        elif k == "bool":
            src.append('    case %d: return mpc::boolParam("%s","%s",false);' % (i, pid, name))
        elif k == "int":
            src.append('    case %d: return mpc::intParam("%s","%s",%d,%d,%d,"%s");' % (i, pid, name, lo, hi, v, u))
        else:
            src.append('    case %d: return mpc::%sParam("%s","%s",%.6ff,%.6ff,%.6ff,"%s",%d);' % (i, k, pid, name, lo, hi, v, u, dec))
    src += ["    default: return {};", "    }", "}", "}"]
    (root / "src/sp_params.h").write_text("\n".join(src) + "\n", encoding="utf-8")
    print("panel: %d parameters (%d sound, %d keys, %d display), %d tabs on 6 keys"
          % (len(params), SOUND, LIVE0 - SOUND, len(params) - LIVE0, len(TABS)))


if __name__ == "__main__":
    generate()
