"""The factory programs of Spoolz -> src/sp_bank.h. tools/bank_levels.json holds each one's volume, worked out from
build/probe --levels: all of them play at TARGET. All use the factory tapes in Content/Tapes.

    python tools/bank.py            writes src/sp_bank.h
    python tools/bank.py --measure  then measures them and corrects tools/bank_levels.json, until they agree
"""
import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
import panel  # noqa: E402

TARGET = -17.0
LEVELS = HERE / "bank_levels.json"
CH = {p[0]: p[7] for p in panel.params if p[7]}
NAMES = {n.lower(): i + 1 for i, n in enumerate(panel.TAPES)}

# (name, (track A, B, C), station, everything else)
P = [
    # ---- the frame as it left the factory
    ("Rainy Day Flute", ("Flute", "Three Violins", "Cello"), "A", {}),
    ("Three Violins", ("Three Violins", "Cello", "Choir"), "A", dict(tone=78, rmix=16)),
    ("Lonely Cello", ("Cello", "Three Violins", "Orchestra"), "A", dict(tone=64, start=42, rmix=20)),
    ("Grey Choir", ("Choir", "High Choir", "Three Violins"), "A", dict(tone=66, release=34, rmix=26, rsize=66)),
    ("High Choir", ("High Choir", "Choir", "Flute"), "A", dict(release=32, rmix=28, rsize=70)),
    ("Brass Section", ("Brass", "Tenor Sax", "Orchestra"), "A", dict(tone=80, start=18, sag=55)),
    ("Clarinet Alone", ("Clarinet", "Flute", "Tenor Sax"), "A", dict(rmix=18)),
    ("Late Tenor", ("Tenor Sax", "Clarinet", "Brass"), "A", dict(tone=58, wow=34, rmix=22, rsize=40)),
    ("Whole Orchestra", ("Orchestra", "Three Violins", "Brass"), "A", dict(rmix=22, rsize=62, width=45)),
    ("Parlour Organ", ("Organ", "Flute", "Choir"), "A", dict(start=14, release=10, flutter=32)),
    ("Tape Vibes", ("Vibes", "Nylon Guitar", "Flute"), "A", dict(start=6, release=40, rmix=22)),
    ("Nylon On Tape", ("Nylon Guitar", "Vibes", "Cello"), "A", dict(start=4, release=30, rmix=14)),
    # ---- the heads between two tracks
    ("Between Stations", ("Flute", "Three Violins", "Cello"), "A + B", dict(rmix=22)),
    ("Court Of Rain", ("Choir", "Three Violins", "Cello"), "A + B", dict(tone=60, blend=56, wow=38, rmix=34, rsize=78, rdamp=62)),
    ("Reed And Pipe", ("Clarinet", "Organ", "Flute"), "A + B", dict(start=16, rmix=14)),
    ("Night Bus Brass", ("Three Violins", "Brass", "Tenor Sax"), "B + C", dict(tone=52, wow=30, rmix=24, echo=14, echotime="1/4")),
    ("Cathedral Frame", ("High Choir", "Organ", "Choir"), "A + B", dict(tuneb=-12, release=45, rmix=46, rsize=90, rdamp=35, width=60)),
    ("Bells In Fog", ("Vibes", "High Choir", "Flute"), "A + B", dict(start=8, blend=42, release=48, rmix=40, rsize=82)),
    ("Octave Strings", ("Three Violins", "Three Violins", "Cello"), "A + B", dict(tuneb=12, pana=-30, panb=30, blend=38, rmix=24, width=60)),
    ("Fifths On A Reel", ("Organ", "Organ", "Brass"), "A + B", dict(tuneb=7, finea=-4, fineb=5, pana=-25, panb=25, drive=22, tone=62)),
    # ---- other motors, other rooms
    ("Half Speed Cello", ("Cello", "Orchestra", "Choir"), "A", dict(speed="Half", length="Endless", tone=70, rmix=30, rsize=74)),
    ("Double Speed Choir", ("Choir", "Flute", "High Choir"), "A", dict(speed="Double", tone=60, rmix=26, echo=18, echotime="1/8 D")),
    ("Endless Orchestra", ("Orchestra", "Choir", "Three Violins"), "A + B", dict(length="Endless", start=60, release=62, blend=40, rmix=40, rsize=86, chorus=30, width=60)),
    ("Seaside Ensemble", ("Three Violins", "Flute", "Cello"), "A", dict(chorus=55, width=55, tone=68, rmix=20)),
    ("Spring Tank Flute", ("Flute", "Clarinet", "Vibes"), "A", dict(rsize=30, rdamp=60, rmix=48, wow=40, tone=60)),
    ("Echo Guitar", ("Nylon Guitar", "Vibes", "Organ"), "A + B", dict(start=2, blend=30, echo=34, echotime="1/8 D", echofb=48, echotone=36, release=36, rmix=16)),
    ("Overdriven Organ", ("Organ", "Brass", "Choir"), "A", dict(drive=58, tone=70, low=2, rmix=12, start=10)),
    ("Played Hard", ("Brass", "Orchestra", "Three Violins"), "A + B", dict(velocity=80, start=12, sag=62, drive=18)),
    # ---- worn out, and worse
    ("Attic Tapes", ("Choir", "Cello", "Flute"), "A", dict(tone=44, wear=72, hiss=52, bleed=38, wow=48, flutter=42, mech=45, rmix=20)),
    ("Left In The Sun", ("Three Violins", "Orchestra", "Choir"), "A", dict(bend="Bent", bstretch=55, wear=60, wow=55, tone=56, rmix=24)),
    ("Flat Battery", ("Flute", "Vibes", "Organ"), "A", dict(bend="Bent", bmotor="Battery", bcapstan=45, wow=50, rmix=26, echo=12)),
    ("Tired Springs", ("Vibes", "Nylon Guitar", "High Choir"), "A + B", dict(bend="Bent", bspring=70, ret=80, start=4, release=26, rmix=22)),
    ("Hand On The Crank", ("Organ", "Clarinet", "Brass"), "A", dict(bend="Bent", bmotor="Crank", bsplice=38, tone=58, rmix=18)),
    ("Leaning Head", ("High Choir", "Three Violins", "Choir"), "A + B", dict(bend="Bent", bazimuth=62, wow=44, wear=48, rmix=38, rsize=80)),
    # ---- a start for your own recordings
    ("Your Own Tapes", (0, 0, 0), "A", dict(rmix=8)),
    ("Init", ("Three Violins", "Flute", "Cello"), "A", dict(rmix=0, wow=0, flutter=0, drift=0, sag=0, wear=0, hiss=0, bleed=0, mech=0, width=0)),
]


def generate():
    levels = json.loads(LEVELS.read_text(encoding="utf-8")) if LEVELS.exists() else {}
    out = ["// Written by tools/bank.py: do not edit.", "#pragma once", '#include "sp_params.h"', "namespace sp {",
           "struct Value { int id; float value; };", "struct Program { const char* name; const Value* values; int count; };"]
    rows = []
    for i, (name, tracks, station, sound) in enumerate(P):
        v = {"volume": levels.get(name, -6.0), "station": station}
        v.update({"tape" + t: NAMES[n.lower()] if n else 0 for t, n in zip("abc", tracks)})
        v.update(sound)
        items = []
        for k, x in v.items():
            _, _, d, lo, hi, *_ = panel.params[panel.ID[k]]
            if isinstance(x, str):
                x = CH[k].index(x)
            assert lo <= x <= hi, (name, k, x)
            if x != d or k == "volume":
                items.append((panel.ID[k], x))
        out.append("static constexpr Value prog_%02d[] = { %s };" % (i, ", ".join("{%d,%.4ff}" % q for q in sorted(items))))
        rows.append('    { %s, prog_%02d, %d }' % (json.dumps(name), i, len(items)))
    assert len({p[0] for p in P}) == len(P)
    out += ["static constexpr Program factoryBank[] = {", ",\n".join(rows), "};", "}"]
    (ROOT / "src/sp_bank.h").write_text("\n".join(out) + "\n", encoding="utf-8")
    print("bank: %d programs" % len(P))


if __name__ == "__main__":
    generate()
    if "--measure" in sys.argv:
        for turn in range(4):
            subprocess.run([sys.executable, HERE / "build_tool.py", "tests/probe.cpp"], check=True, stdout=subprocess.DEVNULL)
            subprocess.run([ROOT / "build/probe.exe", "--levels", "build/levels.json"], check=True, cwd=ROOT, stdout=subprocess.DEVNULL)
            got = json.loads((ROOT / "build/levels.json").read_text(encoding="utf-8"))
            old = json.loads(LEVELS.read_text(encoding="utf-8")) if LEVELS.exists() else {}
            quiet = ["Your Own Tapes"]                                  # nothing to play until something is loaded
            new = {k: -6.0 if k in quiet else round(min(6.0, max(-30.0, old.get(k, -6.0) + TARGET - g)), 1) for k, (g, _) in got.items()}
            LEVELS.write_text(json.dumps(new, indent=1) + "\n", encoding="utf-8")
            generate()
            off = max(abs(TARGET - g) for k, (g, _) in got.items() if k not in quiet)
            print("furthest from %.0f dB: %.2f" % (TARGET, off), "silent:", quiet, "leaning:", {k: round(q, 1) for k, (_, q) in got.items() if abs(q) > 1})
            if off < 0.4:
                break
