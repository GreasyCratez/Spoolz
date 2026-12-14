# Spoolz

Spoolz is a tape-replay keyboard for standalone Akai MPCs. Every key plays its own strip of tape: eight seconds of a
recorded note that starts a touch late, wobbles with the capstan, sags flat when you hold a big chord, and stops dead at
the end of the strip until you let the key go. A spring winds the strip back, and a key pressed again before its strip
is home plays on from wherever the tape has got to.

The tape frame holds three tracks side by side, and the STATION selector plays one of them or the blend between two.
Eight recordings can go on the tracks: flute, strings, cello, choir, brass, vibes, reed and organ. They are not
samples: every note on every strip is synthesised in Spoolz, in tape time, so speeding the tape up raises the pitch,
the vibrato and the formants together, the way real tape does.

![Spoolz, PANEL page](docs/skin-preview/Spoolz%20-%20PANEL%20(clean).png)

Listen: [docs/demo/spoolz-demo.mp3](docs/demo/spoolz-demo.mp3) (69 s, rendered with the plugin's own engine and
programs).

Not affiliated with or endorsed by the makers of any tape-replay keyboard.

**Status:** 0.1.0 (2026-12-14): built and tested offline 2026-12-14 (DSP tests pass, also under ASan/UBSan; skin
validator 0 errors from the skin; host_sim PASS on the native build). The MPC builds (armv7, aarch64) are not made yet.
Not installed on an MPC yet, not heard on one yet.

## Requirements

* An MPC with MPC OS 3.10.1 or later (MPC Live, One, X, Key 61, Key 37, Force and the like). Spoolz is an instrument,
  so it does not run on the MPC Sample.
* On the MPC, set **Preferences > Enhancements (Beta) > Enable Enhancements** and **External Plugin Support**.

## Install

1. Copy the folder `GreasyCratez - VST - Spoolz` into the folder `VST2 Plugins` at the root of an MPC drive.
2. Restart the MPC.
3. Make a plugin track (or a plugin program) and pick **GreasyCratez > Spoolz**.

To remove Spoolz, delete the folder.

## Playing it

* The 35 strips are the keys G2 to F5 (MIDI 43 to 77), as on the real machines. KEYS says what notes outside that range
  do: **Fold** plays the strip an octave or two inside the range, **Vari** plays the end strip with the tape running
  faster or slower (so a low note also lasts longer), **Real** leaves them silent.
* Hold a key for more than about 8 seconds and the note stops. That is the instrument. Let go and play it again.
* Pitch bend moves the motor (all notes, BEND RANGE up to 12 semitones; a faster tape also runs out sooner). The mod
  wheel adds wow. Channel aftertouch presses the pads harder (a little louder). The sustain pedal holds the pads down.

## The controls

| Control | What it does |
|---|---|
| STATION | Where the head block sits on the frame: A, A+B, B, B+C or C. Between two tracks both play, a little quieter and duller. |
| TRACK A / B / C | Which recording is on each track (the standard frame: A Strings, B Flute, C Choir). |
| TONE | The amplifier's treble: 1.2 kHz at the left to open (19 kHz) at the right. |
| PITCH | The motor speed knob: -100 to +100 cents. A faster motor plays higher and runs the strips out sooner. |
| VOLUME | Output level, -40 to +6 dB. |
| VELOCITY | How much the key velocity sets the level. The real keyboard has none: 0. |
| WOW | The flywheel's slow wobble (about 0.7 Hz and 0.3 Hz), up to about 10 cents. |
| FLUTTER | The capstan's fast flutter, plus each strip's own pinch roller. |
| WEAR | Worn tape: duller, and drop-outs that sit in the same places on a strip every time you play it. |
| HISS | Tape noise from every strip that is moving past the heads. |
| START | How slowly the pinch roller gets the tape up to speed: a pitch scoop and a soft onset (shows the fade-in time). |
| RETURN | How fast the spring winds a strip home: 1x (as slow as it played) to 10x. |
| RELEASE | How slowly the pressure pad lifts off the head (shows the time). |
| KEYS | Fold, Vari or Real (above). |
| DRIFT | The motor's speed wandering over seconds. |
| SAG | The motor dragging flat when many pads press tape onto the capstan. |
| BLEED | On a single track, a little of the neighbouring track leaks in at the head. |
| MECH | The key's clack, the pressure pad's thump and the clunk when a strip hits its end. |
| TAPE | Seconds of tape on every strip, 2 to 16 (stock: 8). |
| BEND RANGE | How far the pitch wheel moves the motor, off to 12 semitones (default 2). |
| WIDTH | Strips spread across the stereo field, low keys left (the real machine is mono: 0). |

24 programs: Field Flutes (the default), Violin Frame, Eight Voices, Low Cello, Brass Section, Motor Vibes, Clarinet
Reel, Chapel Pipes, Flute & Strings, Strings & Brass, Choir & Flute, Worn Out Flute, Basement Tape, Varispeed Choir,
Hand on Flywheel, Short Tape, Fresh Frame, Pressed Organ, Lullaby Vibes, Long Tape Strings, and four Bent programs
(Weak Spring, Hand Crank, Splice Stutter, Magnet Head). Picking a program moves the knobs on the screen to its values.

## Pages and Q-Links

Touch a control to put its Q-Link bank on the four Q-Link knobs. Each bank is one column of the screen, top to bottom.

| Page | Banks (each bank one column, top to bottom) |
|---|---|
| PANEL | Station, Track A, Track B, Track C · Tone, Pitch, Volume, Velocity · Wow, Flutter, Wear, Hiss · Start, Return, Release, Keys |
| TAPE | Drift, Sag, Bleed, Mech · Tape, Bend Range, Width |
| BENT | Capstan, Spring, Stretch, Splice · Azimuth, Magnet, Motor, Bend |

In Program mode the Q-Links hold Volume, Tone, Pitch, Station · Wow, Flutter, Drift, Sag · Wear, Hiss, Start,
Return · Release, Mech, Bleed, Width.

## What works, what does not

* Works (tested on the computer, `tests/dsp_test.cpp`): every recording sounds at its pitch within 20 cents (strings an
  octave up, cello an octave down, double bass on the bottom five keys, the choir's men an octave down on the top
  keys); a strip stops at 8.00 s and is digital silence after it until the key comes up; the spring winds it home at
  the RETURN speed; a key pressed again mid-return starts mid-note and runs out early by the right amount; START
  scoops the pitch; SAG pulls the motor more than 2 % flat under a 12-note chord; PITCH +100 cents runs the strips out
  at 7.55 s; A+B mixes both tracks; BLEED lets the neighbour in; Fold, Vari and Real; WEAR drop-outs; sustain; voice
  stealing at 16 voices; every BENT bend; Bend Off bit-identical whatever the bends say; every program finite, under
  full scale, not silent and balanced left to right within 2.5 dB; in tune and stopping at 8 s at 44.1 and 96 kHz; 25 s
  of random settings and MIDI with no NaN or overs. host_sim PASS on the native build.
* Not like the real machines: the recordings are synthesised, not taped players; the tape is 16 voices deep, not 35;
  RETURN, START and the exact wow and flutter are our reading (no source gives them, see `docs/DESIGN.md`).

## CPU

About 7 % of one PC core with 16 keys held on the busiest station (two full tracks each, flute and organ), 10 s of
stereo in 0.65 to 0.69 s; a single chord is far less. Not measured on the MPC yet.

## BENT

The console's electronics after a circuit bender got to it (REV GC-85). Bend down = stock, bit for bit.

| Bend | What it does |
|---|---|
| Capstan | A pot on the capstan motor's speed: it hunts and drags hard under chords. |
| Spring | Tired return springs: strips stop short of home, so the next note starts part-way in, with a click. |
| Stretch | Stretched tape: every strip sags flat and crinkles towards its end. |
| Splice | Bad splices: the tape skips back at each splice and stutters. |
| Azimuth | The head knocked off azimuth: a comb, a dull top and more crosstalk from the next track. |
| Magnet | A magnetised head: every play erases its strip a little more (it stays erased while the plugin is loaded). |
| Motor | The motor swapped: AC (stock), DC (ripple and more drift), Crank (a hand on the flywheel). |

## Look

Our own design: a warm ivory panel between walnut end cheeks, dark-brown engraved lettering, fluted bakelite knobs
with chrome caps, a chicken-head STATION selector, push-tabs for the tracks, a window onto hanging tape strips, the
wordmark "spoolz" with tape reels for its o's, and the 35-key keyboard printed along the bottom. One accent colour,
burnt orange, for whatever is selected.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez).

## Licence

MIT, Copyright (c) 2026 GreasyCratez. Fonts: OFL (`tools/fonts/`). All DSP is original and nothing is sampled.

## Changes

* **0.1.0** (2026-12-14): first build, not released yet.
