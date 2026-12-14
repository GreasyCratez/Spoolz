// spool_engine.h - Spoolz DSP: a tape-replay keyboard. Every key owns a strip of tape with a recording of one note on it;
// pressing the key pushes the strip against a turning capstan and past a playback head, releasing it lets a spring pull
// the strip back. A strip runs for 8 seconds and then stops dead until the key comes up.
//
// SPDX-License-Identifier: MIT
//
// Header-only and free of the plugin framework so tests/dsp_test.cpp and tests/render_demo.cpp drive it directly.
// Nothing here is sampled: every "recording" on the tape frame is synthesised here, note by note, as a function of time
// on the tape (so speeding the tape up raises the pitch, the vibrato and the formants together, the way a real tape
// does). Every time constant no source gives is our reading and is listed in docs/DESIGN.md.
//
// What the machine does, and where it is here:
//   * 35 keys, G2..F5, one tape strip each (Keys: what MIDI notes outside that range do).
//   * A frame of three tracks A / B / C side by side on every strip; the head block sits on one track or between two
//     (Station: A, A+B, B, B+C, C). Between two tracks both play, quieter and duller. On one track, a little of the
//     neighbouring track leaks in (Bleed).
//   * One motor and flywheel turn the capstan for every key: Pitch (the speed knob), Wow and Flutter (the flywheel and
//     the capstan), Drift (the motor wandering), Sag (the motor drags flat when many pads press tape onto it).
//   * Each strip has its own pinch roller (a little flutter of its own), takes a moment to get up to speed (Start),
//     stops dead at the end of its tape (Tape: 8 s), and is wound back by its spring (Return). Re-pressing a key before
//     its strip is home plays from wherever the strip has got to.
//   * Worn tape (Wear): duller, and drop-outs that sit at the same place on each strip every time you play it. Hiss.
//   * Mech: the key, the pad and the tape-end clunk.
//
// Signal path, per voice (a key that is down or still fading):
//   recording (1 or 2 tracks, synthesised in tape time) -> head loss (one-pole x2, Wear and the station) -> drop-outs
//   -> pad (Start / Release) -> velocity -> pan (Width)
// then all voices + hiss + mech -> [BENT: azimuth comb] -> Tone (2-pole low-pass) -> DC block -> soft ceiling -> Volume.
//
// CPU: every envelope, filter coefficient and speed is worked out once per 32 samples (kCtl) and ramped; the audio rate
// does oscillators (polyBLEP), state-variable filters and a noise source. 16 voices.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace spe {

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;
constexpr int kLowKey = 43;         // G2
constexpr int kHighKey = 77;        // F5: 35 keys
constexpr int kMaxVoices = 16;
constexpr int kCtl = 32;            // control-rate block
constexpr int kNumSoundsE = 8;      // Flute, Strings, Cello, Choir, Brass, Vibes, Reed, Organ (== spz::Sound)
constexpr int kMaxOsc = 4;
constexpr int kMaxMech = 12;
constexpr int kAzLen = 128;         // azimuth comb delay (power of two), 0.6 ms at 192 kHz fits

// ----------------------------------------------------------------------------------------------------------------
// Small helpers
// ----------------------------------------------------------------------------------------------------------------
inline uint32_t hash32(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}
// Deterministic 0..1 from three integers (per key / sound / purpose seeds: the same strip is the same every time).
inline float hashUnit(uint32_t a, uint32_t b, uint32_t c)
{
    return (float)(hash32(a * 0x9E3779B1U ^ hash32(b + 0x632BE5ABU) ^ hash32(c * 0x85EBCA77U + 0x1234567U)) >> 8) * (1.0f / 16777216.0f);
}
inline float hashBip(uint32_t a, uint32_t b, uint32_t c) { return hashUnit(a, b, c) * 2.0f - 1.0f; }

struct Rng
{
    uint32_t s = 0x12345678U;
    void seed(uint32_t v) { s = hash32(v) | 1U; }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
    float bip() { return uni() * 2.0f - 1.0f; }
};

// sin(2 pi x) for x in turns, any x: a 9th-order odd polynomial on [-0.25, 0.25] after folding (error < 1e-6).
inline float sinTurn(float x)
{
    const float y0 = x + 0.5f;
    int iy = (int)y0;
    if (y0 < 0.0f && (float)iy != y0) --iy;    // floor without a libm call (armv7 has no rounding instruction)
    x -= (float)iy;                            // -0.5 .. 0.5
    if (x > 0.25f) x = 0.5f - x;
    else if (x < -0.25f) x = -0.5f - x;
    const float t = x * kTwoPi, t2 = t * t;
    return t * (1.0f + t2 * (-1.6666667e-1f + t2 * (8.3333333e-3f + t2 * (-1.9841270e-4f + t2 * 2.7557319e-6f))));
}

inline float polyBlep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

inline float dbToGain(float db) { return std::pow(10.0f, db * 0.05f); }
inline float centsToRatio(float c) { return std::exp2(c * (1.0f / 1200.0f)); }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Topology-preserving state-variable filter (Simper). Coefficients set at control rate.
struct Svf
{
    float ic1 = 0.0f, ic2 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f;
    void set(float hz, float q, float fs)
    {
        const float f = clampf(hz, 10.0f, 0.45f * fs);
        const float g = std::tan(kPi * f / fs);
        k = 1.0f / std::max(q, 0.1f);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void clear() { ic1 = ic2 = 0.0f; }
    // returns band-pass, writes low-pass
    float tick(float v0, float& lp)
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        lp = v2;
        return v1;
    }
};

// ----------------------------------------------------------------------------------------------------------------
// Settings: the plain parameter values, already decoded (see spool_programs.h toSettings).
// ----------------------------------------------------------------------------------------------------------------
struct Settings
{
    float volumeDb = -3.0f;
    float pitchCents = 0.0f;
    float tone = 72.0f;                 // 0..100
    int station = 2;                    // A, A+B, B, B+C, C
    int track[3] = { 1, 0, 3 };         // sounds on tracks A, B, C
    float wow = 25, flutter = 20, drift = 15, sag = 40, wear = 20, hiss = 25;
    float start = 30, ret = 50, release = 20, mech = 25, bleed = 12;
    float length = 8.0f;                // seconds
    int keys = 0;                       // Fold, Vari, Real
    float velocity = 0.0f;
    float bendRange = 2.0f;             // semitones
    float width = 25.0f;
    bool bend = false;
    float bCapstan = 0, bSpring = 0, bStretch = 0, bSplice = 0, bAzimuth = 0, bMagnet = 0;
    int bMotor = 0;                     // AC, DC, Crank
};

// ----------------------------------------------------------------------------------------------------------------
// One recording on the frame: a voice model, set up per key at note-on, then run in tape time.
// ----------------------------------------------------------------------------------------------------------------
struct Osc
{
    int shape = 0;            // 0 sine, 1 saw (polyBLEP), 2 square (polyBLEP)
    float ratio = 1.0f;       // to the note
    float level = 0.0f;
    float decay = 0.0f;       // seconds (0 = sustained): a struck partial
    float vibRate = 5.0f, vibDepth = 0.0f, vibPhase = 0.0f;   // depth as a frequency ratio (0.005 = 0.5 %)
    float phase = 0.0f;
    float inc = 0.0f, incStep = 0.0f;
    float lvl = 0.0f, lvlStep = 0.0f;
};

struct Formant { float hz = 1000.0f, q = 2.0f, gain = 0.0f; };

struct Recording
{
    int sound = 0;
    float f0 = 220.0f;        // the note as recorded, Hz
    float gain = 1.0f;
    int nOsc = 0;
    Osc osc[kMaxOsc];
    // noise (breath / bow)
    float noise = 0.0f, noiseHz = 1000.0f, noiseQ = 1.0f;
    float chiff = 0.0f, chiffHz = 2000.0f, chiffTau = 0.03f;
    Svf noiseBp;
    float nLvl = 0.0f, nLvlStep = 0.0f;
    // main low-pass
    float lpHz = 8000.0f, lpQ = 0.7f, lpEnvAmt = 0.0f;    // lpEnvAmt: brass, brighter as it speaks
    Svf lp;
    // formants (body resonances, vowel)
    int nForm = 0;
    Formant form[3];
    Svf fsv[3];
    float formDry = 1.0f;
    // envelope (in tape time)
    float attack = 0.05f;     // seconds
    float endAt = 7.8f;       // where the player stopped, seconds into the strip
    float endTau = 0.12f;
    float swellRate = 0.2f, swellDepth = 0.05f, swellPhase = 0.0f;
    float scoopCents = 0.0f, scoopTau = 0.05f;
    float trem = 0.0f, tremRate = 5.3f;                    // vibes: the fan motor in the recording
    float vibDelay = 0.4f;    // vibrato comes in after this
    float amp = 0.0f, ampStep = 0.0f;
    bool lite = false;        // bleed: the first oscillator and the low-pass only
    bool harm = false;        // oscillators are sines at 1, 2, 3, 4 x one shared phase: worked out from one sin/cos pair
    float anti = 1e-12f;      // a tiny Nyquist-rate signal keeps the filters out of denormals when the take is silent
    Rng rng;
};

// Builds the recording of `sound` on physical key `key` (43..77), track index `trk` (0..2), tape length L.
// Every number here is our reading of how such an ensemble plays and how a tape-replay frame was recorded
// (docs/DESIGN.md "the recordings").
inline void buildRecording(Recording& r, int sound, int key, int trk, float L, bool lite)
{
    r = Recording();
    r.sound = sound;
    r.lite = lite;
    const uint32_t k = (uint32_t)key, s = (uint32_t)sound + 11U * (uint32_t)trk;
    r.rng.seed(k * 131U + s * 7919U + 17U);
    // each key was a separate take: its own small tuning error, level and length
    const float tuneCents = 4.0f * hashBip(k, s, 1);
    float note = (float)key;
    float extraCents = 0.0f;
    const float lvlDb = 1.2f * hashBip(k, s, 2);
    r.endAt = L - (0.12f + 0.45f * hashUnit(k, s, 3));
    r.swellPhase = hashUnit(k, s, 4);
    r.swellRate = 0.12f + 0.2f * hashUnit(k, s, 5);
    const float vibR = hashUnit(k, s, 6), vibP = hashUnit(k, s, 7);
    const float rel = (float)(key - kLowKey) / (float)(kHighKey - kLowKey);   // 0 low .. 1 high key
    float g = 1.0f;

    auto addOsc = [&](int shape, float ratio, float level, float vrate, float vdepth, float vphase, float decay) {
        if (r.nOsc >= kMaxOsc) return;
        Osc& o = r.osc[r.nOsc++];
        o.shape = shape; o.ratio = ratio; o.level = level; o.vibRate = vrate; o.vibDepth = vdepth; o.vibPhase = vphase;
        o.decay = decay;
        o.phase = hashUnit(k, s, 20U + (uint32_t)r.nOsc);
    };
    auto setForm = [&](int i, float hz, float q, float gain) { r.form[i].hz = hz; r.form[i].q = q; r.form[i].gain = gain; r.nForm = std::max(r.nForm, i + 1); };

    switch (sound)
    {
        case 0:   // Flute: alto flute below C4, concert flute from C4 up; the two were tuned to each other, near enough
        {
            const bool alto = key < 60;
            extraCents = alto ? 7.0f : -2.0f;      // our reading of "chords tune oddly" across the join
            addOsc(0, 1.0f, 1.0f, 4.8f + 0.8f * vibR, 0.0035f, vibP, 0.0f);
            addOsc(0, 2.0f, alto ? 0.22f : 0.14f, 4.8f + 0.8f * vibR, 0.0035f, vibP, 0.0f);
            addOsc(0, 3.0f, alto ? 0.07f : 0.045f, 4.8f + 0.8f * vibR, 0.0035f, vibP, 0.0f);
            r.noise = alto ? 0.10f : 0.07f; r.noiseQ = 1.4f;
            r.chiff = 0.35f; r.chiffTau = 0.035f;
            r.lpHz = 7000.0f; r.attack = 0.07f; r.vibDelay = 0.45f;
            r.swellDepth = 0.06f;
            g = 0.9f;
            break;
        }
        case 1:   // Strings: three violins, sounding an octave above the key (G3..F6)
        {
            note += 12.0f;
            for (int i = 0; i < 3; ++i)
            {
                const float det = centsToRatio(5.5f * hashBip(k, s, 30U + (uint32_t)i));
                addOsc(1, det, 0.42f, 5.3f + 1.1f * hashUnit(k, s, 33U + (uint32_t)i), 0.0045f, hashUnit(k, s, 36U + (uint32_t)i), 0.0f);
            }
            r.noise = 0.035f; r.noiseQ = 0.9f;            // bow
            r.lpHz = 7500.0f; r.lpQ = 0.6f;
            setForm(0, 290.0f, 2.5f, 0.7f);                // the body: air, wood and bridge hills (our reading)
            setForm(1, 1050.0f, 2.2f, 0.55f);
            setForm(2, 2900.0f, 1.6f, 0.65f);
            r.formDry = 0.45f;
            r.attack = 0.16f; r.vibDelay = 0.25f; r.swellDepth = 0.08f;
            g = 0.95f;
            break;
        }
        case 2:   // Cello, an octave below the key; the lowest five keys were taken on a double bass
        {
            note -= 12.0f;
            const bool bass = key < kLowKey + 5;
            for (int i = 0; i < 2; ++i)
            {
                const float det = centsToRatio(3.5f * hashBip(k, s, 30U + (uint32_t)i));
                addOsc(1, det, 0.55f, (bass ? 4.2f : 4.8f) + 0.8f * hashUnit(k, s, 33U + (uint32_t)i), bass ? 0.0025f : 0.004f,
                       hashUnit(k, s, 36U + (uint32_t)i), 0.0f);
            }
            r.noise = 0.03f; r.noiseQ = 0.8f;
            r.lpHz = bass ? 2600.0f : 4200.0f; r.lpQ = 0.6f;
            setForm(0, bass ? 110.0f : 200.0f, 2.2f, 0.8f);
            setForm(1, bass ? 520.0f : 640.0f, 2.0f, 0.5f);
            setForm(2, bass ? 1300.0f : 1700.0f, 1.6f, 0.4f);
            r.formDry = 0.5f;
            r.attack = bass ? 0.11f : 0.14f; r.vibDelay = 0.35f; r.swellDepth = 0.07f;
            g = 1.05f;
            break;
        }
        case 3:   // Choir: four men and four women on "ah"; the men drop an octave on the top keys
        {
            const bool menDown = key >= 68;            // above G#4 the men take it an octave down
            const float womenLvl = 0.25f + 0.75f * clampf((float)(key - kLowKey) / 10.0f, 0.0f, 1.0f);   // thin on the bottom keys
            for (int i = 0; i < 2; ++i)
            {
                const float det = centsToRatio(7.0f * hashBip(k, s, 30U + (uint32_t)i));
                addOsc(1, (menDown ? 0.5f : 1.0f) * det, 0.36f, 4.6f + 0.9f * hashUnit(k, s, 33U + (uint32_t)i), 0.004f,
                       hashUnit(k, s, 36U + (uint32_t)i), 0.0f);
            }
            for (int i = 2; i < 4; ++i)
            {
                const float det = centsToRatio(7.0f * hashBip(k, s, 30U + (uint32_t)i));
                addOsc(1, det, 0.36f * womenLvl, 5.2f + 0.9f * hashUnit(k, s, 33U + (uint32_t)i), 0.0055f, hashUnit(k, s, 36U + (uint32_t)i), 0.0f);
            }
            r.noise = 0.025f; r.noiseQ = 0.7f;
            r.lpHz = 3400.0f; r.lpQ = 0.55f;              // the glottal tilt
            setForm(0, 760.0f, 4.5f, 1.0f);                // "ah"
            setForm(1, 1180.0f, 5.0f, 0.75f);
            setForm(2, 2750.0f, 6.0f, 0.45f);
            r.formDry = 0.12f;
            r.attack = 0.22f; r.vibDelay = 0.2f; r.swellDepth = 0.09f;
            g = 1.25f;
            break;
        }
        case 4:   // Brass: a small section, trombone and trumpet in unison; each note speaks with a little scoop
        {
            addOsc(1, centsToRatio(3.0f * hashBip(k, s, 30)), 0.55f, 5.0f + 0.6f * vibR, 0.0025f, vibP, 0.0f);
            addOsc(1, centsToRatio(-3.0f * hashBip(k, s, 31)), 0.5f, 5.4f + 0.6f * vibR, 0.0025f, 1.0f - vibP, 0.0f);
            r.noise = 0.02f; r.noiseQ = 0.8f;
            r.lpHz = 900.0f + 1400.0f * rel; r.lpQ = 0.9f; r.lpEnvAmt = 3.2f;
            setForm(0, 1150.0f, 2.0f, 0.6f);
            r.formDry = 0.8f;
            r.attack = 0.06f; r.scoopCents = 35.0f; r.scoopTau = 0.045f; r.vibDelay = 0.7f; r.swellDepth = 0.05f;
            g = 1.0f;
            break;
        }
        case 5:   // Vibes: struck bars (partials at 1 : 4 : 10) with the fan motor turning, then decaying
        {
            const float dec = 4.2f - 2.6f * rel;
            addOsc(0, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, dec);
            addOsc(0, 3.98f, 0.28f, 0.0f, 0.0f, 0.0f, dec * 0.22f);
            addOsc(0, 9.94f, 0.10f, 0.0f, 0.0f, 0.0f, dec * 0.07f);
            r.chiff = 0.25f; r.chiffTau = 0.006f; r.noiseQ = 1.2f;   // the mallet
            r.lpHz = 9000.0f;
            r.attack = 0.002f; r.trem = 0.45f; r.tremRate = 5.1f + 0.5f * vibR; r.swellDepth = 0.0f;
            r.endAt = L - 0.08f;
            g = 0.85f;
            break;
        }
        case 6:   // Reed: a clarinet, all odd harmonics, low and woody
        {
            addOsc(2, 1.0f, 0.7f, 4.9f + 0.6f * vibR, 0.0018f, vibP, 0.0f);
            r.noise = 0.04f; r.noiseQ = 1.0f;
            r.lpHz = 1500.0f + 2000.0f * rel; r.lpQ = 0.8f;
            setForm(0, 1500.0f, 3.0f, 0.4f);
            r.formDry = 0.9f;
            r.attack = 0.05f; r.chiff = 0.12f; r.chiffTau = 0.02f; r.vibDelay = 0.8f; r.swellDepth = 0.05f;
            g = 0.95f;
            break;
        }
        default:  // Organ: a small pipe organ, flue stops, with the pipes' chiff and no vibrato
        {
            addOsc(0, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
            addOsc(0, 2.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f);
            addOsc(0, 3.0f, 0.22f, 0.0f, 0.0f, 0.0f, 0.0f);
            addOsc(0, 4.0f, 0.16f, 0.0f, 0.0f, 0.0f, 0.0f);
            r.noise = 0.012f; r.noiseQ = 1.5f;
            r.chiff = 0.3f; r.chiffTau = 0.05f;
            r.lpHz = 6500.0f;
            r.attack = 0.04f; r.swellDepth = 0.0f;
            g = 0.75f;
            break;
        }
    }
    r.harm = sound == 0 || sound == 7;
    r.f0 = 440.0f * std::exp2((note - 69.0f) / 12.0f) * centsToRatio(tuneCents + extraCents);
    r.noiseHz = r.f0 * (sound == 0 ? 2.0f : 4.0f);
    r.chiffHz = r.f0 * (sound == 5 ? 12.0f : 3.0f);
    r.gain = g * dbToGain(lvlDb);
    r.endAt = std::max(r.endAt, 0.5f);
}

// ----------------------------------------------------------------------------------------------------------------
// Strips, voices, mech
// ----------------------------------------------------------------------------------------------------------------
enum StripState { kIdle = 0, kEngaged, kReturning };

struct Strip
{
    int state = kIdle;
    float pos = 0.0f;         // seconds of tape from the head
    float erase = 0.0f;       // BENT Magnet: how much of this strip a magnetised head has wiped (0..0.85)
};

struct Voice
{
    bool active = false;
    int note = 0;             // MIDI note (and strip index)
    int key = 60;             // the physical strip's key (43..77)
    float ratio = 1.0f;       // Vari: tape speed for keys off the end
    bool held = false;        // key (or sustain) down
    bool keyDown = false;
    bool ranOut = false;
    float pad = 0.0f, padStep = 0.0f;     // pad contact 0..1, ramped
    float padTarget = 1.0f;
    float age = 0.0f;         // seconds since the pad went down
    float lagA0 = 0.0f;
    float velGain = 1.0f;
    float panL = 0.7071f, panR = 0.7071f;
    int nRec = 0;
    Recording rec[2];
    float recGain[2] = { 1.0f, 0.0f };
    float pinchPhase = 0.0f, pinchRate = 3.0f, pinchDepth = 0.0f;
    float speed = 1.0f, speedStep = 0.0f;  // tape speed, ramped
    float headA = 0.0f, headSt1 = 0.0f, headSt2 = 0.0f;   // head loss: one-pole x2
    float drop = 1.0f, dropStep = 0.0f;
    float stopG = 1.0f;       // the tape-end stop
    // BENT
    int spliceHits = 0;
    float spliceAt[2] = { 3.0f, 6.0f };
    float crinkPhase = 0.0f;
    uint64_t startOrder = 0;
};

struct Mech
{
    bool on = false;
    int type = 0;             // 0 key down (click + pad thump), 1 key up (click), 2 tape end (clunk), 3 splice tick
    float t = 0.0f;           // seconds since
    float gain = 0.0f;
    float pan = 0.5f;
    float ph = 0.0f;
    float hz = 90.0f;
    float lpz = 0.0f;
    float clickEnv = 1.0f, bodyEnv = 1.0f, clickK = 0.0f, bodyK = 0.0f;
};

// ----------------------------------------------------------------------------------------------------------------
// The engine
// ----------------------------------------------------------------------------------------------------------------
class Engine
{
public:
    void prepare(float sampleRate)
    {
        fs_ = sampleRate > 1000.0f ? sampleRate : 48000.0f;
        dt_ = 1.0f / fs_;
        ctlDt_ = (float)kCtl / fs_;
        reset();
    }

    // Clears every voice and strip; leaves the BENT magnet erase alone (it is the tape's, not the voices').
    void reset()
    {
        for (auto& v : voices_) v = Voice();
        for (auto& st : strips_) { st.state = kIdle; st.pos = 0.0f; }
        for (auto& m : mech_) m = Mech();
        ctlLeft_ = 0;
        motorT_ = 0.0;
        wowPh_ = 0.0f; wowPh2_ = 0.33f; flPh1_ = 0.0f; flPh2_ = 0.5f; flNoise_ = 0.0f;
        driftCur_ = 0.0f; driftTarget_ = 0.0f; driftTimer_ = 0.0f;
        sagCur_ = 0.0f;
        bendCur_ = 1.0f;
        motor_ = 1.0f;
        huntPh_ = 0.0f; ripplePh_ = 0.0f; crankPh_ = 0.0f; crankRate_ = 0.75f; crankDepth_ = 0.02f;
        hissG_ = 0.0f; hissStep_ = 0.0f; hissHp_ = 0.0f; hissLp_ = 0.0f;
        tone_[0].clear(); tone_[1].clear();
        dcX_[0] = dcX_[1] = dcY_[0] = dcY_[1] = 0.0f;
        std::memset(az_, 0, sizeof az_);
        azW_ = 0;
        noise_.seed(0xC0FFEEU);
        bentRng_.seed(0xBE17U);
        mechRng_.seed(0x3EC4U);
        pitchWheel_ = 0.0f; modWheel_ = 0.0f; pressure_ = 0.0f; pressCur_ = 0.0f;
        sustain_ = false;
        order_ = 0;
        volCur_ = -1.0f;
    }

    void clearMagnet() { for (auto& st : strips_) st.erase = 0.0f; }

    void set(const Settings& s) { s_ = s; }

    // ----- MIDI ---------------------------------------------------------------------------------------------------
    void noteOn(int note, int vel)
    {
        if (note < 0 || note > 127) return;
        int key = note;
        float ratio = 1.0f;
        if (note < kLowKey || note > kHighKey)
        {
            if (s_.keys == 2) return;              // Real: nothing there
            if (s_.keys == 1)                      // Vari: the end strip, tape running faster or slower
            {
                key = note < kLowKey ? kLowKey : kHighKey;
                ratio = clampf(std::exp2((float)(note - key) / 12.0f), 0.25f, 4.0f);
            }
            else                                   // Fold: back into range by octaves
            {
                while (key < kLowKey) key += 12;
                while (key > kHighKey) key -= 12;
            }
        }
        Strip& st = strips_[note];
        // the same key still sounding (fading pad, or held by the sustain pedal): press it again
        for (auto& v : voices_)
            if (v.active && v.note == note)
            {
                if (v.ranOut) { v.held = true; v.keyDown = true; return; }   // tape at its end: stays silent until let go
                v.held = true; v.keyDown = true; v.padTarget = 1.0f;
                v.velGain = velGain(vel);
                addMech(0, note, 0.8f);
                return;
            }
        Voice& v = allocVoice();
        if (v.active) releaseToStrip(v);           // stolen: its strip goes home
        v = Voice();
        v.active = true; v.note = note; v.key = key; v.ratio = ratio;
        v.held = true; v.keyDown = true;
        v.padTarget = 1.0f;
        v.velGain = velGain(vel);
        v.startOrder = ++order_;
        // the strip starts from wherever it is (mid-return, or short of home with a weak spring)
        const float startPos = (st.state == kReturning || st.state == kIdle) ? st.pos : 0.0f;
        st.state = kEngaged;
        st.pos = std::max(0.0f, startPos);
        // the frame: one track, or two when the head sits between them; a neighbour bleeds in on one track
        const int stn = std::clamp(s_.station, 0, 4);
        const float L = std::max(1.0f, s_.length);
        if (stn == 1 || stn == 3)
        {
            const int ta = stn == 1 ? 0 : 1;
            buildRecording(v.rec[0], s_.track[ta], key, ta, L, false);
            buildRecording(v.rec[1], s_.track[ta + 1], key, ta + 1, L, false);
            v.nRec = 2; v.recGain[0] = v.recGain[1] = 0.62f;
            v.headA = 1.0f;                      // between tracks: duller
        }
        else
        {
            const int t = stn / 2;               // 0 A, 2 B -> 1, 4 C -> 2
            buildRecording(v.rec[0], s_.track[t], key, t, L, false);
            v.recGain[0] = 1.0f;
            v.nRec = 1;
            v.headA = 0.0f;
            const float bl = clampf(s_.bleed, 0.0f, 100.0f) * 0.01f + (s_.bend ? 0.35f * clampf(s_.bAzimuth, 0, 100) * 0.01f : 0.0f);
            if (bl > 0.0f)
            {
                int nb = t == 1 ? (hashUnit((uint32_t)key, 5U, 99U) < 0.5f ? 0 : 2) : 1;   // the middle track leans one way per strip
                buildRecording(v.rec[1], s_.track[nb], key, nb, L, true);
                v.recGain[1] = 0.12f * bl;
                v.nRec = 2;
            }
        }
        // the strip's own pinch roller, and splices
        v.pinchRate = 2.7f + 0.6f * hashUnit((uint32_t)key, 41U, 0U);
        v.pinchPhase = hashUnit((uint32_t)key, 42U, 0U);
        v.pinchDepth = 0.0012f * (0.4f + hashUnit((uint32_t)key, 43U, 0U));
        v.spliceAt[0] = (0.15f + 0.3f * hashUnit((uint32_t)key, 44U, 0U)) * L;
        v.spliceAt[1] = (0.55f + 0.35f * hashUnit((uint32_t)key, 45U, 0U)) * L;
        v.crinkPhase = 0.0f;
        // start lag: the pinch roller gets the tape up to speed
        v.lagA0 = 0.08f * clampf(s_.start, 0, 100) * 0.01f;
        if (s_.bend && s_.bSpring > 0.0f && startPos > 0.01f) addMech(3, note, 0.4f + 0.6f * s_.bSpring * 0.01f);   // clicky part-way start
        // pan by key (low keys left), Width
        const float pos = ((float)(note - 60) / 24.0f) * clampf(s_.width, 0, 100) * 0.01f;
        const float p = clampf(0.5f + 0.5f * pos, 0.0f, 1.0f);
        v.panL = std::cos(p * kPi * 0.5f); v.panR = std::sin(p * kPi * 0.5f);
        v.speed = startSpeed(v);
        v.drop = 1.0f;
        v.stopG = st.pos >= L ? 0.0f : 1.0f;
        v.ranOut = st.pos >= L;
        // a fresh voice's control values are set before its first sample
        controlVoice(v, true);
        addMech(0, note, 1.0f);
    }

    void noteOff(int note)
    {
        if (note < 0 || note > 127) return;
        for (auto& v : voices_)
            if (v.active && v.note == note && v.keyDown)
            {
                v.keyDown = false;
                if (!sustain_) letGo(v);
            }
    }

    void sustain(bool on)
    {
        sustain_ = on;
        if (!on)
            for (auto& v : voices_)
                if (v.active && v.held && !v.keyDown) letGo(v);
    }

    void allNotesOff()
    {
        sustain_ = false;
        for (auto& v : voices_)
            if (v.active) { v.keyDown = false; letGo(v); }
    }

    void pitchWheel(float x) { pitchWheel_ = clampf(x, -1.0f, 1.0f); }   // -1..1
    void modWheel(float x) { modWheel_ = clampf(x, 0.0f, 1.0f); }        // 0..1: more wow
    void pressure(float x) { pressure_ = clampf(x, 0.0f, 1.0f); }        // channel aftertouch: the pads pressed harder

    // ----- render -------------------------------------------------------------------------------------------------
    // Adds nothing to the input: writes n samples to L and R.
    void render(float* outL, float* outR, int n)
    {
        int done = 0;
        while (done < n)
        {
            if (ctlLeft_ <= 0) { control(); ctlLeft_ = kCtl; }
            const int m = std::min(n - done, ctlLeft_);
            renderChunk(outL + done, outR + done, m);
            ctlLeft_ -= m;
            done += m;
        }
    }

    // ----- for the tests ------------------------------------------------------------------------------------------
    int activeVoices() const { int c = 0; for (const auto& v : voices_) c += v.active ? 1 : 0; return c; }
    int stripState(int note) const { return strips_[std::clamp(note, 0, 127)].state; }
    float stripPos(int note) const { return strips_[std::clamp(note, 0, 127)].pos; }
    float motorSpeed() const { return motor_; }
    bool voiceRanOut(int note) const { for (const auto& v : voices_) if (v.active && v.note == note) return v.ranOut; return false; }
    float stripErase(int note) const { return strips_[std::clamp(note, 0, 127)].erase; }

private:
    float velGain(int vel) const
    {
        const float a = clampf(s_.velocity, 0, 100) * 0.01f;
        const float x = clampf((float)vel / 127.0f, 0.0f, 1.0f);
        return (1.0f - a) + a * std::pow(x, 1.6f) * 1.25f;
    }

    float startSpeed(const Voice& v) const { return motor_ * v.ratio * (1.0f - v.lagA0); }

    Voice& allocVoice()
    {
        for (auto& v : voices_) if (!v.active) return v;
        // steal: the quietest released voice, else the oldest
        Voice* best = nullptr;
        for (auto& v : voices_)
            if (!v.held && (!best || v.pad < best->pad)) best = &v;
        if (best) return *best;
        for (auto& v : voices_)
            if (!best || v.startOrder < best->startOrder) best = &v;
        return *best;
    }

    void letGo(Voice& v)
    {
        if (!v.held) return;
        v.held = false;
        v.padTarget = 0.0f;
        addMech(1, v.note, v.ranOut ? 0.5f : 0.7f);
    }

    // the pad is off the tape: the spring takes the strip home
    void releaseToStrip(Voice& v)
    {
        Strip& st = strips_[v.note];
        st.state = st.pos > 0.0f ? kReturning : kIdle;
        v.active = false;
    }

    void addMech(int type, int note, float g)
    {
        if (s_.mech <= 0.0f) return;
        Mech* slot = nullptr;
        for (auto& m : mech_) if (!m.on) { slot = &m; break; }
        if (!slot) { slot = &mech_[0]; for (auto& m : mech_) if (m.t > slot->t) slot = &m; }
        Mech& m = *slot;
        m = Mech();
        m.on = true; m.type = type; m.t = 0.0f;
        m.gain = g * (0.85f + 0.3f * mechRng_.uni());
        m.pan = clampf(0.5f + 0.5f * ((float)(note - 60) / 24.0f) * clampf(s_.width, 0, 100) * 0.01f, 0.0f, 1.0f);
        m.hz = type == 2 ? 62.0f : 95.0f + 20.0f * mechRng_.uni();
        m.clickK = std::exp(-dt_ / 0.0015f);
        m.bodyK = std::exp(-dt_ / (type == 2 ? 0.05f : 0.035f));
    }

    // ----- control rate -------------------------------------------------------------------------------------------
    void control()
    {
        const float cdt = ctlDt_;
        motorT_ += (double)cdt;
        // engaged pads (for the motor's drag)
        int engaged = 0;
        for (const auto& v : voices_) if (v.active && v.pad > 0.05f && !v.ranOut && v.held) ++engaged;

        // --- the motor and flywheel ---
        const float wowAmt = clampf(s_.wow + 100.0f * modWheel_, 0.0f, 200.0f) * 0.01f;
        wowPh_ += 0.7f * cdt; wowPh2_ += 0.31f * cdt;
        wowPh_ -= std::floor(wowPh_); wowPh2_ -= std::floor(wowPh2_);
        const float wow = 0.006f * wowAmt * (0.7f * sinTurn(wowPh_) + 0.3f * sinTurn(wowPh2_));
        flPh1_ += 7.3f * cdt; flPh2_ += 11.9f * cdt;
        flPh1_ -= std::floor(flPh1_); flPh2_ -= std::floor(flPh2_);
        flNoise_ += 0.15f * (noise_.bip() - flNoise_);
        const float flAmt = clampf(s_.flutter, 0, 100) * 0.01f;
        const float flut = 0.0025f * flAmt * (0.55f * sinTurn(flPh1_) + 0.25f * sinTurn(flPh2_) + 0.6f * flNoise_);
        // drift: a new aim every second or two, slowly reached
        driftTimer_ -= cdt;
        if (driftTimer_ <= 0.0f) { driftTarget_ = noise_.bip(); driftTimer_ = 0.8f + 1.6f * noise_.uni(); }
        driftCur_ += (driftTarget_ - driftCur_) * (cdt / 1.2f);
        float driftAmt = clampf(s_.drift, 0, 100) * 0.01f * 0.005f;
        float sagAmt = clampf(s_.sag, 0, 100) * 0.01f * 0.0025f;
        float extra = 0.0f;
        if (s_.bend)
        {
            const float cap = clampf(s_.bCapstan, 0, 100) * 0.01f;
            sagAmt *= 1.0f + 6.0f * cap;
            huntPh_ += 1.9f * cdt; huntPh_ -= std::floor(huntPh_);
            extra += 0.008f * cap * std::min(1.0f, (float)engaged / 4.0f) * sinTurn(huntPh_);
            if (s_.bMotor == 1)          // DC: commutator ripple, wanders more, drags more
            {
                ripplePh_ += 23.0f * cdt; ripplePh_ -= std::floor(ripplePh_);
                extra += 0.0012f * sinTurn(ripplePh_);
                driftAmt = driftAmt * 3.0f + 0.002f;
                sagAmt *= 2.0f;
            }
            else if (s_.bMotor == 2)     // Crank: a hand on the flywheel, never quite even
            {
                crankPh_ += crankRate_ * cdt;
                if (crankPh_ >= 1.0f) { crankPh_ -= 1.0f; crankRate_ = 0.6f + 0.3f * bentRng_.uni(); crankDepth_ = 0.015f + 0.015f * bentRng_.uni(); }
                extra += crankDepth_ * sinTurn(crankPh_);
            }
        }
        const float sagTarget = sagAmt * (float)std::min(engaged, 16);
        sagCur_ += (sagTarget - sagCur_) * (cdt / (sagTarget > sagCur_ ? 0.25f : 0.6f));
        const float bendTarget = std::exp2(pitchWheel_ * clampf(s_.bendRange, 0, 12) / 12.0f);
        bendCur_ += (bendTarget - bendCur_) * std::min(1.0f, cdt / 0.01f);
        motor_ = centsToRatio(clampf(s_.pitchCents, -100, 100)) * bendCur_
                 * (1.0f + driftAmt * driftCur_) * (1.0f - sagCur_) * (1.0f + wow + flut + extra);
        motor_ = clampf(motor_, 0.1f, 8.0f);

        pressCur_ += (pressure_ - pressCur_) * std::min(1.0f, cdt / 0.03f);

        // --- strips winding home ---
        const float retSpeed = 1.0f + 9.0f * clampf(s_.ret, 0, 100) * 0.01f;
        for (int i = 0; i < 128; ++i)
        {
            Strip& st = strips_[i];
            if (st.state != kReturning) continue;
            st.pos -= retSpeed * cdt;
            float home = 0.0f;
            if (s_.bend && s_.bSpring > 0.0f)       // tired spring: stops short, by a different amount per strip
                home = s_.bSpring * 0.01f * (0.25f + 2.2f * hashUnit((uint32_t)i, 61U, 0U));
            if (st.pos <= home) { st.pos = std::max(home, 0.0f); st.state = kIdle; }
        }

        // --- voices ---
        for (auto& v : voices_) if (v.active) controlVoice(v, false);

        // --- hiss: every strip moving past the head ---
        float hissSum = 0.0f;
        for (const auto& v : voices_) if (v.active && !v.ranOut) hissSum += v.pad * v.pad;
        const float hissT = clampf(s_.hiss, 0, 100) * 0.01f * 0.006f * (1.0f + 0.6f * clampf(s_.wear, 0, 100) * 0.01f) * std::sqrt(hissSum);
        hissStep_ = (hissT - hissG_) / (float)kCtl;

        // --- output filters ---
        const float toneHz = 1200.0f * std::pow(16.0f, clampf(s_.tone, 0, 100) * 0.01f);   // 1.2 .. 19.2 kHz
        tone_[0].set(toneHz, 0.62f, fs_); tone_[1].set(toneHz, 0.62f, fs_);
        const float volT = dbToGain(clampf(s_.volumeDb, -40.0f, 6.0f));
        if (volCur_ < 0.0f) volCur_ = volT;
        volStep_ = (volT - volCur_) / (float)kCtl;
    }

    void controlVoice(Voice& v, bool first)
    {
        Strip& st = strips_[v.note];
        const float cdt = ctlDt_;
        const float L = std::max(1.0f, s_.length);
        // pad: in with the Start time, out with the Release time
        const float startA = clampf(s_.start, 0, 100) * 0.01f;
        const float relA = clampf(s_.release, 0, 100) * 0.01f;
        const float tauIn = 0.002f + 0.025f * startA;
        const float tauOut = 0.005f + 0.3f * relA * relA;
        const float tau = v.padTarget > v.pad ? tauIn : tauOut;
        float padNext = v.padTarget + (v.pad - v.padTarget) * std::exp(-cdt / tau);
        if (first) { v.pad = 0.0f; padNext = v.padTarget + (0.0f - v.padTarget) * std::exp(-cdt / tauIn); }
        // released and faded: the voice is done, the strip goes home
        if (!v.held && v.pad < 1e-4f && padNext < 1e-4f)
        {
            v.pad = 0.0f; v.padStep = 0.0f;
            releaseToStrip(v);
            return;
        }
        v.padStep = (padNext - v.pad) / (float)kCtl;

        // tape speed for this strip
        float sp = motor_ * v.ratio;
        v.pinchPhase += v.pinchRate * sp * cdt; v.pinchPhase -= std::floor(v.pinchPhase);
        sp *= 1.0f + v.pinchDepth * clampf(s_.flutter, 0, 100) * 0.01f * 2.0f * sinTurn(v.pinchPhase);
        sp *= 1.0f - v.lagA0 * std::exp(-v.age / (0.005f + 0.04f * startA));
        if (s_.bend && s_.bStretch > 0.0f)
        {
            const float stv = s_.bStretch * 0.01f, x = st.pos / L;
            v.crinkPhase += 25.0f * cdt; v.crinkPhase -= std::floor(v.crinkPhase);
            sp *= 1.0f - 0.06f * stv * x * x + 0.003f * stv * x * (sinTurn(v.crinkPhase) + 0.6f * bentRng_.bip());
        }
        sp = clampf(sp, 0.05f, 8.0f);
        const float spNow = first ? sp : v.speed;
        v.speedStep = (sp - spNow) / (float)kCtl;
        if (first) v.speed = sp;
        v.age += cdt;

        // the tape moves on while the pad is down or lifting (and has not hit the end)
        if (!v.ranOut && !first)
        {
            const float before = st.pos;
            st.pos += 0.5f * (spNow + sp) * cdt;
            if (s_.bend && s_.bSplice > 0.0f && v.spliceHits < 8)
                for (int i = 0; i < 2; ++i)
                    if (before < v.spliceAt[i] && st.pos >= v.spliceAt[i])
                    {
                        const float pr = 0.9f * s_.bSplice * 0.01f;
                        if (hashUnit((uint32_t)v.note, 71U + (uint32_t)v.spliceHits, (uint32_t)v.startOrder) < pr)
                        {
                            st.pos -= 0.04f + 0.21f * hashUnit((uint32_t)v.note, 72U + (uint32_t)v.spliceHits, 0U);
                            st.pos = std::max(st.pos, 0.0f);
                            addMech(3, v.note, 0.5f);
                        }
                        ++v.spliceHits;
                    }
            if (s_.bend && s_.bMagnet > 0.0f && v.held)
                st.erase = std::min(0.85f, st.erase + 0.04f * s_.bMagnet * 0.01f * cdt);
            if (st.pos >= L)
            {
                st.pos = L;
                v.ranOut = true;
                addMech(2, v.note, 0.9f);
            }
        }
        // the tape-end stop: 2 ms
        const float stopT = v.ranOut ? 0.0f : 1.0f;
        v.stopG = first ? stopT : v.stopG;

        // drop-outs: worn oxide, the same place on the strip every time
        const float wear = clampf(s_.wear, 0, 100) * 0.01f;
        float dropT = 1.0f;
        if (wear > 0.0f)
        {
            const uint32_t seg = (uint32_t)std::max(0.0f, st.pos * 25.0f);    // 40 ms of tape
            const float h = hashUnit((uint32_t)v.key, seg, 88U);
            if (h < 0.07f * wear) dropT = 0.25f + 0.6f * hashUnit((uint32_t)v.key, seg, 89U);
            dropT *= 1.0f - 0.25f * wear * hashUnit((uint32_t)v.key, 90U, 0U);   // some strips simply quieter
        }
        if (s_.bend && s_.bMagnet > 0.0f) dropT *= 1.0f - st.erase;
        if (first) v.drop = dropT;
        v.dropStep = (dropT - v.drop) / (float)kCtl;

        // head loss: wear, the station, and the azimuth bend
        float headHz = 15000.0f * (1.0f - 0.72f * wear) * (v.headA > 0.5f ? 0.42f : 1.0f);
        if (s_.bend) headHz *= 1.0f - 0.6f * clampf(s_.bAzimuth, 0, 100) * 0.01f - 0.5f * st.erase;
        headHz *= 0.85f + 0.3f * hashUnit((uint32_t)v.key, 91U, 0U);
        headHz *= std::min(v.speed, 1.5f);         // treble on tape scales with speed
        v.headA = v.headA > 0.5f ? 1.0f : 0.0f;
        headCoef_[&v - voices_] = 1.0f - std::exp(-kTwoPi * clampf(headHz, 200.0f, 0.45f * fs_) / fs_);

        // the recordings, in tape time
        const float t = st.pos;
        for (int i = 0; i < v.nRec; ++i) controlRec(v.rec[i], t, sp, first);
    }

    void controlRec(Recording& r, float t, float speed, bool first)
    {
        // amplitude: attack, the player's swell, the end of the take
        float a = 1.0f;
        if (r.attack > 0.0f) { const float x = clampf(t / r.attack, 0.0f, 1.0f); a = x * x * (3.0f - 2.0f * x); }
        a *= 1.0f + r.swellDepth * sinTurn(r.swellPhase + r.swellRate * t);
        if (t > r.endAt) a *= std::exp(-(t - r.endAt) / r.endTau);
        if (a < 1e-6f) a = 0.0f;
        if (r.trem > 0.0f) a *= 1.0f - r.trem * 0.5f * (1.0f - sinTurn(r.tremRate * t));
        const float aT = a * r.gain;
        if (first) r.amp = aT;
        r.ampStep = (aT - r.amp) / (float)kCtl;
        // oscillators: pitch (scoop, vibrato) and struck-partial decay, all in tape time, then times the tape speed
        const float scoop = r.scoopCents > 0.0f ? centsToRatio(-r.scoopCents * std::exp(-t / r.scoopTau)) : 1.0f;
        const float vibIn = clampf((t - r.vibDelay) / 0.6f, 0.0f, 1.0f);
        const int nOsc = r.lite ? std::min(r.nOsc, 1) : r.nOsc;
        for (int i = 0; i < nOsc; ++i)
        {
            Osc& o = r.osc[i];
            const float vib = o.vibDepth > 0.0f ? 1.0f + o.vibDepth * vibIn * sinTurn(o.vibPhase + o.vibRate * t) : 1.0f;
            const float inc = clampf(r.f0 * o.ratio * scoop * vib * speed / fs_, 0.0f, 0.45f);
            if (first) o.inc = inc;
            o.incStep = (inc - o.inc) / (float)kCtl;
            float lvl = o.decay > 0.0f ? o.level * std::exp(-t / o.decay) : o.level;
            if (lvl < 1e-5f) lvl = 0.0f;           // a decayed partial is off (and never denormal)
            if (first) o.lvl = lvl;
            o.lvlStep = (lvl - o.lvl) / (float)kCtl;
        }
        // noise: breath or bow, and the chiff of the onset
        float nl = r.lite ? 0.0f : (r.noise + r.chiff * std::exp(-t / r.chiffTau)) * r.gain * std::min(1.0f, a * 1.5f + (t < 0.05f ? 1.0f : 0.0f));
        nl = nl < 1e-6f ? 0.0f : nl;
        if (first) r.nLvl = nl;
        r.nLvlStep = (nl - r.nLvl) / (float)kCtl;
        if (!r.lite) r.noiseBp.set(std::min(t < 0.1f ? r.chiffHz : r.noiseHz, 0.4f * fs_ / std::max(speed, 0.1f)) * speed, r.noiseQ, fs_);
        // filters move with the tape speed (a faster tape shifts the formants up: the recording's own)
        const float lpHz = r.lpHz * (1.0f + r.lpEnvAmt * clampf(a, 0.0f, 1.2f)) * speed;
        r.lp.set(lpHz, r.lpQ, fs_);
        if (!r.lite)
            for (int i = 0; i < r.nForm; ++i) r.fsv[i].set(r.form[i].hz * speed, r.form[i].q, fs_);
    }

    // ----- audio rate ---------------------------------------------------------------------------------------------
    float runRec(Recording& r)
    {
        float s = 0.0f;
        const int nOsc = r.lite ? std::min(r.nOsc, 1) : r.nOsc;
        if (r.harm && nOsc > 1)
        {
            // sin(n x) from sin x and cos x: two polynomials instead of up to four
            Osc& o = r.osc[0];
            const float s1 = sinTurn(o.phase), c1 = sinTurn(o.phase + 0.25f);
            const float s2 = 2.0f * s1 * c1, c2 = 1.0f - 2.0f * s1 * s1;
            s = s1 * o.lvl + s2 * r.osc[1].lvl;
            if (nOsc > 2) s += s1 * (3.0f - 4.0f * s1 * s1) * r.osc[2].lvl;
            if (nOsc > 3) s += 2.0f * s2 * c2 * r.osc[3].lvl;
            o.phase += o.inc; if (o.phase >= 1.0f) o.phase -= 1.0f;
            o.inc += o.incStep;
            for (int i = 0; i < nOsc; ++i) r.osc[i].lvl += r.osc[i].lvlStep;
        }
        else
        for (int i = 0; i < nOsc; ++i)
        {
            Osc& o = r.osc[i];
            float y;
            if (o.shape == 0) y = sinTurn(o.phase);
            else if (o.shape == 1) y = 2.0f * o.phase - 1.0f - polyBlep(o.phase, o.inc);
            else
            {
                float ph2 = o.phase + 0.5f; ph2 -= std::floor(ph2);
                y = (o.phase < 0.5f ? 1.0f : -1.0f) + polyBlep(o.phase, o.inc) - polyBlep(ph2, o.inc);
            }
            s += y * o.lvl;
            o.phase += o.inc; if (o.phase >= 1.0f) o.phase -= 1.0f;
            o.inc += o.incStep; o.lvl += o.lvlStep;
        }
        s *= r.amp;
        r.amp += r.ampStep;
        r.anti = -r.anti;
        s += r.anti;
        if (!r.lite)
        {
            float nlp;
            s += r.noiseBp.tick(r.rng.bip(), nlp) * r.nLvl;
            r.nLvl += r.nLvlStep;
        }
        float lp;
        r.lp.tick(s, lp);
        if (r.lite || r.nForm == 0) return lp;
        float y = lp * r.formDry;
        for (int i = 0; i < r.nForm; ++i) { float l2; y += r.fsv[i].tick(lp, l2) * r.form[i].gain; }
        return y;
    }

    void renderChunk(float* outL, float* outR, int m)
    {
        float busL[kCtl], busR[kCtl];
        for (int i = 0; i < m; ++i) busL[i] = busR[i] = 0.0f;
        constexpr float kVoiceGain = 0.17f;
        const float press = 1.0f + 0.35f * pressCur_;
        for (int vi = 0; vi < kMaxVoices; ++vi)
        {
            Voice& v = voices_[vi];
            if (!v.active) continue;
            const float hc = headCoef_[vi];
            const float stopTarget = v.ranOut ? 0.0f : 1.0f;
            const float stopK = 1.0f - std::exp(-1.0f / (0.002f * fs_));
            for (int i = 0; i < m; ++i)
            {
                float x = 0.0f;
                for (int r = 0; r < v.nRec; ++r) x += runRec(v.rec[r]) * v.recGain[r];
                v.headSt1 += hc * (x - v.headSt1);
                v.headSt2 += hc * (v.headSt1 - v.headSt2);
                v.stopG += stopK * (stopTarget - v.stopG);
                const float y = v.headSt2 * v.drop * v.pad * v.stopG * v.velGain * kVoiceGain * press;
                busL[i] += y * v.panL; busR[i] += y * v.panR;
                v.pad += v.padStep; v.drop += v.dropStep; v.speed += v.speedStep;
            }
        }
        // mech
        const float mechG = clampf(s_.mech, 0, 100) * 0.01f * 0.12f;
        if (mechG > 0.0f)
            for (auto& me : mech_)
            {
                if (!me.on) continue;
                const float pl = std::cos(me.pan * kPi * 0.5f), pr = std::sin(me.pan * kPi * 0.5f);
                for (int i = 0; i < m; ++i)
                {
                    float y = 0.0f;
                    const float click = mechRng_.bip() * me.clickEnv;
                    me.lpz += 0.35f * (click - me.lpz);
                    const float clickHp = click - me.lpz;
                    if (me.type == 0) y = 0.55f * clickHp + 0.9f * sinTurn(me.ph) * me.bodyEnv;
                    else if (me.type == 1) y = 0.4f * clickHp;
                    else if (me.type == 2) y = 0.5f * clickHp + 1.1f * sinTurn(me.ph) * me.bodyEnv;
                    else y = 0.7f * clickHp;
                    me.clickEnv *= me.clickK; me.bodyEnv *= me.bodyK;
                    if (me.clickEnv < 1e-9f) me.clickEnv = 0.0f;
                    me.ph += me.hz * dt_; me.ph -= std::floor(me.ph);
                    y *= me.gain * mechG;
                    busL[i] += y * pl; busR[i] += y * pr;
                    me.t += dt_;
                }
                if (me.t > 0.25f) { me.on = false; me.lpz = 0.0f; }
            }
        // hiss + output
        const bool az = s_.bend && s_.bAzimuth > 0.0f;
        const float azA = az ? 0.75f * s_.bAzimuth * 0.01f : 0.0f;
        const int azD = az ? std::clamp((int)((0.00012f + 0.00045f * s_.bAzimuth * 0.01f) * fs_), 1, kAzLen - 1) : 1;
        constexpr float kDcR = 0.9995f;
        for (int i = 0; i < m; ++i)
        {
            float n = noise_.bip();
            hissHp_ += 0.05f * (n - hissHp_);
            n -= hissHp_;
            hissLp_ += 0.55f * (n - hissLp_);
            const float h = hissLp_ * hissG_;
            hissG_ += hissStep_;
            anti_ = -anti_;
            float l = busL[i] + h + anti_, r = busR[i] + h + anti_;
            if (az)
            {
                const int rd = (azW_ - azD) & (kAzLen - 1);
                const float dl = az_[0][rd], dr = az_[1][rd];
                az_[0][azW_] = l; az_[1][azW_] = r;
                azW_ = (azW_ + 1) & (kAzLen - 1);
                l -= azA * dl; r -= azA * dr;
            }
            float lp;
            tone_[0].tick(l, lp); l = lp;
            tone_[1].tick(r, lp); r = lp;
            const float yl = l - dcX_[0] + kDcR * dcY_[0]; dcX_[0] = l; dcY_[0] = yl;
            const float yr = r - dcX_[1] + kDcR * dcY_[1]; dcX_[1] = r; dcY_[1] = yr;
            outL[i] = ceiling(yl * volCur_);
            outR[i] = ceiling(yr * volCur_);
            volCur_ += volStep_;
        }
    }

    // soft ceiling: straight up to 0.7, then bends smoothly towards 0.98
    static float ceiling(float x)
    {
        const float a = std::fabs(x);
        if (a <= 0.7f) return x;
        const float over = (a - 0.7f) / 0.28f;
        const float y = 0.7f + 0.28f * over / (1.0f + over);
        return x < 0.0f ? -y : y;
    }

    Settings s_;
    float fs_ = 48000.0f, dt_ = 1.0f / 48000.0f, ctlDt_ = (float)kCtl / 48000.0f;
    Voice voices_[kMaxVoices];
    float headCoef_[kMaxVoices] = {};
    Strip strips_[128];
    Mech mech_[kMaxMech];
    int ctlLeft_ = 0;
    double motorT_ = 0.0;
    float wowPh_ = 0.0f, wowPh2_ = 0.0f, flPh1_ = 0.0f, flPh2_ = 0.0f, flNoise_ = 0.0f;
    float driftCur_ = 0.0f, driftTarget_ = 0.0f, driftTimer_ = 0.0f;
    float sagCur_ = 0.0f, bendCur_ = 1.0f, motor_ = 1.0f;
    float huntPh_ = 0.0f, ripplePh_ = 0.0f, crankPh_ = 0.0f, crankRate_ = 0.75f, crankDepth_ = 0.02f;
    float hissG_ = 0.0f, hissStep_ = 0.0f, hissHp_ = 0.0f, hissLp_ = 0.0f;
    Svf tone_[2];
    float dcX_[2] = {}, dcY_[2] = {};
    float az_[2][kAzLen] = {};
    int azW_ = 0;
    float anti_ = 1e-12f;
    float volCur_ = -1.0f, volStep_ = 0.0f;
    Rng noise_, bentRng_, mechRng_;
    float pitchWheel_ = 0.0f, modWheel_ = 0.0f, pressure_ = 0.0f, pressCur_ = 0.0f;
    bool sustain_ = false;
    uint64_t order_ = 0;
};

} // namespace spe
