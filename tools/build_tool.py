"""Compiles one or more small programs (tests/*.cpp, tools/*.cpp) to build/<name>.exe, side by side."""
import os
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sdk = root.parents[1]
sys.path.insert(0, str(sdk / "tools"))
from build import find_zig  # noqa: E402

(root / "build").mkdir(exist_ok=True)
jobs = []
for s in sys.argv[1:]:
    src = root / s
    out = root / "build" / (src.stem + (".exe" if os.name == "nt" else ""))
    jobs.append(subprocess.Popen(find_zig() + ["c++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-I" + str(sdk / "framework"), "-o", str(out), str(src)]))
sys.exit(max(j.wait() for j in jobs))
