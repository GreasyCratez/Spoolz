// tape_test.cpp - does the tape printer hear pitch, reach every key in tune, keep the time, keep the voice, and loop
// without a click? Synthetic notes with a known answer. Exit code 1 on a failure.
#include "../src/sp_files.h"
#include <chrono>
using namespace sp;
static int bad = 0;
static void check(bool ok, const char* what, double v) { std::printf("%s  %-52s %.3f\n", ok ? "PASS" : "FAIL", what, v); bad += !ok; }
// a sung note: harmonics under two formants, a little vibrato
static Audio note(float midi, float rate, float seconds, float vib)
{
    Audio a; a.rate = rate; a.name = "t";
    const double f0 = 440.0 * std::exp2((midi - 69.0) / 12.0);
    double ph = 0;
    for (int i = 0; i < (int)(rate * seconds); ++i)
    {
        const double t = i / rate, f = f0 * std::exp2(vib * std::sin(2 * kPiD * 5.5 * t) / 1200.0);
        ph += f / rate;
        double s = 0;
        for (int h = 1; h <= 30 && h * f0 < rate * 0.45; ++h)
        {
            const double q = h * f0, e = std::exp(-std::pow((q - 700) / 180, 2)) + 0.5 * std::exp(-std::pow((q - 1800) / 260, 2)) + 0.03;
            s += e * std::sin(2 * kPiD * h * ph + h * h * 0.7);
        }
        a.x.push_back((float)(0.2 * s * std::min(1.0, t * 20)));
    }
    return a;
}
static double centre(const std::vector<float>& y, double lo, double hi)
{
    const int N = 16384; Fft f(N); std::vector<std::complex<float>> z((size_t)N);
    for (int i = 0; i < N; ++i) z[(size_t)i] = y[(size_t)(12000 + i)] * (float)(0.5 - 0.5 * std::cos(2 * kPiD * i / N));
    f.run(z.data(), false);
    double a = 0, b = 1e-9;
    for (int k = 1; k < N / 2; ++k) { const double hz = k * 24000.0 / N; if (hz > lo && hz < hi) { a += hz * std::norm(z[(size_t)k]); b += std::norm(z[(size_t)k]); } }
    return a / b;
}
int main()
{
    double worst = 0;
    for (float m = 31; m < 92; m += 3.37f) for (float r : { 44100.0f, 48000.0f, 22050.0f })
    {
        float h = 0;
        if (!detectPitch(note(m, r, 1.5f, m > 50 ? 25.0f : 0.0f), h)) h = 0;
        worst = std::max(worst, (double)std::fabs(h - m));
    }
    check(worst < 0.06, "pitch detection, worst error (semitones)", worst);
    Audio n; n.rate = 44100; uint32_t s = 1; for (int i = 0; i < 44100; ++i) { s = s * 1664525u + 1013904223u; n.x.push_back((float)(int32_t)s / 4e9f); }
    float h; check(!detectPitch(n, h), "noise has no pitch", 0);
    check(noteInName("Flute_C#4_v2") == 73 && noteInName("kick_D64") == -1 && noteInName("Bb2 long") == 58, "note names", noteInName("Flute_C#4_v2"));

    for (int mode = 0; mode < 3; ++mode)
    {
        double err = 0, vowel = 0; float len0 = 1e9f, len1 = 0;
        Source src; src.a = note(60, 44100, 4, 20); src.midi = 60; src.pitched = true;
        const auto t0 = std::chrono::steady_clock::now();
        for (float target : { 44.0f, 50.0f, 56.0f, 62.0f, 68.0f, 77.0f })
        {
            Audio y; y.rate = kTapeRate; y.x = atPitch(src, target, mode);
            float heard = 0; if (!detectPitch(y, heard)) heard = 0;
            err = std::max(err, (double)std::fabs(heard - target));
            len0 = std::min(len0, y.x.size() / kTapeRate); len1 = std::max(len1, y.x.size() / kTapeRate);
            if (y.x.size() > 30000) vowel = std::max(vowel, std::fabs(centre(y.x, 300, 1200) / 700 - 1));
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const char* names[3] = { "Tape Speed", "Same Length", "Keep Voice" };
        std::printf("-- %s: %.2f to %.2f s, first formant off by %.0f %%, %.0f ms a strip\n", names[mode], len0, len1, 100 * vowel, ms / 6);
        check(err < 0.08, "in tune, worst error (semitones)", err);
        if (mode) check(len0 > 3.9f && len1 < 4.1f, "every key lasts as long", len0);
        if (mode == 2) check(vowel < 0.16, "the vowel stays where it was", vowel);
    }
    // loops
    double jump = 0, dip = 1; int loops = 0;
    for (float m : { 45.0f, 57.0f, 69.0f })
    {
        Strip st = finishStrip(note(m, kTapeRate, 5, 20).x, kFillAuto, 0.5f);
        loops += st.loopB > 0;
        if (!st.loopB) continue;
        auto at = [&](int i) { return i < st.loopB ? st.d[(size_t)i] : st.d[(size_t)(st.loopA + i - st.loopB)]; };
        double top = 1, j = 0;
        for (int i = st.loopA; i < st.loopB - 3; ++i) top = std::max(top, std::fabs((double)at(i + 2) - 2 * at(i + 1) + at(i)));
        for (int i = st.loopB - 3; i < st.loopB + 2; ++i) j = std::max(j, std::fabs((double)at(i + 2) - 2 * at(i + 1) + at(i)));
        jump = std::max(jump, j / top);
        auto rms = [&](int a) { double e = 0; for (int i = 0; i < 1200; ++i) e += (double)at(a + i) * at(a + i); return std::sqrt(e / 1200); };
        const double mean = rms(st.loopA + 3000);
        for (int a = st.loopB - 9000; a < st.loopB + 2000; a += 600) dip = std::min(dip, rms(a) / mean);
    }
    check(loops == 3, "held notes get a loop", loops);
    check(jump <= 1.05, "no step at the seam (against the wave's own)", jump);
    check(dip > 0.6, "no hole in the join", dip);
    std::vector<float> pluck = note(57, kTapeRate, 3, 0).x; for (size_t i = 0; i < pluck.size(); ++i) pluck[i] *= std::exp(-(float)i / 9000);
    check(finishStrip(pluck, kFillAuto, 0.5f).loopB == 0, "a pluck is played once", 0);
    std::puts(bad ? "FAILED" : "ALL PASS");
    return bad != 0;
}
