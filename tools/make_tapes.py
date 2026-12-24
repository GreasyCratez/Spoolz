"""Makes the twelve factory tapes (Content/Tapes/*.tape) with the plugin's own tape printer.

Three kinds of sound go onto them, all free to share:
  1. CC0 (public domain) recordings: VSCO 2 Community Edition and VCSL. They are not in this repository (large);
     point SPOOLZ_SOURCES at a folder that holds "VSCO-2-CE" and "VCSL".
  2. renders of our own plugins (Drawbarz for the organ, Acousticz for the guitar), built beside this one
  3. voices and bars computed below, singer by singer: no recording at all

  python tools/make_tapes.py            all twelve
  python tools/make_tapes.py choir      only those named
  python tools/make_tapes.py --fresh    compute and render everything again
"""
import glob
import os
import struct
import subprocess
import sys
import wave
from concurrent.futures import ThreadPoolExecutor, ProcessPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT.parents[1]
SRC = Path(os.environ.get("SPOOLZ_SOURCES", SDK / "briefs/NineLivez-src"))
WORK = ROOT / "build/tapesrc"
OUT = ROOT / "Content/Tapes"
EXE = ".exe" if os.name == "nt" else ""
RATE = 24000
FRESH = "--fresh" in sys.argv             # otherwise what was computed or rendered before is used again
ROOTS = [44 + 3 * k for k in range(12)]


def recordings(pattern):
    files = sorted(glob.glob(str(SRC / pattern)))
    if not files:
        raise SystemExit(f"no recordings at {SRC / pattern}")
    return [(-1, f.replace("\\", "/")) for f in files]


CELLO = "VSCO-2-CE/Strings/Cello Section/susvib/*v3_1.wav"
VIOLA = "VSCO-2-CE/Strings/Viola Section/susvib/*v2_1.wav"
VIOLIN = "VSCO-2-CE/Strings/Violin Section/susVib/*v2.wav"
FLUTE = "VSCO-2-CE/Woodwinds/Flute/susvib/*_1.wav"
CLARINET = "VSCO-2-CE/Woodwinds/Clarinet/susLong/*v2*.wav"
HORN = "VSCO-2-CE/Brass/F Horn/sus/*v2_1.wav"
TROMBONE = "VSCO-2-CE/Brass/Tenor Trombone/sus/*v2_1.wav"
TRUMPET = "VSCO-2-CE/Brass/Trumpet/sus/*v1_rr1.wav"
SAX = "VCSL/Aerophones/Reed Aerophones/Tenor Saxophone/Vibrato/*.wav"


# ---- computed sounds --------------------------------------------------------------------------------------------------
def save_wav(path, x):
    x = np.clip(x / max(1e-9, np.abs(x).max()) * 0.9, -1, 1)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
        w.writeframes((x * 32767).astype("<i2").tobytes())


def smooth_noise(rng, n, hz):
    """slow random movement, about +-1"""
    k = max(4, int(n / RATE * hz * 2) + 3)
    p = rng.standard_normal(k)
    return np.interp(np.linspace(0, k - 1, n), np.arange(k), p)


def outline(f, formants, width):
    e = 0.0012 / (1 + (f / 2500) ** 2)
    for hz, db, bw in formants:
        b = bw * width / 2
        e = e + 10 ** (db / 20) * b / np.sqrt((f - hz) ** 2 + b * b)
    return e / np.sqrt(1 + (f / 4200) ** 4)


MAN_AH = [(650, 0, 80), (1080, -6, 90), (2650, -9, 120), (2900, -10, 130), (3250, -20, 140)]
WOMAN_AH = [(800, 0, 80), (1150, -5, 90), (2850, -22, 120), (3700, -26, 130), (4950, -46, 140)]
TREBLE_OO = [(420, 0, 70), (900, -10, 80), (2750, -24, 130), (3600, -30, 150), (4950, -44, 160)]
TREBLE_AH = [(760, 0, 90), (1250, -7, 100), (2950, -20, 130), (3900, -24, 140), (5000, -42, 160)]


def sing(rng, note, formants, vib_cents, breath, late, seconds=8.6):
    n = int(seconds * RATE)
    t = np.arange(n) / RATE
    size = 1 + rng.uniform(-0.05, 0.05)
    rate = rng.uniform(5.0, 6.2)
    grow = np.clip((t - rng.uniform(0.25, 0.6)) / 0.8, 0, 1)
    cents = (vib_cents * rng.uniform(0.6, 1.3) * grow * np.sin(2 * np.pi * (rate * t + 0.05 * np.cumsum(smooth_noise(rng, n, 1.5)) / RATE * 6) + rng.uniform(0, 6.28))
             + 5 * smooth_noise(rng, n, 1.2) + 3 * smooth_noise(rng, n, 9) + rng.uniform(-9, 9)
             - rng.uniform(30, 90) * np.exp(-np.maximum(0, t - late) / 0.06))
    f0 = 440 * 2 ** ((note - 69 + cents / 100) / 12)
    phase = 2 * np.pi * np.cumsum(f0) / RATE
    centre = 440 * 2 ** ((note - 69) / 12)
    forms = [(max(hz * size, centre * 1.02) if i == 0 else hz * size, db, bw) for i, (hz, db, bw) in enumerate(formants)]
    y = np.zeros(n)
    loud = 1 + 0.10 * smooth_noise(rng, n, 2.0)
    for h in range(1, int(10500 / centre) + 1):
        f = f0 * h
        y += outline(f, forms, 1.5) * np.sin(h * phase + rng.uniform(0, 6.28)) * (1 + 0.12 * smooth_noise(rng, n, 5))
    y *= loud
    noise = np.fft.rfft(rng.standard_normal(n))
    fr = np.fft.rfftfreq(n, 1 / RATE)
    noise = np.fft.irfft(noise * (outline(fr, forms, 3.0) + 0.012 * np.clip(fr / 3000, 0, 1) / (1 + (fr / 6000) ** 2)), n)
    y = y / np.sqrt(np.mean(y ** 2)) + breath * noise / np.sqrt(np.mean(noise ** 2))
    return y * np.clip((t - late) / rng.uniform(0.07, 0.14), 0, 1) ** 1.3


def room(rng, y, wet):
    n = int(0.55 * RATE)
    ir = rng.standard_normal(n) * np.exp(-np.arange(n) / (0.11 * RATE))
    ir = np.convolve(ir, np.ones(5) / 5, "same")
    ir[: int(0.012 * RATE)] = 0
    ir /= np.sqrt(np.sum(ir ** 2))
    m = len(y) + n
    return y + wet * np.fft.irfft(np.fft.rfft(y, m) * np.fft.rfft(ir, m), m)[: len(y)]


def choir_note(root):
    rng = np.random.default_rng(1970 + root)
    y = 0
    for top in (60, 62, 65, 67):                    # four men: they sing the note while they can reach it
        y = y + 0.9 * sing(rng, root if root <= top else root - 12, MAN_AH, 30, 0.09, rng.uniform(0, 0.05))
    for low in (53, 55, 58, 60):                    # four women
        y = y + sing(rng, root if root >= low else root + 12, WOMAN_AH, 34, 0.12, rng.uniform(0, 0.06))
    return room(rng, y, 0.35)


def treble_note(root):
    rng = np.random.default_rng(1402 + root)
    y = 0
    for i in range(7):
        y = y + sing(rng, root if root >= 52 + i else root + 12, TREBLE_OO if i % 2 else TREBLE_AH, 9, 0.2, rng.uniform(0, 0.07))
    return room(rng, y, 0.55)


def vibes_note(root):
    rng = np.random.default_rng(7 + root)
    n = int(7.5 * RATE)
    t = np.arange(n) / RATE
    f = 440 * 2 ** ((root - 69) / 12)
    y = np.zeros(n)
    long = 2.6 * 2 ** (-(root - 60) / 20)
    for ratio, a, d in ((1, 1.0, long), (3.984, 0.22, long * 0.32), (10.1, 0.07, long * 0.09), (17.9, 0.03, 0.03)):
        if f * ratio < 11000:
            y += a * np.exp(-t / d) * np.sin(2 * np.pi * f * ratio * t + rng.uniform(0, 6.28))
    y *= 1 - 0.42 * (0.5 - 0.5 * np.cos(2 * np.pi * 5.1 * t))                     # the motor
    thump = np.convolve(rng.standard_normal(n), np.ones(12) / 12, "same") * np.exp(-t / 0.008)
    return room(rng, (y + 0.25 * thump) * np.clip(t / 0.0015, 0, 1), 0.12)


COMPUTED = {"choir": choir_note, "treble": treble_note, "vibes": vibes_note}


def compute(job):
    kind, root = job
    p = WORK / f"{kind}_{root}.wav"
    if FRESH or not p.exists():
        save_wav(p, COMPUTED[kind](root))
    return root, str(p).replace("\\", "/")


# ---- our own plugins ----------------------------------------------------------------------------------------------------
def programs(plugin):
    import json
    return json.loads((ROOT.parent / plugin / "build/params.json").read_text(encoding="utf-8"))["programs"]


RENDERS = {
    "organ": ("Drawbarz", "drawbarz", "First Three Out", ["Reverb=0", "Rotary=Off", "Percussion=Off", "Drive=10 %", "Vibrato=C-2", "Upper 16'=6", "Upper 5 1/3'=0", "Upper 8'=8", "Upper 4'=5", "Upper 2'=3"], 8.4),
    "guitar": ("Acousticz", "acousticz", "Concert Nylon", ["Play=Notes", "Room=6 %", "Human=0 %"], 7.5),
}


def render(job):
    kind, root = job
    plugin, slug, program, sets, seconds = RENDERS[kind]
    p = WORK / f"{kind}_{root}.wav"
    if p.exists() and not FRESH:
        return root, str(p).replace("\\", "/")
    dll = ROOT.parent / plugin / "build/native" / (slug + (".dll" if os.name == "nt" else ".so"))
    names = programs(plugin)
    cmd = [str(SDK / ".sdk-tools" / ("host_sim" + EXE)), str(dll), "render", "--out", str(p), "--program", str(names.index(program))]
    for s in sets:
        cmd += ["--set", s]
    cmd += ["--notes", f"0:{root}:96:{seconds}", "--seconds", str(seconds), "--24bit"]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode or not p.exists():
        raise SystemExit(f"{plugin}: {r.stdout[-800:]} {r.stderr[-800:]}")
    return root, str(p).replace("\\", "/")


# ---- the list -------------------------------------------------------------------------------------------------------------
# name: colour, fill, trim, groups of (gain, mode, fade in from-to, fade out from-to, octave, source)
ALWAYS = (0, 0, 200, 201)
TAPES = {
    "Flute": (0.55, "loop", 0.05, [(1, "voice", ALWAYS, 0, FLUTE)]),
    "Three Violins": (0.62, "loop", 0.05, [(1, "voice", (47, 54, 200, 201), 0, VIOLIN), (0.9, "same", (0, 0, 49, 57), 0, VIOLA)]),
    "Cello": (0.5, "loop", 0.05, [(1, "voice", ALWAYS, -1, CELLO)]),
    "Choir": (0.55, "loop", 0.03, [(1, "speed", ALWAYS, 0, "choir")]),
    "High Choir": (0.5, "loop", 0.03, [(1, "speed", ALWAYS, 0, "treble")]),
    "Brass": (0.6, "loop", 0.05, [(0.8, "voice", (0, 0, 60, 68), 0, TROMBONE), (0.7, "voice", (50, 60, 200, 201), 0, TRUMPET), (0.55, "voice", ALWAYS, 0, HORN)]),
    "Clarinet": (0.5, "loop", 0.05, [(1, "voice", ALWAYS, 0, CLARINET)]),
    "Tenor Sax": (0.55, "loop", 0.05, [(1, "voice", ALWAYS, 0, SAX)]),
    "Orchestra": (0.6, "loop", 0.05, [(0.8, "voice", ALWAYS, 0, VIOLIN), (0.7, "voice", ALWAYS, -1, CELLO), (0.4, "voice", ALWAYS, 0, HORN), (0.25, "voice", ALWAYS, 1, FLUTE), (0.3, "voice", ALWAYS, 0, CLARINET)]),
    "Organ": (0.6, "loop", 0.05, [(1, "speed", ALWAYS, 0, "organ")]),
    "Vibes": (0.45, "once", 0.03, [(1, "speed", ALWAYS, 0, "vibes")]),
    "Nylon Guitar": (0.5, "once", 0.03, [(1, "speed", ALWAYS, 0, "guitar")]),
}


def main():
    want = [a.lower() for a in sys.argv[1:] if a != "--fresh"]
    names = [n for n in TAPES if not want or n.lower().replace(" ", "") in [w.replace(" ", "") for w in want]]
    WORK.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, str(ROOT / "tools/build_tool.py"), "tools/print_tape.cpp"], check=True)
    kinds = {g[4] for n in names for g in TAPES[n][3]}
    made = {}
    workers = max(2, (os.cpu_count() or 4) - 2)
    calc = [(k, r) for k in COMPUTED if k in kinds for r in ROOTS]
    if calc:
        with ProcessPoolExecutor(workers) as ex:
            for (k, _), v in zip(calc, ex.map(compute, calc)):
                made.setdefault(k, []).append(v)
    rend = [(k, r) for k in RENDERS if k in kinds for r in ROOTS]
    with ThreadPoolExecutor(workers) as ex:
        for (k, _), v in zip(rend, ex.map(render, rend)):
            made.setdefault(k, []).append(v)

    def print_one(name):
        colour, fill, trim, groups = TAPES[name]
        text = f"out {(OUT / (name + '.tape')).as_posix()}\ncolour {colour}\nfill {fill}\ntrim {trim}\n"
        for gain, mode, (a, b, c, d), octave, source in groups:
            text += f"group {gain} {mode} {a} {b} {c} {d} {octave}\n"
            for midi, path in made.get(source) or recordings(source):
                text += f"src {midi} {path}\n"
        r = subprocess.run([str(ROOT / "build" / ("print_tape" + EXE))], input=text, capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr

    bad = 0
    with ThreadPoolExecutor(4) as ex:
        for code, said in ex.map(print_one, names):
            print(said.strip())
            bad |= code
    print("%.1f MB in all" % (sum(f.stat().st_size for f in OUT.glob("*.tape")) / 1e6))
    sys.exit(bad)


if __name__ == "__main__":
    main()
