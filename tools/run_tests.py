#!/usr/bin/env python3
"""Builds and runs tests/dsp_test.cpp with the SDK's zig (native), from any folder. Exit code = the test's.

With no zig in <sdk>/.sdk-tools/zigenv it falls back to g++ (or c++) with the same flags and says so.
On Linux / WSL, tools/check_linux.sh also runs it under AddressSanitizer / UBSan with g++.
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
TESTS = ["dsp_test"]   # tests/<name>.cpp, each built against src/ and run with no arguments


def compiler():
    for py in (os.path.join(SDK, ".sdk-tools", "zigenv", "Scripts", "python.exe"),
               os.path.join(SDK, ".sdk-tools", "zigenv", "bin", "python")):
        if os.path.isfile(py):
            return [py, "-m", "ziglang", "c++"]
    for cxx in ("g++", "c++"):
        path = shutil.which(cxx)
        if path:
            print("run_tests.py: no zig in %s/.sdk-tools/zigenv, building the tests with %s instead" % (SDK, path),
                  flush=True)
            return [path]
    sys.exit("No zig in %s/.sdk-tools and no g++ / c++ on PATH: run `python tools/build.py examples/SimpleSynth` in "
             "the SDK once to install zig." % SDK)


def main():
    cxx = compiler()
    os.makedirs(os.path.join(PROJ, "build"), exist_ok=True)
    for name in TESTS:
        exe = os.path.join(PROJ, "build", name + (".exe" if os.name == "nt" else ""))
        subprocess.check_call(cxx + ["-std=c++17", "-O2", "-Wall", "-Wextra", "-Wshadow", "-Werror",
                                     "-I" + os.path.join(PROJ, "src"), os.path.join(PROJ, "tests", name + ".cpp"),
                                     "-o", exe])
        r = subprocess.call([exe])
        if r:
            sys.exit(r)


if __name__ == "__main__":
    main()
