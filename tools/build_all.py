#!/usr/bin/env python3
"""Spoolz: test, build and check everything with Akai's MPC Plugin SDK.

    python tools/build_all.py          DSP tests, native build, skin + previews, native + arm32 + arm64, host_sim, zip,
                                       demo render
    python tools/build_all.py test     DSP tests only

Run it with a Python that has Pillow (the skin is drawn from code). The project lives in <sdk>/plugins/Spoolz; set
MPC_SDK=/path/to/mpc-plugin-builder-sdk to build it from anywhere else. Works on Windows, macOS and Linux.
On Linux / WSL, tools/check_linux.sh adds the sanitizer and end-to-end checks.
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
NAME = "Spoolz"
SLUG = "spoolz"
NOTES = "48,55,60,64,67"   # host_sim plays this chord (an instrument is silent without notes)


def step(title, cmd, cwd=None):
    print("== " + title, flush=True)
    r = subprocess.call(cmd, cwd=cwd)
    if r != 0:
        sys.exit("FAILED: " + title)


def demo_compiler():
    """The C++ compiler for the demo render: the SDK's zig if it is there, else g++ / c++."""
    for py in (os.path.join(SDK, ".sdk-tools", "zigenv", "Scripts", "python.exe"),
               os.path.join(SDK, ".sdk-tools", "zigenv", "bin", "python")):
        if os.path.isfile(py):
            return [py, "-m", "ziglang", "c++"]
    for cxx in ("g++", "c++", "clang++"):
        if shutil.which(cxx):
            return [shutil.which(cxx)]
    sys.exit("FAILED: demo render: no C++ compiler (zig, g++, c++ or clang++)")


def main():
    if not os.path.isfile(os.path.join(SDK, "tools", "build.py")):
        sys.exit("No MPC Plugin SDK at %s: put this folder in <sdk>/plugins/ or set MPC_SDK." % SDK)
    step("DSP tests", [sys.executable, os.path.join(HERE, "run_tests.py")])
    if len(sys.argv) > 1 and sys.argv[1] == "test":
        return
    build = [sys.executable, os.path.join(SDK, "tools", "build.py"), PROJ]
    shutil.rmtree(os.path.join(PROJ, "skins"), ignore_errors=True)
    step("native build (parameter list for the skin)", build + ["--target", "native"])
    step("skin: PANEL, TAPE and BENT pages",
         [sys.executable, os.path.join(HERE, "make_skin.py"), os.path.join(PROJ, "build", "params.json"),
          os.path.join(PROJ, "skins"), "--preview", os.path.join(PROJ, "docs", "skin-preview")])
    if os.path.isfile(os.path.join(HERE, "led_glow.py")):
        step("LED glow: status LEDs read at a glance (led_glow.py)",
             [sys.executable, os.path.join(HERE, "led_glow.py"), os.path.join(PROJ, "skins"),
              "--preview", os.path.join(PROJ, "docs", "skin-preview"),
              "--stamp", os.path.join(PROJ, "build", "led_glow.stamp")])
    step("native + arm32 + arm64, validate", build)
    ext = ".dll" if os.name == "nt" else (".dylib" if sys.platform == "darwin" else ".so")
    host = os.path.join(SDK, ".sdk-tools", "host_sim" + (".exe" if os.name == "nt" else ""))
    step("host_sim (the MPC host's load sequence and quirks, playing %s)" % NOTES,
         [host, os.path.join(PROJ, "build", "native", SLUG + ext), "test", "--notes", NOTES,
          "--wav", os.path.join(PROJ, "build", "test.wav")])
    shutil.rmtree(os.path.join(PROJ, "dist"), ignore_errors=True)
    step("package (dist/)", [sys.executable, os.path.join(SDK, "tools", "package.py"), PROJ,
                             "--out", os.path.join(PROJ, "dist")])
    exe = os.path.join(PROJ, "build", "render_demo" + (".exe" if os.name == "nt" else ""))
    step("demo render: build", demo_compiler() + ["-std=c++17", "-O2", "-Wall", "-Wextra", "-Wshadow", "-Werror",
                                                  "-I" + os.path.join(PROJ, "src"),
                                                  os.path.join(PROJ, "tests", "render_demo.cpp"), "-o", exe])
    step("demo render: build/%s-demo.wav" % SLUG, [exe, os.path.join(PROJ, "build", SLUG + "-demo.wav")])
    print("\nOutput: " + os.path.join(PROJ, "build", "GreasyCratez - VST - " + NAME))
    print("Demo:   " + os.path.join(PROJ, "build", SLUG + "-demo.wav")
          + "  (docs/demo/%s-demo.mp3: ffmpeg -i build/%s-demo.wav -c:a libmp3lame -b:a 192k -ar 48000 -ac 2)"
          % (SLUG, SLUG))


if __name__ == "__main__":
    main()
