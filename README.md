# Spoolz

![Spoolz](docs/screenshots/spoolz.png)

A tape-replay keyboard for Akai MPC standalones, the kind with a strip of tape under every key. Press a key and its own
eight-second strip is pulled past a playback head; let go and a spring winds it back; hold on too long and it stops
dead. Twelve tapes are inside, and **you can print your own**: load one WAV, or a folder of them, and Spoolz finds its
pitch and spreads it over the keys.

![Spoolz, PRINT page](docs/skin-preview/3-PRINT.png)

## Status

- **0.2.2, first release. Tested on an MPC Key 61.** An earlier 0.1.0 test build (never released) was a different,
  synthesised instrument; projects made with it do not carry over.
- **It reads files and runs a worker thread.** Spoolz opens its tapes in `Content/Tapes` and any WAV you browse to, and
  prints on a background thread; the audio thread only takes the finished tape. It reads files only, and never writes,
  deletes or changes anything on a drive.
- Checked on a PC: printed tapes are in tune within a few cents on every key in all three pitch modes, loops are clean,
  tapes change under held notes without a click, random settings stay bounded, all 36 programs are levelled to -17 dB.
- **CPU** on a PC: 16 keys with all effects use about 4 % of one core, 4 keys under 2 %. An MPC is several times slower and has not been
  measured.

## Requirements & Install

- Copy the folder `GreasyCratez - VST - Spoolz` into a `VST2 Plugins` folder at the top of an MPC drive.
- **MPC OS 3.10.1 or later**, with **Preferences → Enhancements (Beta) → Enable Enhancements** and
  **External Plugin Support** switched on.
- Spoolz is an **instrument**: it does **not** run on the MPC Sample.

## Your own tapes

1. Make a folder called **`Spoolz Tapes`** at the top of any drive and put WAV files in it, or leave them where they
   are and browse there.
2. Open **LOAD** (F2). **Load To** picks track A, B or C. Touch a line to load that file or open that folder.
3. To use a whole folder at once, put it on the middle line and press **FOLDER**. Files with a pitch go to the keys
   nearest to it, and each fills the gap to the next; note names in the file names (`Choir C3.wav`) help. Files without one, such as drum hits, go one to a key.

Then make it fit, on **PRINT** (F3):

| Knob | What it does |
|---|---|
| **Root** | The note of the recording. **Auto** listens for it; the glass says what it heard, or "a guess". Turn it by hand if it is wrong |
| **Pitching** | **Tape Speed**: like a faster or slower tape, high notes are short and small. **Same Length**: every key lasts as long. **Keep Voice**: the same, and a singer stays a singer instead of turning into a chipmunk |
| **Fill** | What to do when the recording is shorter than the tape. **Auto** loops steady notes and plays plucks once; or say **Play Once** or **Loop** |
| **Cut In** | Skips the start of the file |
| **Colour** | How much the recording is squeezed onto the tape: level, top end, saturation |

- **WAV only**, mono or stereo (a track is mono), 16 / 24 / 32 bit; up to **16 seconds** from Cut In are used.
- Best results: one clean note, held for three seconds or more, somewhere near the middle of the keyboard.
- **LOCK** keeps your tapes while you try the programs on them.
- A project remembers where your file is, not the audio, so keep it there. The same folder and name on another drive is
  found too; if the file is gone, the status line says so.

**Or without a touch screen:** put the files in `Content/Banks` inside the plugin folder. On LOAD, set **Load To** (Track A, B or C) and turn **Bank** to a file: it loads there at once. Added files? Turn the knob back to None and it looks again. Updating the plugin replaces that folder, so keep a copy of your files.

## Pages (vertical Q-Link columns of four)

| Key | Page | What is on it |
|---|---|---|
| F1 | **CONSOLE** | The machine with its lid off: 35 tapes that run while you play, the keys, tracks A / B / C with < > · CONTROLS Volume, Tone, Pitch, Station · TAPES Track A, B, C, Blend · FEEL Start, Release, Wow, Reverb |
| F2 | **LOAD** | File browser · Load To, Browse, Station, Volume · Level A, B, C, Blend |
| F3 | **PRINT** | Root, Pitching, Fill, Cut In for each track · Colour |
| F3 again | **TUNE** | Level, Tune, Fine, Pan for each track |
| F4 | **TAPE** | MOTOR Wow, Flutter, Drift, Sag · TAPE Length, Wear, Hiss, Bleed · KEY Start, Release, Return, Mechanics · PLAY Speed, Keys, Velocity, Bend Range |
| F5 | **SPACE** | PREAMP · ECHO · REVERB and Ensemble |
| F6 | **BENT** | TRANSPORT Capstan, Spring, Stretch, Splice · HEADS Azimuth, Magnet, Motor, Bend |

**Station** moves the heads: on A, between A and B (both, a little duller), on B, between B and C, on C.
**Keys** decides what notes outside the 35 (G1 to F4 on the MPC) do. *Vari*, the default, runs the end strip faster or slower, so the
whole keyboard plays in one line; high notes then reach the end of their tape sooner. *Fold* repeats the nearest octave,
*35 Keys* stays silent.
**Length** on *Endless* lets a key sound for as long as you hold it.

## The factory tapes

Flute, Three Violins, Cello, Choir, High Choir, Brass, Clarinet, Tenor Sax, Orchestra, Organ, Vibes, Nylon Guitar.
**Royalty free**: seven are made from public-domain (CC0) recordings by Versilian Studios, the other five were computed
for Spoolz or rendered from our own synths. No recording of a tape keyboard and no part of any tape library was used.
Sources: [Content/Tapes/CREDITS.txt](Content/Tapes/CREDITS.txt).

36 programs, from Rainy Day Flute to Hand On The Crank. **Your Own Tapes** is three empty tracks (silent until you load
something); **Init** is the machine with nothing wrong with it.

## Honest limits

- WAV files only; no recording inside the plugin.
- One recording per key area. A single sample stretched far from its root sounds like a stretched sample.
- Printing takes a moment, longest with **Keep Voice** and big folders. The old tape plays until it is done.
- Standalone MPCs only: no build for the MPC desktop software.

## Build

```bash
python tools/build_all.py
```

The plates in `tools/chassis/` are baked with Blender 5.1 (`python tools/panel_paint.py`, then
`blender -b -P tools/render_plates.py -- --all`) and the tapes with `python tools/make_tapes.py`; `build_all.py` needs
neither. How it works inside: [docs/DESIGN.md](docs/DESIGN.md).

## Changes

- **0.2.3**: a `Banks` folder inside the plugin folder, with a Bank knob on the LOAD Q-Links, so your files load without a touch screen. Tested on the MPC Key 61 (MPC OS 3.11.0.12).
- **0.2.2**: the reverb is balanced: both sides of the tail have the same level on every held note, and the tail is slightly
  denser. Where the tail meets the dry sound a few notes can still lean.
  Factory programs levelled again.
- **0.2.1**: Keys starts on Vari instead of Fold, so a 61-key keyboard no longer repeats octaves at its ends. Projects saved
  with 0.2.0 keep their setting.
- **0.2.0**: rewritten from nothing. Real tapes instead of synthesis, your own samples, a new panel.
- 0.1.0: test build, never released.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf) ·
[Reddit u/GreasyCratez](https://www.reddit.com/user/GreasyCratez/),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez) and [mpcplug.com](https://mpcplug.com).
The plugins are free. [Leave a tip](https://ko-fi.com/greazy).

## Licence

MIT (see [LICENSE](LICENSE)). Copyright (c) 2026 GreasyCratez.
Fonts: Barlow Semi Condensed and Titillium Web (SIL Open Font License), DejaVu Serif (its own free licence), all in
`tools/fonts/`. DSP, skin and programs are original; not affiliated with or endorsed by any other maker.
