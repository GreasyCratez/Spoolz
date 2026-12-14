# Spoolz: design notes

The name Spoolz is our proposal and is not confirmed yet. uid `Spol`, BENT rev GC-85.

## Why this instrument

Gap check, 2026-12-14: OpenMPC (open-mpc/mpc-vst-plugins @346b868, 524 plugins), SampleMods (@ede2607) and the
Z-Series list (@a9bae01) have no tape-replay keyboard. The nearest are ROMplers with choir and string patches, a FOF
choir synth and a few presets called "Tape Flute" or "Tape Choir". None of them models what makes the instrument: a
strip of tape per key, the hard stop at the end of the strip, the spring return, the start lag, the motor dragging
under chords, and three tracks on one frame. Our own tape plugins (GenLoss, Tapewormz, Warpz) are effects.

A capture (a Tone3000 or NAM model) can't hold an instrument like this: the sound depends on how long each key has
been held, where its strip is, and how many other keys are down.

## Sources

* outofphase.fr, a teardown of a tape-replay keyboard: 8 s per recording, three tracks A/B/C, a station between two tracks plays
  both, a felt pressure pad presses the tape onto the capstan through a pinch roller, a spring pulls the tape back on
  release, the key must come up after the tape runs out.
* normleete.co.uk, "How it works": about 6 ft of 3/8" tape per key at 7.5 ips, 35 heads, flywheel and belt drive.
* Wikipedia, the article on the best-known tape-replay keyboard: 35 notes G2 to F5; wow and flutter make every play differ; many keys down drag the motor
  flat; the flute is two players (alto and concert); three violins; the cello's bottom notes are a double bass; the
  choir is four men and four women, with the men an octave down on the top notes.
* Sound On Sound Q&A: about 8 s, silent until release; a weak return spring makes playback start part-way, with a
  click.
* A post on a software maker's forum (a user's claim, not a spec): a key pressed again before its strip is home plays from there.

The brand names in these sources stay out of the plugin, its skin and its presets.

## What the machine does, and what we did

| Machine | Spoolz |
|---|---|
| A strip per key, 8 s, stops dead | 128 strip states; TAPE 2 to 16 s (stock 8); each strip's recording ends 0.12 to 0.57 s before the strip (per key), so the last note fades on tape before the clunk. Digital silence after. |
| Spring return | The strip winds back at RETURN × play speed. A key pressed mid-return plays from where the strip is. |
| Pinch roller, start lag | START: the tape speed rises from 92 % (at full) with a time constant of 5 to 45 ms, plus a pad fade-in of 2 to 27 ms. |
| Pressure pad lifts | RELEASE: 5 to 305 ms fade, squared taper. |
| Motor drags under chords | SAG: 0.25 % × amount per engaged pad, rising in 0.25 s and recovering in 0.6 s. |
| Wow, flutter, drift | Two slow sines (0.7 and 0.31 Hz, up to ±0.6 %), two fast ones (7.3 and 11.9 Hz plus noise, up to ±0.25 %), each pad's own pinch flutter, and a slow random drift (±0.5 %). |
| Stations | A, A+B, B, B+C, C. A mix plays both tracks at 0.62 each, with a duller head. |
| Crosstalk | BLEED: a cheap copy of the neighbouring track at 0.12 × amount. |
| Worn tape | WEAR: head loss and drop-outs placed per 40 ms of tape, so the same strip drops out in the same places every play. |
| 35 keys | KEYS: Fold, Vari (the end strip at another speed) or Real (silent). |

Values no source gives, and so **our reading**: RETURN (1 to 10 ×, default 5.5 ×), the start lag, the size and speed
of SAG, the wow and flutter rates and depths, the recordings' tuning spread (±4 cents per key) and level spread
(±1.2 dB per key).

## The recordings

All eight are synthesised in tape time: oscillator phases advance by the tape speed and filter cutoffs scale with it,
so a faster tape raises the pitch, the vibrato and the formants together, as a real tape does.

* Flute: alto below C4 (+7 cents), concert above (−2 cents); three harmonics, breath and a chiff.
* Strings: an octave up, three detuned saws, body formants at 290, 1050 and 2900 Hz.
* Cello: an octave down; double bass below C3.
* Choir: "ah" formants at 760, 1180 and 2750 Hz; women thinner on low keys; the men an octave down from G#4 up.
* Brass: a 35-cent scoop and a filter that opens with the envelope.
* Vibes: partials at 1, 3.98 and 9.94 with their own decays, and the motor tremolo (5.1 to 5.6 Hz).
* Reed: a filtered square. Organ: four harmonics and a key chiff.

No commercial sample library was used, sampled or measured.

## BENT (REV GC-85)

Eight bends, appended after the stock parameters, all 0 (Off) by default, each with its own random generator. With
Bend Off the output is bit-identical to stock whatever the other bends say (tested).

| Bend | What we change |
|---|---|
| Capstan | Speed hunting and much harder sag. |
| Spring | The strip stops short of home, so the next play starts part-way in. |
| Stretch | Strips sag flat and crinkle towards their end. |
| Splice | Jump-backs at splices along the strip. |
| Azimuth | A short comb (128 samples), a dull top and more bleed. |
| Magnet | Every play erases its strip a little more, until the plugin reloads (or Magnet goes to 0). |
| Motor | AC (stock), DC (ripple, more drift), Crank (a hand on the flywheel). |
| Bend | The master switch. |

## Levels (house rule)

Every program renders finite, under full scale, not silent, and left and right within 2.5 dB of each other: RMS
−21 to −27 dBFS, peaks −5 to −11 dBFS on the test chord. The output runs through a DC block and a soft ceiling
(linear to 0.7, bending towards 0.98).

## CPU

16 voices, control rate every 32 samples with linear ramps, polyBLEP oscillators, a polynomial sine, and one sin/cos
pair for the harmonic recordings. Anti-denormal noise and clamps keep released voices cheap.

16 keys held on A+B (two full recordings each, organ and flute): 10 s of stereo in 0.65 to 0.69 s on one 2.1 GHz Xeon
core, about 7 %. host_sim on the native build: about 0.6 % per block. Not measured on the MPC yet.

## Builds

The MPC builds (armv7, aarch64) use the SDK's Zig toolchain, which `tools/build.py` installs into
`.sdk-tools/zigenv`. On this build machine that install waits on the user's yes, so only the native build and the
offline tests have run.

## Face

PANEL (the console), TAPE (the transport) and BENT (the bent board). Ivory and walnut, bakelite knobs, one burnt
orange accent; BENT drawn by `tools/bent_board.py` with `tools/bent_spec.py`. Previews in `docs/skin-preview/`.
