# Spoolz: design notes

uid `Spol`, slug `spoolz`. 0.2.0 is a rewrite; it shares only the name, the uid and some of the motor model with 0.1.0.

## Why

0.1.0 synthesised its eight sounds, and they did not convince. The real machine is a sample player with a very
particular transport, so 0.2.0 is one: real recordings on tape, and a transport modelled strip by strip. The second aim
is the player's own sounds: the original needed 35 recordings per tape; here one is enough.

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

## A tape (src/sp_tape.h)

- 24 kHz, 16 bit, mono, up to 8 seconds, one strip for every third key: 12 strips for 35 keys. The engine bends a strip
  by a semitone at most. About 4.6 MB a tape, three tapes in memory.
- **Finding the pitch**: McLeod's method on several windows, with interpolated peak heights so that notes above 1 kHz
  are not heard an octave low. The median wins; with too little agreement there is no
  pitch, and a note name in the file name, or else C4, is the guess.
- **Tape Speed** is a windowed-sinc resample. **Same Length** is a phase vocoder with locked peaks, then a resample.
  **Keep Voice** moves the spectral envelope back to where it was. All three land within a few cents.
- **Loops** are searched where the note is steady and crossfaded; plucks (they decay) are played once.
- **Print colour**: level, a little saturation, tape top end.
- A folder: every file is listened to. If most have a pitch, each key takes the nearest file. If not, one file a key,
  from the lowest key up, unpitched.
- The factory tapes go through the same code (`tools/print_tape.cpp`, `tools/make_tapes.py`).

## The machine (src/sp_engine.h)

| Machine | Spoolz |
|---|---|
| A strip per key, 8 s, stops dead | One reel state per key; Length 2 to 8 s, or Endless (loops). |
| Spring return | The strip winds back at Return. A key pressed mid-return plays from where the strip is. |
| Pinch roller, start lag | Start: the speed rises to nominal while the pad comes down. |
| Motor drags under chords | Sag, per key that is down, with the flywheel's slow recovery. |
| Wow, flutter, drift | Two slow and two fast sines, noise, a slow random walk, and each key's own pinch flutter. |
| Heads between two tracks | Both tracks, duller; Blend leans. |
| Crosstalk | Bleed: the neighbouring track, quiet and dull. |
| Worn tape | Wear: head loss, and drop-outs seeded by key and place, so a strip drops out at the same spot every time. |
| Clunks | Mechanics: key, pad, the end of the tape. |

No source gives numbers for sag, start lag, return speed or the wow rates: those are our reading.

BENT: Capstan (the motor hunts), Spring (does not pull home), Stretch (sags towards the end), Splice (joins that jump),
Azimuth (a comb), Magnet (each pass wipes a little; Bend on Stock restores it), Motor (mains, battery, crank).

## Threads

Host threads only mark work. A worker reads files, listens and prints, then hands a finished tape to the audio thread
through `pending_ -> incoming_ -> playing_ -> retired_`; the audio thread never allocates, locks or frees. A key that is
down keeps its old tape until it is let go.

## Face

White painted cabinet, brushed silver plates with black engraving, black knobs with spun silver tops, a black pointer
knob for the Station, a red jewel. CONSOLE has the lid off. `tools/panel_geom.py` holds every position; the print, the
Blender bake and the skin read it. The keys and tapes on CONSOLE are 35 display parameters (0 at rest, 1 to 20 the place
of the tape), reported about 12 times a second and at most 8 a block.
