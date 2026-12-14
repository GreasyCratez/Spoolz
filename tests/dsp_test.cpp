// DSP tests for src/spool_engine.h and the factory programs in src/spool_programs.h (no plugin framework).
// Build: python tools/run_tests.py (or tools/build_all.py). On Linux, tools/check_linux.sh runs it under ASan/UBSan.
//
// What it checks: the parameter list and programs; each recording sounds at the pitch its key and instrument give it
// (strings an octave up, cello an octave down, the double bass and the choir's men where they drop); a strip stops
// dead at the end of its tape and stays silent until the key comes up; the spring winds it home at the Return speed;
// a key pressed again before its strip is home plays from where the tape got to; Start scoops the pitch up; Sag pulls
// the motor flat under a big chord; Pitch, the pitch wheel and Tape length move the run-out; the stations mix two
// tracks and Bleed lets the neighbour in; Keys Fold / Vari / Real; Wear drop-outs; sustain; voice stealing; the BENT
// bends do what they say and Bend Off is bit-identical whatever they are set to; every factory program finite, under
// full scale, not silent and balanced left/right; other sample rates; a 25 s fuzz; and a CPU figure.
#include "spool_engine.h"
#include "spool_params.h"
#include "spool_programs.h"

#include <chrono>
#include <cmath>
#ifndef M_PI  // not defined by every C library (e.g. zig/MinGW on Windows)
#define M_PI 3.14159265358979323846
#endif
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace spz;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static float FS = 48000.0f;
static const int B = 128;
using Sig = std::vector<float>;

// A MIDI-ish event list: at time t (seconds), do something.
struct Ev { float t; int kind; int a; int b; };   // kind 0 on (a note, b vel), 1 off, 2 wheel (a: -8192..8191), 3 sustain, 4 mod, 5 all off
static Ev on(float t, int n, int v = 100) { return { t, 0, n, v }; }
static Ev off(float t, int n) { return { t, 1, n, 0 }; }

struct Run
{
    std::unique_ptr<spe::Engine> e{ new spe::Engine() };
    Sig L, R;
    explicit Run(float fs = FS) { e->prepare(fs); }
    void play(const spe::Settings& s, std::vector<Ev> evs, float dur, float fs = FS)
    {
        const int n = (int)(dur * fs);
        L.assign((size_t)n, 0.0f); R.assign((size_t)n, 0.0f);
        size_t k = 0;
        e->set(s);
        for (int i = 0; i < n; i += B)
        {
            while (k < evs.size() && evs[k].t * fs <= (float)i) { apply(evs[k]); ++k; }
            const int m = std::min(B, n - i);
            e->set(s);
            e->render(L.data() + i, R.data() + i, m);
        }
    }
    void apply(const Ev& v)
    {
        switch (v.kind)
        {
            case 0: e->noteOn(v.a, v.b); break;
            case 1: e->noteOff(v.a); break;
            case 2: e->pitchWheel((float)v.a / 8192.0f); break;
            case 3: e->sustain(v.a != 0); break;
            case 4: e->modWheel((float)v.a / 127.0f); break;
            default: e->allNotesOff(); break;
        }
    }
    static float rms(const Sig& x, float t0, float t1, float fs = FS)
    {
        int from = std::max(0, (int)(t0 * fs)), to = std::min((int)x.size(), (int)(t1 * fs));
        double s = 0;
        for (int i = from; i < to; ++i) s += (double)x[(size_t)i] * x[(size_t)i];
        return (float)std::sqrt(s / std::max(1, to - from));
    }
    float rmsLR(float t0, float t1) const { const float a = rms(L, t0, t1), b = rms(R, t0, t1); return std::sqrt(0.5f * (a * a + b * b)); }
    float peak() const { float p = 0; for (size_t i = 0; i < L.size(); ++i) p = std::max(p, std::max(std::fabs(L[i]), std::fabs(R[i]))); return p; }
    bool finite(float lim = 1.0f) const
    {
        for (size_t i = 0; i < L.size(); ++i)
            if (!std::isfinite(L[i]) || !std::isfinite(R[i]) || std::fabs(L[i]) > lim || std::fabs(R[i]) > lim) return false;
        return true;
    }
    Sig mono() const { Sig m(L.size()); for (size_t i = 0; i < L.size(); ++i) m[i] = 0.5f * (L[i] + R[i]); return m; }
};

static float db(float a) { return 20.0f * std::log10(std::max(a, 1e-12f)); }
static float cents(float a, float b) { return 1200.0f * std::log2(a / b); }

// still settings: no wow, flutter, drift or sag (so pitches can be read), no hiss, mech or bleed
static spe::Settings still()
{
    spe::Settings s;
    s.wow = s.flutter = s.drift = s.sag = 0.0f;
    s.hiss = s.mech = s.bleed = 0.0f;
    s.wear = 0.0f;
    s.width = 0.0f;
    s.start = 0.0f;
    return s;
}
static spe::Settings single(int sound)
{
    spe::Settings s = still();
    s.station = 2; s.track[1] = sound;
    return s;
}

// Fundamental by YIN (cumulative mean normalised difference), over [t0, t0 + win).
static float yin(const Sig& x, float t0, float win = 0.06f, float fmin = 40.0f, float fmax = 2500.0f, float fs = FS)
{
    const int start = (int)(t0 * fs), W = (int)(win * fs);
    const int tmin = (int)(fs / fmax), tmax = (int)(fs / fmin);
    if (start + W + tmax >= (int)x.size()) return 0.0f;
    std::vector<double> d((size_t)tmax + 2, 0.0);
    for (int tau = 1; tau <= tmax; ++tau)
    {
        double s = 0;
        for (int i = 0; i < W; ++i) { const double df = x[(size_t)(start + i)] - x[(size_t)(start + i + tau)]; s += df * df; }
        d[(size_t)tau] = s;
    }
    double run = 0;
    std::vector<double> c((size_t)tmax + 2, 1.0);
    for (int tau = 1; tau <= tmax; ++tau) { run += d[(size_t)tau]; c[(size_t)tau] = d[(size_t)tau] * tau / std::max(run, 1e-30); }
    int best = -1;
    for (int tau = std::max(2, tmin); tau < tmax; ++tau)
        if (c[(size_t)tau] < 0.12)
        {
            while (tau + 1 < tmax && c[(size_t)tau + 1] < c[(size_t)tau]) ++tau;
            best = tau; break;
        }
    if (best < 0)
    {
        double m = 1e9;
        for (int tau = std::max(2, tmin); tau < tmax; ++tau) if (c[(size_t)tau] < m) { m = c[(size_t)tau]; best = tau; }
    }
    const double a = c[(size_t)best - 1], b = c[(size_t)best], cc = c[(size_t)best + 1];
    const double den = a - 2 * b + cc;
    const double off = std::fabs(den) > 1e-12 ? 0.5 * (a - cc) / den : 0.0;
    return (float)(fs / ((double)best + off));
}

// Energy at one frequency (Goertzel, Hann-windowed), over [t0, t1).
static double tone(const Sig& x, float t0, float t1, double hz, float fs = FS)
{
    const int from = (int)(t0 * fs), to = std::min((int)x.size(), (int)(t1 * fs));
    const int n = to - from;
    const double w = 2.0 * M_PI * hz / fs, c = 2.0 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (int i = 0; i < n; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos(2.0 * M_PI * i / (n - 1));
        const double s0 = x[(size_t)(from + i)] * win + c * s1 - s2;
        s2 = s1; s1 = s0;
    }
    return std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / n;
}

static double hz(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }

int main()
{
    // ---- 1. parameters and programs ----
    {
        CHECK(kNumParams == 31, "parameter count %d", (int)kNumParams);
        CHECK(kBBend == kNumParams - 1, "Bend must be the last parameter");
        const auto& p = programs();
        int bent = 0;
        for (const auto& pr : p) if (std::string(pr.name).rfind("Bent: ", 0) == 0) ++bent;
        CHECK((int)p.size() - bent >= 8 && (int)p.size() - bent <= 24, "%d stock programs", (int)p.size() - bent);
        CHECK(bent >= 3 && bent <= 6, "%d bent programs", bent);
        CHECK(p[0].kv.empty(), "program 0 is not the defaults");
        for (const auto& pr : p)
        {
            CHECK(std::string(pr.name).size() <= 24, "program name too long: %s", pr.name);
            const bool isBent = std::string(pr.name).rfind("Bent: ", 0) == 0;
            const auto v = programValues(pr);
            CHECK(isBent == (v[(size_t)kBBend] >= 0.5f), "program %s: Bend switch does not match its name", pr.name);
        }
    }

    // ---- 2. each recording at its pitch ----
    {
        struct P { int sound; int key; double want; const char* what; };
        const P ps[] = {
            { kFlute, 69, hz(69), "flute A4" }, { kFlute, 50, hz(50), "alto flute D3" },
            { kStrings, 57, hz(69), "strings: an octave up" }, { kCello, 57, hz(45), "cello: an octave down" },
            { kCello, 45, hz(33), "double bass on a bottom key" }, { kChoir, 60, hz(60), "choir C4" },
            { kChoir, 74, hz(62), "choir D5: the men an octave down" }, { kBrass, 62, hz(62), "brass D4" },
            { kVibes, 67, hz(67), "vibes G4" }, { kReed, 55, hz(55), "reed G3" }, { kOrgan, 64, hz(64), "organ E4" },
        };
        for (const P& p : ps)
        {
            Run r;
            r.play(single(p.sound), { on(0.0f, p.key) }, 1.4f);
            const float f = yin(r.mono(), 1.0f, 0.1f);
            const float c = cents(f, (float)p.want);
            CHECK(std::fabs(c) < 20.0f, "%s: %.1f Hz, want %.1f (%+.0f cents)", p.what, f, p.want, c);
        }
    }

    // ---- 3. the 8-second strip: stops dead, silent until let go, the spring winds it home ----
    {
        Run r;
        spe::Settings s = single(kFlute);
        r.play(s, { on(0.0f, 60) }, 11.0f);
        const float loud = r.rmsLR(7.0f, 7.5f), after = r.rmsLR(8.2f, 11.0f);
        CHECK(db(loud) > -40.0f, "8 s strip: too quiet before the end (%.1f dB)", db(loud));
        CHECK(after < 1e-6f, "8 s strip: still sounding after the tape ran out (%.1f dB)", db(after));
        CHECK(r.e->voiceRanOut(60), "8 s strip: not marked run out");
        CHECK(std::fabs(r.e->stripPos(60) - 8.0f) < 0.01f, "8 s strip: stopped at %.3f s", r.e->stripPos(60));
        // let go: Return 50 = 5.5x, so about 8 / 5.5 = 1.45 s home
        r.play(s, { off(0.0f, 60) }, 0.6f);
        CHECK(r.e->stripState(60) == spe::kReturning, "after release: strip not returning");
        r.play(s, {}, 1.2f);
        CHECK(r.e->stripState(60) == spe::kIdle && r.e->stripPos(60) == 0.0f, "strip not home after 1.8 s (pos %.2f)", r.e->stripPos(60));
        // Return 0: as slow as it played
        Run r2;
        s.ret = 0.0f;
        r2.play(s, { on(0.0f, 60), off(3.0f, 60) }, 5.0f);
        CHECK(r2.e->stripState(60) == spe::kReturning, "Return 0: strip home too soon (pos %.2f)", r2.e->stripPos(60));
        // the end when the take is louder: a sustained organ, stops dead, not faded
        Run r3;
        spe::Settings so = single(kOrgan);
        r3.play(so, { on(0.0f, 60) }, 8.5f);
        const Sig m = r3.mono();
        float lastLoud = 0.0f;
        for (size_t i = (size_t)(7.5f * FS); i < m.size(); ++i) if (std::fabs(m[i]) > 0.003f) lastLoud = (float)i / FS;
        CHECK(lastLoud > 7.55f && lastLoud < 8.02f, "organ strip ends at %.3f s (want just before 8)", lastLoud);
    }

    // ---- 4. Tape length, Pitch and the pitch wheel move the run-out and the pitch ----
    {
        spe::Settings s = single(kFlute);
        s.length = 3.0f;
        Run r;
        r.play(s, { on(0.0f, 60) }, 4.0f);
        CHECK(r.rmsLR(2.6f, 2.8f) > 1e-3f && r.rmsLR(3.1f, 4.0f) < 1e-6f, "Tape 3 s: does not stop at 3 s");
        s = single(kFlute);
        s.pitchCents = 100.0f;
        Run r2;
        r2.play(s, { on(0.0f, 69) }, 8.0f);
        const float c = cents(yin(r2.mono(), 1.0f, 0.1f), (float)hz(69));
        CHECK(c > 80.0f && c < 120.0f, "Pitch +100: %+.0f cents", c);
        CHECK(r2.rmsLR(7.7f, 8.0f) < 1e-6f, "Pitch +100: a faster motor should run the strip out sooner (7.55 s)");
        s = single(kFlute);
        Run r3;
        r3.play(s, { on(0.0f, 69), { 0.2f, 2, 8191, 0 } }, 1.5f);
        const float c2 = cents(yin(r3.mono(), 1.2f, 0.1f), (float)hz(69));
        CHECK(c2 > 180.0f && c2 < 220.0f, "pitch wheel up, range 2: %+.0f cents", c2);
    }

    // ---- 5. a key pressed again before its strip is home plays from where the tape got to ----
    {
        spe::Settings s = single(kFlute);
        Run fresh;
        fresh.play(s, { on(0.0f, 60) }, 0.4f);
        Run r;
        r.play(s, { on(0.0f, 60), off(4.0f, 60) }, 4.3f);
        const float pos = r.e->stripPos(60);
        CHECK(r.e->stripState(60) == spe::kReturning && pos > 1.5f && pos < 3.5f, "mid-return: strip at %.2f s", pos);
        r.play(s, { on(0.0f, 60) }, 7.0f);
        const float onsetFresh = fresh.rmsLR(0.0f, 0.04f), onsetMid = r.rmsLR(0.0f, 0.04f);
        CHECK(onsetMid > 1.5f * onsetFresh, "re-press mid-return: should start mid-note, no attack (%.1f vs %.1f dB)", db(onsetMid), db(onsetFresh));
        const float runOut = 8.0f - pos;
        CHECK(r.rmsLR(runOut - 0.6f, runOut - 0.3f) > 1e-3f && r.rmsLR(runOut + 0.1f, 7.0f) < 1e-6f,
              "re-press mid-return: should run out %.2f s later", runOut);
    }

    // ---- 6. Start: the tape comes up to speed (a scoop), Sag: big chords pull the motor flat ----
    {
        spe::Settings s = single(kOrgan);
        s.start = 100.0f;
        Run r;
        r.play(s, { on(0.0f, 69) }, 0.6f);
        const float early = cents(yin(r.mono(), 0.012f, 0.02f), (float)hz(69));
        const float later = cents(yin(r.mono(), 0.4f, 0.05f), (float)hz(69));
        CHECK(early < later - 25.0f, "Start 100: no scoop (%+.0f then %+.0f cents)", early, later);
        s.start = 0.0f;
        Run r0;
        r0.play(s, { on(0.0f, 69) }, 0.6f);
        const float early0 = cents(yin(r0.mono(), 0.012f, 0.02f), (float)hz(69));
        CHECK(std::fabs(early0 - later) < 12.0f, "Start 0: still scoops (%+.0f)", early0 - later);

        spe::Settings g = single(kFlute);
        g.sag = 100.0f;
        Run one, many;
        one.play(g, { on(0.0f, 60) }, 1.5f);
        std::vector<Ev> chord;
        for (int k = 0; k < 12; ++k) chord.push_back(on(0.0f, 48 + 2 * k));
        many.play(g, chord, 1.5f);
        CHECK(one.e->motorSpeed() > 0.995f, "Sag, one key: motor at %.4f", one.e->motorSpeed());
        CHECK(many.e->motorSpeed() < 0.98f, "Sag, 12 keys: motor at %.4f (want flat)", many.e->motorSpeed());
        g.sag = 0.0f;
        Run none;
        none.play(g, chord, 1.5f);
        CHECK(std::fabs(none.e->motorSpeed() - 1.0f) < 1e-4f, "Sag 0, still motor: %.5f", none.e->motorSpeed());
        // the wobbles are there when asked for
        spe::Settings w = single(kOrgan);
        w.wow = 100.0f;
        Run rw;
        rw.play(w, { on(0.0f, 60) }, 3.0f);
        float lo = 9999, hi = 0;
        const float h60 = (float)hz(60);
        for (float t = 0.5f; t < 2.9f; t += 0.1f) { const float f = yin(rw.mono(), t, 0.05f, 0.8f * h60, 1.25f * h60); lo = std::min(lo, f); hi = std::max(hi, f); }
        CHECK(cents(hi, lo) > 8.0f && cents(hi, lo) < 40.0f, "Wow 100: pitch swing %.1f cents", cents(hi, lo));
    }

    // ---- 7. stations and bleed ----
    {
        spe::Settings s = still();
        s.track[0] = kCello; s.track[1] = kFlute; s.track[2] = kCello;
        const double f = hz(57);   // the cello on key 69 sounds A3
        auto at = [&](int station, float bleed) {
            spe::Settings x = s; x.station = station; x.bleed = bleed;
            Run r; r.play(x, { on(0.0f, 69) }, 1.2f);
            return tone(r.mono(), 0.6f, 1.2f, f);
        };
        const double a = at(0, 0), ab = at(1, 0), b = at(2, 0), bBleed = at(2, 100);
        CHECK(ab > 10.0 * b, "A+B: the cello on A should be in it (%.1f vs %.1f dB)", db((float)ab), db((float)b));
        CHECK(std::fabs(db((float)ab) - db((float)(0.62 * a))) < 4.0f, "A+B: cello at %.1f dB, want about %.1f", db((float)ab), db((float)(0.62 * a)));
        CHECK(bBleed > 4.0 * b && bBleed < 0.3 * a, "Bleed 100: neighbour at %.1f dB (B alone %.1f, A %.1f)", db((float)bBleed), db((float)b), db((float)a));
    }

    // ---- 8. Keys: Fold, Vari, Real ----
    {
        spe::Settings s = single(kFlute);
        s.keys = 2;
        Run real;
        real.play(s, { on(0.0f, 36) }, 1.0f);
        CHECK(real.rmsLR(0.0f, 1.0f) < 1e-6f, "Keys Real: C2 should be silent");
        s.keys = 0;
        Run fold;
        fold.play(s, { on(0.0f, 36) }, 1.4f);
        CHECK(std::fabs(cents(yin(fold.mono(), 1.0f, 0.1f), (float)hz(48))) < 20.0f, "Keys Fold: C2 should play the C3 strip");
        s.keys = 1;
        Run vari;
        vari.play(s, { on(0.0f, 36) }, 11.0f);
        CHECK(std::fabs(cents(yin(vari.mono(), 1.0f, 0.12f), (float)hz(36))) < 25.0f, "Keys Vari: C2 should sound C2 (%.1f Hz)", yin(vari.mono(), 1.0f, 0.12f));
        CHECK(vari.rmsLR(10.0f, 10.5f) > 1e-4f, "Keys Vari: a slowed strip should last longer than 8 s");
    }

    // ---- 9. Wear: drop-outs, in the same places on a strip each time ----
    {
        auto dips = [&](float wear) {
            spe::Settings s = single(kOrgan); s.wear = wear;
            Run r; r.play(s, { on(0.0f, 62) }, 7.0f);
            int n = 0;
            const float ref = r.rmsLR(1.0f, 7.0f);
            for (float t = 1.0f; t < 7.0f; t += 0.02f) if (r.rmsLR(t, t + 0.02f) < 0.6f * ref) ++n;
            return n;
        };
        const int d0 = dips(0.0f), d1 = dips(100.0f);
        CHECK(d0 == 0 && d1 >= 3, "Wear drop-outs: %d at 0, %d at 100", d0, d1);
        spe::Settings s = single(kFlute); s.wear = 100.0f;
        Run a, b;
        a.play(s, { on(0.0f, 62) }, 3.0f);
        b.play(s, { on(0.0f, 62) }, 3.0f);
        CHECK(a.L == b.L && a.R == b.R, "a fresh engine should play the same strip the same way");
    }

    // ---- 10. sustain, all notes off, voice stealing ----
    {
        spe::Settings s = single(kStrings);
        Run r;
        r.play(s, { { 0.0f, 3, 1, 0 }, on(0.0f, 60), off(0.5f, 60) }, 1.5f);
        CHECK(r.rmsLR(1.2f, 1.5f) > 1e-3f, "sustain: the note should hold");
        r.play(s, { { 0.0f, 3, 0, 0 } }, 1.0f);
        CHECK(r.rmsLR(0.6f, 1.0f) < 1e-6f, "sustain up: the note should stop");
        std::vector<Ev> lots;
        for (int k = 0; k < 24; ++k) lots.push_back(on(0.01f * (float)k, 44 + k));
        Run big;
        big.play(s, lots, 1.0f);
        CHECK(big.e->activeVoices() <= spe::kMaxVoices && big.finite(), "24 keys: %d voices", big.e->activeVoices());
        big.play(s, { { 0.0f, 5, 0, 0 } }, 1.0f);
        CHECK(big.rmsLR(0.7f, 1.0f) < 1e-6f, "all notes off: still sounding");
    }

    // ---- 11. BENT: each bend does its job; Bend Off is bit-identical whatever the bends say ----
    {
        std::vector<Ev> phrase = { on(0.0f, 48), on(0.0f, 55), on(0.3f, 64), off(2.0f, 64), on(2.3f, 64), on(2.5f, 72),
                                   off(4.0f, 48), off(4.0f, 55), off(4.5f, 64), off(4.5f, 72), on(5.0f, 60), off(6.0f, 60) };
        spe::Settings s;   // the defaults: everything moving
        Run a;
        a.play(s, phrase, 7.0f);
        spe::Settings t = s;
        t.bCapstan = 77; t.bSpring = 90; t.bStretch = 50; t.bSplice = 100; t.bAzimuth = 66; t.bMagnet = 100; t.bMotor = 2;
        Run b;
        b.play(t, phrase, 7.0f);
        CHECK(a.L == b.L && a.R == b.R, "Bend Off is not bit-identical with the bends turned up");
        t.bend = true;
        Run c;
        c.play(t, phrase, 7.0f);
        CHECK(!(a.L == c.L), "Bend On changes nothing");
        CHECK(c.finite(), "Bend On, everything up: not finite or over full scale");

        spe::Settings sp = single(kFlute); sp.bend = true; sp.bSpring = 100.0f;
        Run r;
        r.play(sp, { on(0.0f, 60), off(3.0f, 60) }, 5.0f);
        CHECK(r.e->stripState(60) == spe::kIdle && r.e->stripPos(60) > 0.2f, "Spring: strip should stop short of home (%.2f)", r.e->stripPos(60));
        spe::Settings sl = single(kFlute); sl.bend = true; sl.bSplice = 100.0f;
        Run rs, rn;
        rs.play(sl, { on(0.0f, 60) }, 7.0f);
        sl.bend = false;
        rn.play(sl, { on(0.0f, 60) }, 7.0f);
        CHECK(rs.e->stripPos(60) < rn.e->stripPos(60) - 0.03f, "Splice: tape should skip back (%.2f vs %.2f)", rs.e->stripPos(60), rn.e->stripPos(60));
        spe::Settings mg = single(kOrgan); mg.bend = true; mg.bMagnet = 100.0f;
        Run rm;
        rm.play(mg, { on(0.0f, 60), off(5.0f, 60) }, 7.0f);
        const float first = rm.rmsLR(1.0f, 1.5f);
        rm.play(mg, { on(0.0f, 60), off(5.0f, 60) }, 7.0f);
        rm.play(mg, { on(0.0f, 60), off(5.0f, 60) }, 7.0f);
        const float third = rm.rmsLR(1.0f, 1.5f);
        CHECK(rm.e->stripErase(60) > 0.3f && third < 0.75f * first, "Magnet: erase %.2f, third play %.1f dB vs first", rm.e->stripErase(60), db(third) - db(first));
        spe::Settings st = single(kOrgan); st.bend = true; st.bStretch = 100.0f;
        Run rt;
        rt.play(st, { on(0.0f, 69) }, 7.6f);
        const float startC = cents(yin(rt.mono(), 0.5f, 0.05f), (float)hz(69)), endC = cents(yin(rt.mono(), 7.4f, 0.05f), (float)hz(69));
        CHECK(endC < startC - 40.0f, "Stretch: the end of the strip should sag flat (%+.0f then %+.0f)", startC, endC);
        spe::Settings cr = single(kOrgan); cr.bend = true; cr.bMotor = 2;
        Run rc;
        rc.play(cr, { on(0.0f, 69) }, 4.0f);
        float lo = 9999, hi = 0;
        for (float tt = 0.3f; tt < 3.9f; tt += 0.05f) { const float f = yin(rc.mono(), tt, 0.04f, 300.0f, 600.0f); lo = std::min(lo, f); hi = std::max(hi, f); }
        CHECK(cents(hi, lo) > 30.0f, "Crank motor: swing only %.1f cents", cents(hi, lo));
    }

    // ---- 12. every factory program: finite, under full scale, not silent, balanced ----
    {
        std::vector<Ev> phrase;
        const int chord[] = { 48, 55, 60, 64, 67 };
        for (int n : chord) phrase.push_back(on(0.0f, n));
        for (int n : chord) phrase.push_back(off(2.5f, n));
        const int mel[] = { 72, 74, 76, 79, 77, 76, 74, 72 };
        for (int i = 0; i < 8; ++i) { phrase.push_back(on(2.6f + 0.35f * (float)i, mel[i])); phrase.push_back(off(2.9f + 0.35f * (float)i, mel[i])); }
        phrase.push_back(on(5.6f, 36)); phrase.push_back(on(5.6f, 43)); phrase.push_back(off(7.0f, 36)); phrase.push_back(off(7.0f, 43));
        for (const auto& p : programs())
        {
            const auto v = programValues(p);
            const spe::Settings s = toSettings(v.data());
            Run r;
            r.play(s, phrase, 8.0f);
            const float lvl = r.rmsLR(0.2f, 7.0f);
            const float bal = db(Run::rms(r.L, 0.2f, 7.0f)) - db(Run::rms(r.R, 0.2f, 7.0f));
            std::printf("  %-22s rms %6.1f dBFS  peak %6.1f dBFS  L-R %+5.1f dB\n", p.name, db(lvl), db(r.peak()), bal);
            CHECK(r.finite(), "%s: not finite or over full scale", p.name);
            CHECK(db(lvl) > -40.0f && db(lvl) < -8.0f, "%s: level %.1f dBFS", p.name, db(lvl));
            CHECK(std::fabs(bal) < 3.0f, "%s: L/R off by %.1f dB", p.name, bal);
        }
    }

    // ---- 13. other sample rates ----
    for (float fs : { 44100.0f, 96000.0f })
    {
        Run r(fs);
        spe::Settings s = single(kFlute);
        r.play(s, { on(0.0f, 69) }, 9.0f, fs);
        Sig m = r.mono();
        const float f = yin(m, 1.0f, 0.1f, 40.0f, 2500.0f, fs);
        CHECK(std::fabs(cents(f, (float)hz(69))) < 20.0f, "%.0f Hz: flute A4 at %.1f Hz", fs, f);
        CHECK(Run::rms(r.L, 8.3f, 9.0f, fs) < 1e-6f, "%.0f Hz: strip does not stop at 8 s", fs);
        CHECK(r.finite(), "%.0f Hz: not finite", fs);
    }

    // ---- 14. fuzz: random settings and MIDI every block, 25 s ----
    {
        spe::Engine e;
        e.prepare(48000.0f);
        spe::Rng g; g.seed(777);
        float L[B], R[B];
        bool ok = true;
        spe::Settings s;
        for (int blk = 0; blk < (int)(25.0f * FS) / B; ++blk)
        {
            if (blk % 37 == 0)
            {
                s.volumeDb = -40.0f + 46.0f * g.uni(); s.pitchCents = 200.0f * g.bip(); s.tone = 100.0f * g.uni();
                s.station = (int)(g.uni() * 5.0f); for (int& t : s.track) t = (int)(g.uni() * 8.0f);
                s.wow = 100 * g.uni(); s.flutter = 100 * g.uni(); s.drift = 100 * g.uni(); s.sag = 100 * g.uni();
                s.wear = 100 * g.uni(); s.hiss = 100 * g.uni(); s.start = 100 * g.uni(); s.ret = 100 * g.uni();
                s.release = 100 * g.uni(); s.mech = 100 * g.uni(); s.bleed = 100 * g.uni(); s.length = 2.0f + 14.0f * g.uni();
                s.keys = (int)(g.uni() * 3.0f); s.velocity = 100 * g.uni(); s.bendRange = 12 * g.uni(); s.width = 100 * g.uni();
                s.bend = g.uni() < 0.5f; s.bCapstan = 100 * g.uni(); s.bSpring = 100 * g.uni(); s.bStretch = 100 * g.uni();
                s.bSplice = 100 * g.uni(); s.bAzimuth = 100 * g.uni(); s.bMagnet = 100 * g.uni(); s.bMotor = (int)(g.uni() * 3.0f);
            }
            e.set(s);
            const float u = g.uni();
            if (u < 0.08f) e.noteOn((int)(g.uni() * 128.0f), 1 + (int)(g.uni() * 126.0f));
            else if (u < 0.15f) e.noteOff((int)(g.uni() * 128.0f));
            else if (u < 0.16f) e.pitchWheel(g.bip());
            else if (u < 0.165f) e.sustain(g.uni() < 0.5f);
            else if (u < 0.17f) e.modWheel(g.uni());
            else if (u < 0.172f) e.allNotesOff();
            else if (u < 0.175f) e.pressure(g.uni());
            const int m = 1 + (int)(g.uni() * (B - 1));
            e.render(L, R, m);
            for (int i = 0; i < m; ++i)
                if (!std::isfinite(L[i]) || !std::isfinite(R[i]) || std::fabs(L[i]) > 1.0f || std::fabs(R[i]) > 1.0f) ok = false;
        }
        CHECK(ok, "fuzz: non-finite or over full scale");
    }

    // ---- 15. CPU: 16 keys held, two full tracks each (the busiest station), x real time ----
    {
        double best = 1e9;
        for (int rep = 0; rep < 3; ++rep)
        {
            spe::Engine e;
            e.prepare(48000.0f);
            spe::Settings s;
            s.station = 1; s.track[0] = kOrgan; s.track[1] = kFlute;   // the costliest pair
            e.set(s);
            for (int k = 0; k < 16; ++k) e.noteOn(44 + 2 * k, 100);
            float L[B], R[B];
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < (int)(10.0f * FS) / B; ++i) e.render(L, R, B);
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        }
        std::printf("  CPU: 16 keys, two tracks each, 10 s in %.3f s (%.2f %% of one PC core)\n", best, 100.0 * best / 10.0);
    }

    if (fails) { std::printf("%d FAILED\n", fails); return 1; }
    std::printf("all tests passed\n");
    return 0;
}
