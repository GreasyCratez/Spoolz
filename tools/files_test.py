"""The player's own samples, end to end, on Linux (WSL from Windows): builds a Linux plugin in an MPC-like folder tree."""
import math, os, random, shutil, struct, subprocess, sys
from pathlib import Path
root = Path(__file__).resolve().parents[1]; sdk = root.parents[1]
sys.path.insert(0, str(sdk / "tools"))
from build import find_zig  # noqa: E402
os.chdir(root)
base = Path("build/linux"); shutil.rmtree(base, ignore_errors=True)
plug = base / "drive/VST2 Plugins/GreasyCratez - VST - Spoolz"; mine = base / "drive/Spoolz Tapes"
(plug / "VST").mkdir(parents=True); (mine / "Sub").mkdir(parents=True)
shutil.copytree("Content", plug / "Content")


def wav(path, rate, bits, ch, f, sec=2.5):
    n = int(rate * sec); out = bytearray()
    for i in range(n):
        v = int(max(-1, min(1, f(i / rate))) * (2 ** (bits - 1) - 1))
        out += struct.pack("<i", v)[:bits // 8] * ch
    b = bits // 8 * ch
    path.write_bytes(b"RIFF" + struct.pack("<I", 36 + len(out)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, ch, rate, rate * b, b, bits) + b"data" + struct.pack("<I", len(out)) + bytes(out))


saw = lambda hz: lambda t: sum(math.sin(2 * math.pi * hz * k * t) / k for k in range(1, 12)) * .3
wav(mine / "Tone A3.wav", 44100, 16, 1, saw(220))
wav(mine / "Sub/Deep.wav", 96000, 24, 2, saw(110))
wav(mine / "Pulses.WAV", 44100, 16, 1, lambda t: saw(300)(t) * (1 if t * 4 % 1 < .3 else 0))
(mine / "By Note").mkdir(); (mine / "Hits").mkdir()
for name, hz in (("low", 130.81), ("mid", 196.0), ("high", 329.63)):
    wav(mine / "By Note" / (name + ".wav"), 44100, 16, 1, saw(hz), 1.5)
rnd = random.Random(4)
for n in range(5):
    wav(mine / "Hits" / ("%02d hit.wav" % n), 44100, 16, 1, lambda t: rnd.uniform(-.8, .8) * math.exp(-t * 30), .4)
(mine / "Broken.wav").write_bytes(b"RIFF\x10\0\0\0WAVEjunkjunkjunk"); (mine / "notes.txt").write_text("x"); (mine / "song.mp3").write_bytes(b"x")
banks = plug / "Content/Banks"
for path, hz in ((banks / "Alpha.wav", 220), (banks / "In/Beta.WAV", 330), (plug / "Banks/Own.wav", 262)):
    path.parent.mkdir(parents=True, exist_ok=True)
    wav(path, 44100, 16, 1, saw(hz), 1.5)
(banks / "Bad.wav").write_bytes(b"RIFF\x10\0\0\0WAVEjunkjunkjunk")
zig = find_zig(); inc = "-I" + str(sdk / "framework")
jobs = [subprocess.Popen(zig + ["c++", "-std=c++17", "-O2", "-target", "x86_64-linux-gnu.2.31", inc] + a) for a in
        (["-shared", "-fPIC", "-o", str(plug / "VST/spoolz.so"), "src/Spoolz.cpp", "-lpthread"], ["-o", str(base / "files_test"), "tests/files_test.cpp", "-ldl", "-lpthread"])]
assert not any([j.wait() for j in jobs])
cmd = ["./files_test", "drive/VST2 Plugins/GreasyCratez - VST - Spoolz/VST/spoolz.so", "drive/Spoolz Tapes"]
sys.exit(subprocess.run((["wsl", "--"] if os.name == "nt" else []) + cmd, cwd=base).returncode)
