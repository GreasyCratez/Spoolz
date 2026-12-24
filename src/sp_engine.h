// sp_engine.h - Spoolz: the tape machine. Every key owns a strip of tape; pressing the key pushes the strip against a
// turning capstan and past a playback head, letting go lets a spring pull it back. A strip runs for 8 seconds and then
// stops dead until the key comes up (or, with Length on Endless, goes round for as long as the key is down).
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
//
// What the machine does, and where it is here:
//   * 35 keys, G2..F5, one strip each (Keys: what notes outside that range do).
//   * Three tracks A / B / C side by side on every strip; the heads sit on one track or between two (Station). Between
//     two, both play, duller, and Blend leans to one side. On one track a little of its neighbour leaks in (Bleed).
//   * One motor and flywheel for every key: Pitch, Speed, Wow, Flutter, Drift, and Sag when many keys drag on it.
//   * Each strip has its own pinch roller, takes a moment to get up to speed (Start), and is wound back by its spring
//     (Return). A key pressed again before its strip is home plays from wherever the strip has got to.
//   * Worn tape (Wear): duller, drop-outs that sit at the same place of each strip every time, and strips that are no
//     longer quite in tune with each other. Hiss. Mech: the key, the pad and the tape-end clunk.
//
// Signal path, per key: tape (1 or 2 tracks, sp_tape.h) -> head loss -> drop-outs -> pad (Start / Release) -> velocity
// -> pan; then all keys + hiss + mech -> [Bend: azimuth comb] -> Drive -> Tone -> sp_fx.h.
//
// Speeds, envelopes and coefficients are worked out once per 32 samples and ramped; the audio rate does a four-point
// read of the tape and two one-pole filters per key. 16 keys at once.

#pragma once

#include "sp_tape.h"
#include "sp_fx.h"

namespace sp {

constexpr int kMaxVoices = 16, kCtl = 32, kMaxMech = 12, kAzLen = 128;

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

inline float dbToGain(float db) { return std::pow(10.0f, db * 0.05f); }
inline float centsToRatio(float c) { return std::exp2(c * (1.0f / 1200.0f)); }
// Topology-preserving state-variable filter (Simper). Coefficients set at control rate.
struct Svf
{
    float ic1 = 0.0f, ic2 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f;
    void set(float hz, float q, float fs)
    {
        const float f = clampf(hz, 10.0f, 0.45f * fs);
        const float g = std::tan(kPiF * f / fs);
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

// ---- the settings of one block, decoded ---------------------------------------------------------------------------------
struct Settings
{
    float pitch = 0, tone = 72, speed = 1;                      // semitones, 0..100, 0.5 / 1 / 2
    int station = 2;                                            // A, A+B, B, B+C, C
    float blend = 50, level[3] = { 1, 1, 1 }, tune[3] = {}, fine[3] = {}, pan[3] = {};
    float wow = 25, flutter = 20, drift = 15, sag = 40, wear = 20, hiss = 25, bleed = 12;
    float start = 30, ret = 50, release = 20, mech = 25;
    float length = 8;                                           // seconds; 0 = endless
    int keys = 0;                                               // Fold, Vari, Real
    float velocity = 0, bendRange = 2, width = 25, drive = 0;
    bool bend = false;
    float bCapstan = 0, bSpring = 0, bStretch = 0, bSplice = 0, bAzimuth = 0, bMagnet = 0;
    int bMotor = 0;                                             // Mains, Battery, Crank
};

struct TapeSet { std::shared_ptr<const Tape> t[3]; };           // the frame: what is on tracks A, B and C

enum ReelState { kIdle = 0, kEngaged, kReturning };
struct Reel                                                     // one strip in the machine
{
    int state = kIdle;
    float pos = 0.0f;                                           // seconds of tape past the head
    float erase = 0.0f;                                         // Bend, Magnet: how much of it is wiped (0..0.85)
};

struct Head                                                     // reads one track of one strip
{
    const Strip* s = nullptr;
    int i = 0, role = 0;                                       // role: the track it is on, or 3: a neighbour that only leaks
    float f = 0, step = 0, gain = 0, pl = 0.7071f, pr = 0.7071f;   // step: frames of tape per output sample at speed 1
    void seek(double frame)
    {
        if (!s) return;
        if (s->loopB && frame >= s->loopB) frame = s->loopA + std::fmod(frame - s->loopA, (double)(s->loopB - s->loopA));
        i = (int)std::min(frame, (double)s->n);
        f = (float)(frame - (double)i);
        if (!(f >= 0.0f && f < 1.0f)) f = 0.0f;
    }
    inline float tick(float speed)
    {
        if (i >= s->n) return 0.0f;
        const int16_t* p = &s->d[(size_t)i];
        const float x0 = (float)p[i > 0 ? -1 : 0], x1 = (float)p[0], x2 = (float)p[1], x3 = (float)p[2];
        const float c1 = 0.5f * (x2 - x0), c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3, c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
        const float y = ((c3 * f + c2) * f + c1) * f + x1;
        f += step * speed;
        const int k = (int)f;
        f -= (float)k; i += k;
        if (s->loopB && i >= s->loopB) i -= s->loopB - s->loopA;
        return y * (1.0f / 32768.0f);
    }
};

struct Voice
{
    bool active = false, held = false, keyDown = false, ranOut = false;
    int note = 0, key = 60;                                     // MIDI note (and reel), and the machine's key (43..77)
    float ratio = 1.0f;                                         // Vari: tape speed for notes off the end
    float pad = 0.0f, padStep = 0.0f, padTarget = 1.0f;         // the pad on the tape, 0..1
    float age = 0.0f, lagA0 = 0.0f, velGain = 1.0f;
    const TapeSet* set = nullptr;
    int station = -1;
    float swap = 1.0f;                                          // down to 0 and up again when the tracks are changed
    int nHead = 0;
    Head head[2];
    float place = 0.0f;                                         // left..right by key
    float pinchPhase = 0.0f, pinchRate = 3.0f, pinchDepth = 0.0f;
    float speed = 1.0f, speedStep = 0.0f;
    float coef = 0.5f, z[2][2] = {};
    float drop = 1.0f, dropStep = 0.0f, stopG = 1.0f;
    int spliceHits = 0;
    float spliceAt[2] = { 3.0f, 6.0f }, crinkPhase = 0.0f;
    uint64_t order = 0;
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

class Engine
{
public:
    float fs = 0.0f;
    void prepare(float sampleRate)
    {
        fs = sampleRate;
        dt_ = 1.0f / fs;
        cdt_ = (float)kCtl / fs;
        reset();
    }
    void reset()                                                // everything but what a magnet has wiped: that is the tape's
    {
        for (auto& v : voices_) v = Voice();
        for (auto& r : reels_) { r.state = kIdle; r.pos = 0.0f; }
        for (auto& m : mech_) m = Mech();
        ctlLeft_ = 0;
        wowPh_ = 0.0f; wowPh2_ = 0.33f; flPh1_ = 0.0f; flPh2_ = 0.5f; flNoise_ = 0.0f;
        driftCur_ = driftTarget_ = driftTimer_ = sagCur_ = 0.0f;
        bendCur_ = motor_ = 1.0f; speedCur_ = 0.0f;
        huntPh_ = ripplePh_ = crankPh_ = 0.0f; crankRate_ = 0.75f; crankDepth_ = 0.02f;
        hissG_ = hissStep_ = hissHp_ = hissLp_ = 0.0f;
        tone_[0].clear(); tone_[1].clear();
        std::memset(az_, 0, sizeof az_);
        azW_ = 0; driveCur_ = -1.0f;
        noise_.seed(0xC0FFEEU); bentRng_.seed(0xBE17U); mechRng_.seed(0x3EC4U);
        wheel_ = modWheel_ = pressure_ = pressCur_ = 0.0f;
        sustain_ = false;
        order_ = 0;
        fx_.reset();
    }
    void clearMagnet() { for (auto& r : reels_) r.erase = 0.0f; }
    void set(const Settings& s) { s_ = s; }

    // ----- the frame: a new one is taken over key by key, each after a very short fade -------------------------------
    void offer(const TapeSet* t) { set_ = t; }
    const TapeSet* current() const { return set_; }
    bool uses(const TapeSet* t) const { if (set_ == t) return true; for (const auto& v : voices_) if (v.active && v.set == t) return true; return false; }

    // ----- MIDI ------------------------------------------------------------------------------------------------------
    void noteOn(int note, int vel)
    {
        if (note < 0 || note > 127) return;
        int key = note;
        float ratio = 1.0f;
        if (note < kLowKey || note > kHighKey)
        {
            if (s_.keys == 2) return;                           // Real: nothing there
            if (s_.keys == 1)                                   // Vari: the end strip, faster or slower
            {
                key = note < kLowKey ? kLowKey : kHighKey;
                ratio = clampf(std::exp2((float)(note - key) / 12.0f), 0.25f, 4.0f);
            }
            else { while (key < kLowKey) key += 12; while (key > kHighKey) key -= 12; }     // Fold
        }
        for (auto& v : voices_)                                 // still sounding: pressed again
            if (v.active && v.note == note)
            {
                v.held = v.keyDown = true;
                if (v.ranOut) return;                           // at the end of its tape: silent until let go
                v.padTarget = 1.0f;
                v.velGain = velGain(vel);
                addMech(0, note, 0.8f);
                return;
            }
        Voice& v = allocVoice();
        if (v.active) toReel(v);
        v = Voice();
        Reel& r = reels_[note];
        v.active = v.held = v.keyDown = true;
        v.note = note; v.key = key; v.ratio = ratio;
        v.velGain = velGain(vel);
        v.order = ++order_;
        const float from = std::max(0.0f, r.pos);               // mid-return, or short of home with a tired spring
        r.state = kEngaged; r.pos = from;
        const float L = s_.length > 0.0f ? s_.length : 8.0f;
        const uint32_t k = (uint32_t)key;
        v.pinchRate = 2.7f + 0.6f * hashUnit(k, 41U, 0U);
        v.pinchPhase = hashUnit(k, 42U, 0U);
        v.pinchDepth = 0.0012f * (0.4f + hashUnit(k, 43U, 0U));
        v.spliceAt[0] = (0.15f + 0.3f * hashUnit(k, 44U, 0U)) * L;
        v.spliceAt[1] = (0.55f + 0.35f * hashUnit(k, 45U, 0U)) * L;
        v.lagA0 = 0.08f * clampf(s_.start, 0, 100) * 0.01f;
        if (s_.bend && s_.bSpring > 0.0f && from > 0.01f) addMech(3, note, 0.4f + 0.6f * s_.bSpring * 0.01f);
        v.place = clampf((float)(note - 60) / 24.0f, -1.0f, 1.0f);
        v.speed = motor_ * ratio * (1.0f - v.lagA0);
        v.ranOut = s_.length > 0.0f && from >= s_.length;
        v.stopG = v.ranOut ? 0.0f : 1.0f;
        thread(v);
        controlVoice(v, true);
        addMech(0, note, 1.0f);
    }
    void noteOff(int note)
    {
        for (auto& v : voices_)
            if (v.active && v.note == note && v.keyDown) { v.keyDown = false; if (!sustain_) letGo(v); }
    }
    void sustain(bool on)
    {
        sustain_ = on;
        if (!on) for (auto& v : voices_) if (v.active && v.held && !v.keyDown) letGo(v);
    }
    void allNotesOff()
    {
        sustain_ = false;
        for (auto& v : voices_) if (v.active) { v.keyDown = false; letGo(v); }
    }
    void pitchWheel(float x) { wheel_ = clampf(x, -1.0f, 1.0f); }
    void modWheel(float x) { modWheel_ = clampf(x, 0.0f, 1.0f); }       // more wow
    void pressure(float x) { pressure_ = clampf(x, 0.0f, 1.0f); }       // pads pressed harder: a little louder

    // writes n samples
    void render(const FxSet& fx, float* L, float* R, int n)
    {
        for (int done = 0; done < n;)
        {
            if (ctlLeft_ <= 0) { control(); ctlLeft_ = kCtl; }
            const int m = std::min(n - done, ctlLeft_);
            chunk(L + done, R + done, m);
            fx_.process(fx, fs, L + done, R + done, m);
            ctlLeft_ -= m;
            done += m;
        }
    }

    // ----- for the display and the tests --------------------------------------------------------------------------------
    int activeVoices() const { int c = 0; for (const auto& v : voices_) c += v.active; return c; }
    const Reel& reel(int note) const { return reels_[std::min(127, std::max(0, note))]; }
    float motorSpeed() const { return motor_; }
    // how far the strip of key k (0..34) is pulled through: 0 at rest, 1 at its end
    void positions(float* p) const
    {
        const float L = s_.length > 0.0f ? s_.length : 8.0f;
        for (int k = 0; k < kKeyCount; ++k) p[k] = reels_[kLowKey + k].state == kIdle && reels_[kLowKey + k].pos < 0.02f ? 0.0f : std::min(1.0f, reels_[kLowKey + k].pos / L);
        for (const auto& v : voices_)
            if (v.active && v.pad > 0.02f)
            {
                float x = reels_[v.note].pos / L;
                if (s_.length <= 0.0f && x > 1.0f) x -= std::floor(x);   // endless: round and round
                p[v.key - kLowKey] = std::max(0.02f, std::min(1.0f, x));
            }
    }

private:
    float velGain(int vel) const
    {
        const float a = clampf(s_.velocity, 0, 100) * 0.01f, x = clampf((float)vel / 127.0f, 0.0f, 1.0f);
        return (1.0f - a) + a * std::pow(x, 1.6f) * 1.25f;
    }
    Voice& allocVoice()
    {
        for (auto& v : voices_) if (!v.active) return v;
        Voice* best = nullptr;                                  // the quietest one let go, else the oldest
        for (auto& v : voices_) if (!v.held && (!best || v.pad < best->pad)) best = &v;
        if (best) return *best;
        for (auto& v : voices_) if (!best || v.order < best->order) best = &v;
        return *best;
    }
    void letGo(Voice& v)
    {
        if (!v.held) return;
        v.held = false;
        v.padTarget = 0.0f;
        addMech(1, v.note, v.ranOut ? 0.5f : 0.7f);
    }
    void toReel(Voice& v)                                       // the pad is off the tape: the spring takes it home
    {
        Reel& r = reels_[v.note];
        r.state = r.pos > 0.0f ? kReturning : kIdle;
        v.active = false;
        v.set = nullptr;
    }

    // which strips the heads of this key read, for the frame and the station as they are now
    void thread(Voice& v)
    {
        v.set = set_;
        v.station = std::min(4, std::max(0, s_.station));
        v.nHead = 0;
        if (!set_) return;
        const float pos = reels_[v.note].pos;
        auto add = [&](int t, float gain, bool leak) {
            const Tape* tape = set_->t[t].get();
            if (!tape || tape->strips.empty()) return;
            const int tune = (int)std::lround(s_.tune[t]);
            const int want = tape->pitched ? v.key + tune : v.key;
            const int k = std::min(kHighKey, std::max(kLowKey, want)) - kLowKey;
            if (tape->strip[k] < 0) return;
            Head& h = v.head[v.nHead++];
            h = Head();
            h.s = &tape->strips[(size_t)tape->strip[k]];
            // wear: the strips of an old frame have stretched, each by its own amount
            const float off = s_.fine[t] + (0.8f + 0.07f * clampf(s_.wear, 0, 100)) * hashBip((uint32_t)v.key, (uint32_t)t, 1U);
            const float rest = (float)(tape->pitched ? want - k - kLowKey : tune) + off * 0.01f;
            h.step = tape->ratio[k] * std::exp2(rest / 12.0f) * tape->rate / fs;
            h.gain = gain;
            h.role = leak ? 3 : t;
            const float p = clampf(0.5f + 0.5f * (v.place * clampf(s_.width, 0, 100) * 0.01f + s_.pan[t]), 0.0f, 1.0f);
            h.pl = std::cos(p * kPiF * 0.5f); h.pr = std::sin(p * kPiF * 0.5f);
            h.seek((double)pos * (double)h.step * (double)fs);
        };
        const int stn = v.station;
        if (stn & 1)
        {
            const float b = clampf(s_.blend, 0, 100) * 0.01f;
            add(stn / 2, 0.88f * std::cos(b * kPiF * 0.5f), false);
            add(stn / 2 + 1, 0.88f * std::sin(b * kPiF * 0.5f), false);
        }
        else
        {
            const int t = stn / 2;
            add(t, 1.0f, false);
            const float bl = clampf(s_.bleed, 0, 100) * 0.01f + (s_.bend ? 0.35f * clampf(s_.bAzimuth, 0, 100) * 0.01f : 0.0f);
            add(t == 1 ? (hashUnit((uint32_t)v.key, 5U, 99U) < 0.5f ? 0 : 2) : 1, 0.16f * bl, true);
        }
    }
    // the gains follow their knobs while a key is held
    float headGain(const Voice& v, int h) const
    {
        const int t = v.head[h].role;
        if (t == 3) return v.head[h].gain;
        if (!(v.station & 1)) return s_.level[t];
        const float b = clampf(s_.blend, 0, 100) * 0.01f * kPiF * 0.5f;
        return 0.88f * s_.level[t] * (t == v.station / 2 ? std::cos(b) : std::sin(b));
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

    // ----- 32 samples at a time ------------------------------------------------------------------------------------------
    void control()
    {
        const float cdt = cdt_;
        int engaged = 0;
        for (const auto& v : voices_) if (v.active && v.pad > 0.05f && !v.ranOut && v.held) ++engaged;

        // the motor and its flywheel
        auto turn = [cdt](float& ph, float hz) { ph += hz * cdt; ph -= std::floor(ph); };
        const float wowAmt = clampf(s_.wow + 100.0f * modWheel_, 0.0f, 200.0f) * 0.01f;
        turn(wowPh_, 0.7f); turn(wowPh2_, 0.31f);
        const float wow = 0.006f * wowAmt * (0.7f * sinTurn(wowPh_) + 0.3f * sinTurn(wowPh2_));
        turn(flPh1_, 7.3f); turn(flPh2_, 11.9f);
        flNoise_ += 0.15f * (noise_.bip() - flNoise_);
        const float flut = 0.0025f * clampf(s_.flutter, 0, 100) * 0.01f * (0.55f * sinTurn(flPh1_) + 0.25f * sinTurn(flPh2_) + 0.6f * flNoise_);
        driftTimer_ -= cdt;
        if (driftTimer_ <= 0.0f) { driftTarget_ = noise_.bip(); driftTimer_ = 0.8f + 1.6f * noise_.uni(); }
        driftCur_ += (driftTarget_ - driftCur_) * (cdt / 1.2f);
        float driftAmt = clampf(s_.drift, 0, 100) * 0.01f * 0.005f, sagAmt = clampf(s_.sag, 0, 100) * 0.01f * 0.0025f, extra = 0.0f;
        if (s_.bend)
        {
            const float cap = clampf(s_.bCapstan, 0, 100) * 0.01f;
            sagAmt *= 1.0f + 6.0f * cap;
            turn(huntPh_, 1.9f);
            extra += 0.008f * cap * std::min(1.0f, (float)engaged / 4.0f) * sinTurn(huntPh_);
            if (s_.bMotor == 1)                                 // Battery: ripple, wanders more, drags more
            {
                turn(ripplePh_, 23.0f);
                extra += 0.0012f * sinTurn(ripplePh_);
                driftAmt = driftAmt * 3.0f + 0.002f;
                sagAmt *= 2.0f;
            }
            else if (s_.bMotor == 2)                            // Crank: a hand on the flywheel, never quite even
            {
                crankPh_ += crankRate_ * cdt;
                if (crankPh_ >= 1.0f) { crankPh_ -= 1.0f; crankRate_ = 0.6f + 0.3f * bentRng_.uni(); crankDepth_ = 0.015f + 0.015f * bentRng_.uni(); }
                extra += crankDepth_ * sinTurn(crankPh_);
            }
        }
        const float sagTarget = sagAmt * (float)std::min(engaged, 16);
        sagCur_ += (sagTarget - sagCur_) * (cdt / (sagTarget > sagCur_ ? 0.25f : 0.6f));
        const float bendTarget = std::exp2((wheel_ * clampf(s_.bendRange, 0, 12) + clampf(s_.pitch, -12, 12)) / 12.0f);
        bendCur_ += (bendTarget - bendCur_) * std::min(1.0f, cdt / 0.012f);
        if (speedCur_ <= 0.0f) { speedCur_ = s_.speed; bendCur_ = bendTarget; }
        speedCur_ += (s_.speed - speedCur_) * std::min(1.0f, cdt / 0.12f);      // the belt goes over to the other pulley
        motor_ = clampf(speedCur_ * bendCur_ * (1.0f + driftAmt * driftCur_) * (1.0f - sagCur_) * (1.0f + wow + flut + extra), 0.1f, 8.0f);
        pressCur_ += (pressure_ - pressCur_) * std::min(1.0f, cdt / 0.03f);

        // strips winding home
        const float back = 1.0f + 9.0f * clampf(s_.ret, 0, 100) * 0.01f;
        for (int i = 0; i < 128; ++i)
        {
            Reel& r = reels_[i];
            if (r.state != kReturning) continue;
            r.pos = std::min(r.pos, s_.length > 0.0f ? s_.length : 8.0f) - back * cdt;
            const float home = s_.bend && s_.bSpring > 0.0f ? s_.bSpring * 0.01f * (0.25f + 2.2f * hashUnit((uint32_t)i, 61U, 0U)) : 0.0f;
            if (r.pos <= home) { r.pos = home; r.state = kIdle; }
        }
        for (auto& v : voices_) if (v.active) controlVoice(v, false);

        float hissSum = 0.0f;                                   // every strip that moves past a head
        for (const auto& v : voices_) if (v.active && !v.ranOut) hissSum += v.pad * v.pad;
        const float hissT = clampf(s_.hiss, 0, 100) * 0.01f * 0.010f * (1.0f + 0.6f * clampf(s_.wear, 0, 100) * 0.01f) * std::sqrt(hissSum);
        hissStep_ = (hissT - hissG_) / (float)kCtl;

        const float hz = 900.0f * std::pow(20.0f, clampf(s_.tone, 0, 100) * 0.01f);       // 0.9 .. 18 kHz
        tone_[0].set(hz, 0.66f, fs); tone_[1].set(hz, 0.66f, fs);
        const float dr = clampf(s_.drive, 0, 100) * 0.01f;
        if (driveCur_ < 0.0f) driveCur_ = dr;
        driveCur_ += (dr - driveCur_) * std::min(1.0f, cdt / 0.012f);
    }

    void controlVoice(Voice& v, bool first)
    {
        Reel& r = reels_[v.note];
        const float cdt = cdt_, L = s_.length > 0.0f ? s_.length : 8.0f;
        const bool ends = s_.length > 0.0f;
        const float startA = clampf(s_.start, 0, 100) * 0.01f, relA = clampf(s_.release, 0, 100) * 0.01f;
        const float tauIn = 0.002f + 0.025f * startA + 0.25f * startA * startA * startA, tauOut = 0.005f + 0.9f * relA * relA * relA + 0.1f * relA;
        const float padNext = v.padTarget + (v.pad - v.padTarget) * std::exp(-cdt / (v.padTarget > v.pad ? tauIn : tauOut));
        if (!v.held && v.pad < 1e-4f && padNext < 1e-4f) { toReel(v); return; }
        v.padStep = (padNext - v.pad) / (float)kCtl;

        // other tapes, or the heads moved: fade, thread the strip again, fade back in
        if (!first && (v.set != set_ || v.station != s_.station))
        {
            v.swap -= cdt / 0.006f;
            if (v.swap <= 0.0f) { v.swap = 0.0f; thread(v); }
        }
        else v.swap = std::min(1.0f, v.swap + cdt / 0.006f);

        float sp = motor_ * v.ratio;
        v.pinchPhase += v.pinchRate * sp * cdt; v.pinchPhase -= std::floor(v.pinchPhase);
        sp *= 1.0f + v.pinchDepth * clampf(s_.flutter, 0, 100) * 0.02f * sinTurn(v.pinchPhase);
        sp *= 1.0f - v.lagA0 * std::exp(-v.age / (0.005f + 0.04f * startA));
        if (s_.bend && s_.bStretch > 0.0f)
        {
            const float amt = s_.bStretch * 0.01f, x = std::min(1.0f, r.pos / L);
            v.crinkPhase += 25.0f * cdt; v.crinkPhase -= std::floor(v.crinkPhase);
            sp *= 1.0f - 0.06f * amt * x * x + 0.003f * amt * x * (sinTurn(v.crinkPhase) + 0.6f * bentRng_.bip());
        }
        sp = clampf(sp, 0.05f, 8.0f);
        if (first) v.speed = sp;
        v.speedStep = (sp - v.speed) / (float)kCtl;
        v.age += cdt;

        if (!v.ranOut && !first)                                // the tape moves on
        {
            const float before = r.pos;
            r.pos += 0.5f * (v.speed + sp) * cdt;
            if (!ends && r.pos > 4096.0f) r.pos -= 4088.0f;
            if (s_.bend && s_.bSplice > 0.0f && v.spliceHits < 8)
                for (float at : v.spliceAt)
                    if (before < at && r.pos >= at)
                    {
                        const uint32_t h = 71U + (uint32_t)v.spliceHits;
                        if (hashUnit((uint32_t)v.note, h, (uint32_t)v.order) < 0.9f * s_.bSplice * 0.01f)
                        {
                            r.pos = std::max(0.0f, r.pos - 0.04f - 0.21f * hashUnit((uint32_t)v.note, h + 1U, 0U));
                            thread(v);
                            addMech(3, v.note, 0.5f);
                        }
                        ++v.spliceHits;
                    }
            if (s_.bend && s_.bMagnet > 0.0f && v.held) r.erase = std::min(0.85f, r.erase + 0.04f * s_.bMagnet * 0.01f * cdt);
            if (ends && r.pos >= L) { r.pos = L; v.ranOut = true; addMech(2, v.note, 0.9f); }
        }

        // worn oxide: the same places on the strip every time
        const float wear = clampf(s_.wear, 0, 100) * 0.01f;
        float dropT = 1.0f;
        if (wear > 0.0f)
        {
            const uint32_t seg = (uint32_t)std::max(0.0f, r.pos * 25.0f);        // 40 ms of tape
            if (hashUnit((uint32_t)v.key, seg, 88U) < 0.07f * wear) dropT = 0.25f + 0.6f * hashUnit((uint32_t)v.key, seg, 89U);
            dropT *= 1.0f - 0.25f * wear * hashUnit((uint32_t)v.key, 90U, 0U);
        }
        if (s_.bend && s_.bMagnet > 0.0f) dropT *= 1.0f - r.erase;
        if (first) v.drop = dropT;
        v.dropStep = (dropT - v.drop) / (float)kCtl;

        float hz = 15000.0f * (1.0f - 0.72f * wear) * (v.station & 1 ? 0.55f : 1.0f);
        if (s_.bend) hz *= 1.0f - 0.6f * clampf(s_.bAzimuth, 0, 100) * 0.01f - 0.4f * r.erase;
        hz *= (0.85f + 0.3f * hashUnit((uint32_t)v.key, 91U, 0U)) * clampf(v.speed, 0.4f, 1.5f);      // treble on tape goes with speed
        v.coef = 1.0f - std::exp(-kTwoPi * clampf(hz, 200.0f, 0.45f * fs) / fs);
        for (int h = 0; h < v.nHead; ++h)
        {
            const float to = headGain(v, h);
            v.head[h].gain = first ? to : v.head[h].gain + (to - v.head[h].gain) * std::min(1.0f, cdt / 0.01f);
        }
    }

    // ----- audio rate -----------------------------------------------------------------------------------------------------
    void chunk(float* outL, float* outR, int m)
    {
        for (int i = 0; i < m; ++i) outL[i] = outR[i] = 0.0f;
        const float loud = 1.0f + 0.35f * pressCur_, stopK = 1.0f - std::exp(-1.0f / (0.002f * fs));
        for (Voice& v : voices_)
        {
            if (!v.active) continue;
            const float hc = v.coef, stopTo = v.ranOut ? 0.0f : 1.0f, g = v.velGain * loud * v.swap;
            const int heads = v.nHead;
            for (int i = 0; i < m; ++i)
            {
                float l = 0.0f, r = 0.0f;
                for (int h = 0; h < heads; ++h)
                {
                    const float x = v.head[h].tick(v.speed) * v.head[h].gain;
                    l += x * v.head[h].pl; r += x * v.head[h].pr;
                }
                v.z[0][0] += hc * (l - v.z[0][0]); v.z[0][1] += hc * (v.z[0][0] - v.z[0][1]);
                v.z[1][0] += hc * (r - v.z[1][0]); v.z[1][1] += hc * (v.z[1][0] - v.z[1][1]);
                v.stopG += stopK * (stopTo - v.stopG);
                const float a = v.drop * v.pad * v.stopG * g;
                outL[i] += v.z[0][1] * a; outR[i] += v.z[1][1] * a;
                v.pad += v.padStep; v.drop += v.dropStep; v.speed += v.speedStep;
            }
            for (auto& q : v.z) for (float& z : q) if (std::fabs(z) < 1e-15f) z = 0.0f;
        }
        mechanics(outL, outR, m);
        const bool az = s_.bend && s_.bAzimuth > 0.0f;
        const float azA = az ? 0.75f * s_.bAzimuth * 0.01f : 0.0f;
        const int azD = az ? std::min(kAzLen - 1, std::max(1, (int)((0.00012f + 0.00045f * s_.bAzimuth * 0.01f) * fs))) : 1;
        const float dg = 1.0f + 7.0f * driveCur_ * driveCur_ + 2.0f * driveCur_, make = 1.0f / (1.0f + 1.9f * driveCur_);
        const bool hot = driveCur_ > 0.002f;
        for (int i = 0; i < m; ++i)
        {
            float n = noise_.bip();
            hissHp_ += 0.05f * (n - hissHp_); n -= hissHp_;
            hissLp_ += 0.55f * (n - hissLp_);
            const float h = hissLp_ * hissG_;
            hissG_ += hissStep_;
            anti_ = -anti_;
            float x[2] = { outL[i] + h + anti_, outR[i] + h + anti_ };
            if (az) for (int q = 0; q < 2; ++q)
            {
                const float d = az_[q][(azW_ - azD) & (kAzLen - 1)];
                az_[q][azW_ & (kAzLen - 1)] = x[q];
                x[q] -= azA * d;
            }
            ++azW_;
            for (int q = 0; q < 2; ++q)
            {
                if (hot) { const float b = 0.12f * driveCur_; x[q] = x[q] + (( fastTanh(x[q] * dg + b) - fastTanh(b)) * make - x[q]) * std::min(1.0f, 4.0f * driveCur_); }
                float lp;
                tone_[q].tick(x[q], lp);
                x[q] = lp;
            }
            outL[i] = x[0]; outR[i] = x[1];
        }
    }

    void mechanics(float* outL, float* outR, int m)
    {
        const float mechG = clampf(s_.mech, 0, 100) * 0.01f * 0.30f;
        if (mechG <= 0.0f) return;
        for (auto& me : mech_)
        {
            if (!me.on) continue;
            const float pl = std::cos(me.pan * kPiF * 0.5f), pr = std::sin(me.pan * kPiF * 0.5f);
            for (int i = 0; i < m; ++i)
            {
                const float click = mechRng_.bip() * me.clickEnv;
                me.lpz += 0.35f * (click - me.lpz);
                const float hp = click - me.lpz;
                float y = me.type == 0 ? 0.55f * hp + 0.9f * sinTurn(me.ph) * me.bodyEnv
                        : me.type == 1 ? 0.4f * hp
                        : me.type == 2 ? 0.5f * hp + 1.1f * sinTurn(me.ph) * me.bodyEnv : 0.7f * hp;
                me.clickEnv *= me.clickK; me.bodyEnv *= me.bodyK;
                me.ph += me.hz * dt_; me.ph -= std::floor(me.ph);
                y *= me.gain * mechG;
                outL[i] += y * pl; outR[i] += y * pr;
                me.t += dt_;
            }
            if (me.t > 0.25f) me.on = false;
        }
    }

    Settings s_;
    const TapeSet* set_ = nullptr;
    float dt_ = 1.0f / 44100.0f, cdt_ = (float)kCtl / 44100.0f;
    Voice voices_[kMaxVoices];
    Reel reels_[128];
    Mech mech_[kMaxMech];
    int ctlLeft_ = 0;
    float wowPh_ = 0, wowPh2_ = 0, flPh1_ = 0, flPh2_ = 0, flNoise_ = 0, driftCur_ = 0, driftTarget_ = 0, driftTimer_ = 0;
    float sagCur_ = 0, bendCur_ = 1, motor_ = 1, speedCur_ = 0;
    float huntPh_ = 0, ripplePh_ = 0, crankPh_ = 0, crankRate_ = 0.75f, crankDepth_ = 0.02f;
    float hissG_ = 0, hissStep_ = 0, hissHp_ = 0, hissLp_ = 0, driveCur_ = -1;
    Svf tone_[2];
    float az_[2][kAzLen] = {};
    int azW_ = 0;
    float anti_ = 1e-12f;
    Rng noise_, bentRng_, mechRng_;
    float wheel_ = 0, modWheel_ = 0, pressure_ = 0, pressCur_ = 0;
    bool sustain_ = false;
    uint64_t order_ = 0;
    Fx fx_;
};

}  // namespace sp
