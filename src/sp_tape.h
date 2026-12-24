// sp_tape.h - making tapes. One recording (or a folder of them) in, a tape for every key out.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
//
// The real machine needed a player to record every one of its 35 notes. Here one sample is enough: its pitch is
// measured, then it is "printed" once for every third key (twelve strips), and the engine bends each strip by a
// semitone at most. Three ways to reach the pitch of a key:
//   Tape Speed    the tape is run faster or slower: higher keys are shorter and smaller, like any varispeed
//   Same Length   a phase vocoder keeps the time, so every key lasts as long and vibrato keeps its rate
//   Keep Voice    the same, and the formants stay where they were, so a singer does not turn into a chipmunk
// Then each strip is levelled, coloured like tape, and given a loop where the note is steady.
//
// The factory tapes (tools/make_tapes.py) go through this same code. Worker thread or tools only: it allocates.

#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace sp {

constexpr int kKeyCount = 35, kLowKey = 43, kHighKey = 77;   // G2 .. F5
constexpr int kRoots = 12, kGuard = 4;
constexpr float kTapeRate = 24000.0f, kStripSeconds = 8.0f, kMaxSeconds = 16.0f;
constexpr double kPiD = 3.14159265358979323846;

enum PitchMode { kSpeedMode, kSameMode, kVoiceMode };
enum FillMode { kFillAuto, kFillOnce, kFillLoop };

struct Audio                                             // one recording, mono (a tape track is)
{
    std::vector<float> x;
    float rate = 44100.0f;
    std::string name, path;
    double fileSeconds = 0;
};

struct Strip
{
    std::vector<int16_t> d;                              // n frames and kGuard more, so the reader may look ahead
    int n = 0, loopA = 0, loopB = 0;                     // loopB 0: no loop
};

struct Tape
{
    std::string name;
    float rate = kTapeRate, root = 60.0f;
    bool pitched = true;
    std::vector<Strip> strips;
    int strip[kKeyCount];                                // -1: nothing on this key
    float ratio[kKeyCount];
};

struct Source { Audio a; float midi = 60.0f; bool pitched = false; };

// ---- FFT ------------------------------------------------------------------------------------------------------------
class Fft
{
public:
    explicit Fft(int size) : n(size), tw((size_t)size / 2), rev((size_t)size)
    {
        for (int i = 0; i < n / 2; ++i) tw[(size_t)i] = { (float)std::cos(2 * kPiD * i / n), (float)-std::sin(2 * kPiD * i / n) };
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[(size_t)i] = r; }
    }
    void run(std::complex<float>* a, bool inverse) const
    {
        for (int i = 0; i < n; ++i) if (rev[(size_t)i] > i) std::swap(a[i], a[rev[(size_t)i]]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len / 2, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < half; ++k)
                {
                    const std::complex<float> w = tw[(size_t)(k * step)];
                    const float wi = inverse ? -w.imag() : w.imag();
                    const float br = a[i + k + half].real(), bi = a[i + k + half].imag();
                    const float tr = br * w.real() - bi * wi, ti = br * wi + bi * w.real();
                    const float ar = a[i + k].real(), ai = a[i + k].imag();
                    a[i + k] = { ar + tr, ai + ti };
                    a[i + k + half] = { ar - tr, ai - ti };
                }
        }
        if (inverse) { const float g = 1.0f / (float)n; for (int i = 0; i < n; ++i) a[i] *= g; }
    }
    const int n;
private:
    std::vector<std::complex<float>> tw;
    std::vector<int> rev;
};

// ---- resampling: a windowed sinc, `step` input samples per output sample ----------------------------------------------
inline std::vector<float> resample(const std::vector<float>& x, double step, size_t maxOut)
{
    constexpr int kZeros = 16, kRes = 256;
    static const std::vector<float> table = [] {
        std::vector<float> t((size_t)(kZeros * kRes + 2));
        for (size_t i = 0; i < t.size(); ++i)
        {
            const double u = (double)i / kRes, w = u / kZeros;
            const double win = w >= 1.0 ? 0.0 : 0.42 + 0.5 * std::cos(kPiD * w) + 0.08 * std::cos(2 * kPiD * w);
            t[i] = (float)((u == 0.0 ? 1.0 : std::sin(kPiD * u) / (kPiD * u)) * win);
        }
        return t;
    }();
    const double fc = std::min(1.0, 1.0 / step) * 0.95;
    const size_t n = std::min(maxOut, (size_t)((double)x.size() / step));
    std::vector<float> y(n);
    const double reach = kZeros / fc;
    for (size_t i = 0; i < n; ++i)
    {
        const double c = (double)i * step;
        const long a = std::max(0L, (long)std::ceil(c - reach)), b = std::min((long)x.size() - 1, (long)std::floor(c + reach));
        float s = 0.0f;
        for (long k = a; k <= b; ++k)
        {
            const float u = (float)(std::fabs((double)k - c) * fc * kRes);
            const int q = (int)u;
            const float f = u - (float)q;
            s += x[(size_t)k] * (table[(size_t)q] + (table[(size_t)q + 1] - table[(size_t)q]) * f);
        }
        y[i] = (float)(s * fc);
    }
    return y;
}

// ---- how high is it -------------------------------------------------------------------------------------------------
// The normalised square difference (McLeod) over many windows of the loud part; the answer is the average of the ones
// that agree. False when too few of them hear a pitch (drums, noise, most chords).
inline bool detectPitch(const Audio& in, float& midi)
{
    const double dec = std::max(1.0, (double)in.rate / 12000.0);
    const std::vector<float> x = dec > 1.01 ? resample(in.x, dec, 12000 * 8) : in.x;
    const double sr = in.rate / dec;
    constexpr int W = 1024, N = 2048;
    if (x.size() < (size_t)W + 8) return false;
    static const Fft fft(N);
    const int hops = (int)std::min<size_t>(48, (x.size() - W) / 256 + 1);
    const double hop = hops > 1 ? (double)(x.size() - W) / (hops - 1) : 0.0;
    std::vector<double> level((size_t)hops);
    double top = 0;
    for (int h = 0; h < hops; ++h)
    {
        const float* p = &x[(size_t)(h * hop)];
        double e = 0;
        for (int i = 0; i < W; ++i) e += (double)p[i] * p[i];
        level[(size_t)h] = e;
        top = std::max(top, e);
    }
    std::vector<std::complex<float>> z((size_t)N);
    std::vector<double> found;
    int loud = 0;
    for (int h = 0; h < hops; ++h)
    {
        if (level[(size_t)h] < 0.03 * top || top <= 0) continue;
        ++loud;
        const float* p = &x[(size_t)(h * hop)];
        double mean = 0;
        for (int i = 0; i < W; ++i) mean += p[i];
        mean /= W;
        for (int i = 0; i < N; ++i) z[(size_t)i] = i < W ? std::complex<float>((float)(p[i] - mean), 0) : std::complex<float>(0, 0);
        fft.run(z.data(), false);
        for (auto& v : z) v = std::norm(v);
        fft.run(z.data(), true);
        double m = 0;
        for (int i = 0; i < W; ++i) m += 2.0 * (p[i] - mean) * (p[i] - mean);
        const int hi = std::min(W - 200, (int)(sr / 38.0)), lo = std::max(3, (int)(sr / 2200.0));
        std::vector<double> q((size_t)hi + 1);
        for (int t = 0; t <= hi; ++t)
        {
            q[(size_t)t] = m > 1e-12 ? 2.0 * z[(size_t)t].real() / m : 0.0;
            const double a = p[t] - mean, b = p[W - 1 - t] - mean;
            m -= a * a + b * b;
        }
        int t = 1;
        while (t < hi && q[(size_t)t] > 0) ++t;             // past the peak at zero
        // a high note's period falls between two samples: the height of a peak is that of the curve through it
        auto top3 = [&](int k) { const double a = q[(size_t)k - 1], b = q[(size_t)k], c = q[(size_t)k + 1], d = a - 2 * b + c; return b >= a && b >= c && d < -1e-12 ? std::min(1.0, b - (a - c) * (a - c) / (8 * d)) : b; };
        double best = 0;
        for (int k = std::max(std::max(t, lo), 1); k < hi; ++k) best = std::max(best, top3(k));
        if (best < 0.72) continue;
        for (int k = std::max(std::max(t, lo), 1); k < hi; ++k)
            if (top3(k) >= (k < 24 ? 0.86 : 0.92) * best && q[(size_t)k] >= q[(size_t)k - 1] && q[(size_t)k] >= q[(size_t)k + 1])
            {
                const double a = q[(size_t)k - 1], b = q[(size_t)k], c = q[(size_t)k + 1], d = a - 2 * b + c;
                double lag = k + (std::fabs(d) > 1e-12 ? 0.5 * (a - c) / d : 0.0);
                // several periods away the same peak says it more exactly
                for (int mul = 2; mul <= 8 && lag * mul < hi - 2; mul *= 2)
                {
                    int at = (int)std::lround(lag * mul);
                    for (int g = 0; g < 3; ++g) { if (q[(size_t)at + 1] > q[(size_t)at]) ++at; else if (q[(size_t)at - 1] > q[(size_t)at]) --at; }
                    if (at >= hi - 1 || q[(size_t)at] < 0.8 * best) break;
                    const double a2 = q[(size_t)at - 1], b2 = q[(size_t)at], c2 = q[(size_t)at + 1], d2 = a2 - 2 * b2 + c2;
                    const double l2 = (at + (std::fabs(d2) > 1e-12 ? 0.5 * (a2 - c2) / d2 : 0.0)) / mul;
                    if (std::fabs(l2 / lag - 1.0) > 0.03) break;
                    lag = l2;
                }
                found.push_back(69.0 + 12.0 * std::log2(sr / lag / 440.0));
                break;
            }
    }
    if (found.size() < 2 && !(found.size() == 1 && loud == 1)) return false;
    std::vector<double> s = found;
    std::sort(s.begin(), s.end());
    const double mid = s[s.size() / 2];
    double sum = 0;
    int agree = 0;
    for (double v : found) if (std::fabs(v - mid) < 0.7) { sum += v; ++agree; }
    if (agree * 100 < loud * 45) return false;
    midi = (float)(sum / agree);
    return true;
}

// "Flute_C#4_v2" -> 61 (C3 = 60, as the MPC names them). -1 when there is no note in the name.
inline int noteInName(const std::string& s)
{
    static const int semi[7] = { 9, 11, 0, 2, 4, 5, 7 };                   // A .. G
    int found = -1;
    for (size_t i = 0; i < s.size(); ++i)
    {
        const char c = s[i] >= 'a' && s[i] <= 'g' ? (char)(s[i] - 32) : s[i];
        if (c < 'A' || c > 'G') continue;
        if (i > 0 && ((s[i - 1] >= 'a' && s[i - 1] <= 'z') || (s[i - 1] >= 'A' && s[i - 1] <= 'Z'))) continue;
        size_t k = i + 1;
        int n = semi[c - 'A'];
        if (k < s.size() && (s[k] == '#' || s[k] == 's')) { ++n; ++k; } else if (k < s.size() && s[k] == 'b') { --n; ++k; }
        bool minus = false;
        if (k < s.size() && s[k] == '-' && k + 1 < s.size() && s[k + 1] >= '1' && s[k + 1] <= '2') { minus = true; ++k; }
        if (k >= s.size() || s[k] < '0' || s[k] > '8') continue;
        if (k + 1 < s.size() && s[k + 1] >= '0' && s[k + 1] <= '9') continue;     // "D64" is no note
        found = n + 12 * ((minus ? -(s[k] - '0') : s[k] - '0') + 2);
    }
    return found >= 0 && found < 128 ? found : -1;
}

// ---- time stretch: a phase vocoder with locked peaks ------------------------------------------------------------------
// `s` times longer, same pitch. With `formant` != 1 the spectrum's outline is moved so that a later speed-up by that
// ratio puts it back where it was.
inline std::vector<float> stretch(const std::vector<float>& x, float rate, double s, double formant, float f0, size_t maxOut)
{
    using C = std::complex<float>;
    int N = 512;
    while (N < (int)(rate * 0.06f)) N *= 2;                               // 2048 at 24 kHz
    const int H = N / 4, half = N / 2;
    const Fft fft(N);
    std::vector<float> win((size_t)N), mag((size_t)half + 1), acc((size_t)half + 2), env((size_t)half + 1);
    for (int i = 0; i < N; ++i) win[(size_t)i] = (float)(0.5 - 0.5 * std::cos(2 * kPiD * i / N));
    const size_t outN = std::min(maxOut, (size_t)((double)x.size() * s));
    std::vector<float> y(outN + (size_t)N, 0.0f);
    std::vector<C> z((size_t)N), X((size_t)half + 1), B((size_t)half + 1), Y((size_t)half + 1), prev((size_t)half + 1);
    std::vector<int> peaks;
    bool first = true;
    for (long at = -(long)half; at < (long)outN; at += H)
    {
        const long c = (long)std::lround((double)(at + half) / s) - half;     // the same moment in the source
        auto in = [&](long i) { return i >= 0 && i < (long)x.size() ? x[(size_t)i] : 0.0f; };
        for (int i = 0; i < N; ++i) z[(size_t)i] = C(in(c + i) * win[(size_t)i], in(c + i - H) * win[(size_t)i]);
        fft.run(z.data(), false);                                             // two real frames in one transform
        double ea = 0, eb = 0;
        for (int k = 0; k <= half; ++k)
        {
            const C a = z[(size_t)k], b = std::conj(z[(size_t)((N - k) & (N - 1))]);
            X[(size_t)k] = 0.5f * (a + b);
            const C d = 0.5f * (a - b);
            B[(size_t)k] = C(d.imag(), -d.real());
            mag[(size_t)k] = std::abs(X[(size_t)k]);
            ea += (double)mag[(size_t)k] * mag[(size_t)k];
            eb += (double)std::norm(B[(size_t)k]);
        }
        const bool hit = first || ea > 6.0 * eb;                              // an attack: start the phases afresh
        if (hit) Y = X;
        else
        {
            peaks.clear();
            for (int k = 1; k < half; ++k)
            {
                const float m = mag[(size_t)k];
                if (m >= mag[(size_t)k - 1] && m > mag[(size_t)k + 1] && (k < 2 || m >= mag[(size_t)k - 2]) && (k + 2 > half || m >= mag[(size_t)k + 2])) peaks.push_back(k);
            }
            if (peaks.empty()) Y = X;
            int from = 0;
            for (size_t q = 0; q < peaks.size(); ++q)
            {
                const int p = peaks[q];
                const int to = q + 1 < peaks.size() ? (p + peaks[q + 1]) / 2 : half;
                C r = prev[(size_t)p] * std::conj(B[(size_t)p]);
                const float a = std::abs(r);
                r = a > 1e-20f ? r / a : C(1, 0);
                for (int k = from; k <= to; ++k) Y[(size_t)k] = X[(size_t)k] * r;
                from = to + 1;
            }
        }
        prev = Y;
        first = false;
        if (formant != 1.0)
        {
            const int w = std::max(3, (int)(f0 * 0.75f * (float)N / rate));
            acc[0] = 0;
            for (int k = 0; k <= half; ++k) acc[(size_t)k + 1] = acc[(size_t)k] + mag[(size_t)k] * mag[(size_t)k];
            for (int k = 0; k <= half; ++k)
            {
                const int a = std::max(0, k - w), b = std::min(half, k + w);
                env[(size_t)k] = std::sqrt(std::max(0.0f, acc[(size_t)b + 1] - acc[(size_t)a]) / (float)(b - a + 1)) + 1e-9f;
            }
            const float floor_ = 1e-4f * *std::max_element(env.begin(), env.end());
            for (int k = 0; k <= half; ++k)
            {
                const double t = k * formant;
                float e = floor_;
                if (t < half) { const int q = (int)t; const float f = (float)(t - q); e = env[(size_t)q] + (env[(size_t)q + 1] - env[(size_t)q]) * f; }
                Y[(size_t)k] *= std::min(12.0f, std::max(0.05f, (e + floor_) / (env[(size_t)k] + floor_)));
            }
        }
        for (int k = 0; k <= half; ++k) z[(size_t)k] = Y[(size_t)k];
        for (int k = 1; k < half; ++k) z[(size_t)(N - k)] = std::conj(Y[(size_t)k]);
        fft.run(z.data(), true);
        for (int i = 0; i < N; ++i)
        {
            const long o = at + i;
            if (o >= 0 && o < (long)y.size()) y[(size_t)o] += z[(size_t)i].real() * win[(size_t)i] * (2.0f / 3.0f);
        }
    }
    y.resize(outN);
    return y;
}

// the source, at the pitch of `target`, at the tape's rate
inline std::vector<float> atPitch(const Source& s, float target, int mode)
{
    const size_t want = (size_t)(kStripSeconds * kTapeRate) + 4096;
    const double ratio = s.pitched ? std::exp2(((double)target - s.midi) / 12.0) : 1.0;
    if (mode == kSpeedMode || std::fabs(std::log2(ratio)) < 1.05 / 12.0)
        return resample(s.a.x, ratio * s.a.rate / kTapeRate, want);
    const bool voice = mode == kVoiceMode;
    // what will end above the tape's own top is not worth working on
    std::vector<float> less;
    const std::vector<float>* x = &s.a.x;
    double rate = s.a.rate;
    const double need = std::max(8000.0, voice ? std::max(1.0, 1.0 / ratio) * kTapeRate : kTapeRate / ratio);
    if (rate > need * 1.3) { less = resample(s.a.x, rate / need, (size_t)(need * kMaxSeconds)); x = &less; rate = need; }
    const float f0 = (float)(440.0 * std::exp2((s.midi - 69.0) / 12.0));
    const std::vector<float> longer = stretch(*x, (float)rate, ratio, voice ? ratio : 1.0, f0, (size_t)((kStripSeconds + 0.5) * rate * ratio));
    return resample(longer, ratio * rate / kTapeRate, want);
}

// drop the silence before the first sound
inline void trimStart(Audio& a, float threshold)
{
    float pk = 0;
    for (float v : a.x) pk = std::max(pk, std::fabs(v));
    size_t i = 0;
    while (i < a.x.size() && std::fabs(a.x[i]) < threshold * pk) ++i;
    const size_t lead = (size_t)(0.004f * a.rate);
    if (i > lead) a.x.erase(a.x.begin(), a.x.begin() + (long)(i - lead));
}

// ---- finishing a strip: level, tape colour, a loop --------------------------------------------------------------------
// A steady stretch of the note, joined where the wave matches itself best. False when there is none.
inline bool findLoop(std::vector<float>& y, int& loopA, int& loopB)
{
    const int n = (int)y.size(), hop = 480;
    const int frames = n / hop;
    if (n < 3600 || frames < 6) return false;
    std::vector<float> e((size_t)frames);
    for (int f = 0; f < frames; ++f) { double s = 0; for (int i = 0; i < hop; ++i) s += (double)y[(size_t)(f * hop + i)] * y[(size_t)(f * hop + i)]; e[(size_t)f] = (float)std::sqrt(s / hop); }
    std::vector<float> o = e;
    std::sort(o.begin(), o.end());
    const float steady = o[(size_t)(frames * 6 / 10)];
    int last = frames - 1;
    while (last > 4 && e[(size_t)last] < 0.6f * steady) --last;              // before the player lets go
    const int B = std::max(3000, (int)((double)last * hop * 0.96));
    if (B >= n - 8) return false;
    const int w = std::min(1200, B / 5);
    // coarse, on every fourth sample, then exact
    auto match = [&](int a, int step) {
        double c = 0, p = 1e-9, q = 1e-9;
        for (int i = -w; i < w / 4; i += step)
        {
            if (B + i >= n) break;
            const double u = y[(size_t)(a + i)], v = y[(size_t)(B + i)];
            c += u * v; p += u * u; q += v * v;
        }
        return c / std::sqrt(p * q);
    };
    const int lo = std::max(w + 8, (int)(0.22 * B)), hi = (int)(0.62 * B);
    if (hi <= lo) return false;
    int A = lo;
    double best = -2;
    const int stride = std::max(3, (hi - lo) / 9000);
    for (int a = lo; a < hi; a += stride) { const double m = match(a, 5); if (m > best) { best = m; A = a; } }
    for (int a = std::max(lo, A - stride); a <= A + stride; ++a) { const double m = match(a, 1); if (m >= best || a == std::max(lo, A - stride)) { best = m; A = a; } }
    const int fade = std::max(64, std::min(std::min((int)(0.35 * kTapeRate), A - 4), (B - A) / 2));
    const float rho = (float)std::max(0.0, best);
    for (int i = 0; i < fade; ++i)
    {
        const float t = (float)(i + 1) / (float)fade, u = 1.0f - t;
        const float g = 1.0f / std::sqrt(t * t + u * u + 2.0f * t * u * rho);
        float& v = y[(size_t)(B - fade + i)];
        v = g * (v * u + y[(size_t)(A - fade + i)] * t);
    }
    y.resize((size_t)B);
    loopA = A; loopB = B;
    return true;
}

inline Strip finishStrip(std::vector<float> y, int fill, float colour)
{
    Strip st;
    if (y.size() > (size_t)(kStripSeconds * kTapeRate)) y.resize((size_t)(kStripSeconds * kTapeRate));
    if (y.size() < 64) y.resize(64, 0.0f);
    // level: the loudest second
    const size_t w = std::min(y.size(), (size_t)kTapeRate), hop = std::max<size_t>(1, w / 4);
    double top = 1e-12;
    for (size_t a = 0; a + w <= y.size(); a += hop) { double s = 0; for (size_t i = 0; i < w; ++i) s += (double)y[a + i] * y[a + i]; top = std::max(top, s / (double)w); }
    float g = (float)(0.15 / std::sqrt(top));
    float pk = 0;
    for (float v : y) pk = std::max(pk, std::fabs(v));
    g = std::min(g, 1.6f / std::max(pk, 1e-6f));                            // a click should not be blown up
    // tape: it leans on the loud parts, loses the very top, gains a little at the bottom
    const float drive = 0.6f + 2.2f * colour, back = 1.0f / drive;
    const float hz = 11000.0f - 5200.0f * colour;
    const float c = 1.0f - std::exp(-2.0f * (float)kPiD * hz / kTapeRate), b = 1.0f - std::exp(-2.0f * (float)kPiD * 110.0f / kTapeRate);
    float l1 = 0, l2 = 0, low = 0, dcx = 0, dcy = 0;
    for (float& v : y)
    {
        const float dc = v * g - dcx + 0.9985f * dcy; dcx = v * g; dcy = dc;
        low += b * (dc - low);
        const float t = std::tanh(drive * (dc + 0.22f * colour * low)) * back;
        l1 += c * (t - l1); l2 += c * (l1 - l2);
        v = l2 + (1.0f - colour) * (t - l2) * 0.6f;                         // less colour: more of the top comes back
    }
    bool loop = fill == kFillLoop;
    if (fill == kFillAuto)
    {
        // does it hold, or does it die away?
        const size_t n = y.size(), q = n / 10;
        double a = 1e-12, z = 0;
        for (size_t k = 0; k < 7; ++k) { double s = 0; for (size_t i = 0; i < q; ++i) s += (double)y[k * q + i] * y[k * q + i]; a = std::max(a, s); }
        for (size_t i = 0; i < q; ++i) z += (double)y[7 * q + i] * y[7 * q + i];
        loop = z > 0.09 * a && n > (size_t)(0.15f * kTapeRate);
    }
    if (loop) loop = findLoop(y, st.loopA, st.loopB);
    if (!loop)
    {
        st.loopA = st.loopB = 0;
        const size_t f = std::min(y.size() / 4, (size_t)(0.02f * kTapeRate));    // no click where the recording ends
        for (size_t i = 0; i < f; ++i) y[y.size() - 1 - i] *= (float)i / (float)f;
    }
    st.n = (int)y.size();
    st.d.resize(y.size() + kGuard);
    auto q16 = [](float v) { return (int16_t)std::lround(std::max(-1.0f, std::min(1.0f, v)) * 32000.0f); };
    for (size_t i = 0; i < y.size(); ++i) st.d[i] = q16(y[i]);
    for (int i = 0; i < kGuard; ++i) st.d[y.size() + (size_t)i] = loop ? st.d[(size_t)(st.loopA + i)] : (int16_t)0;
    return st;
}

inline float rootOf(int k) { return (float)(kLowKey + 1 + 3 * k); }           // 44, 47 .. 77
inline void mapKeys(Tape& t)
{
    for (int k = 0; k < kKeyCount; ++k)
    {
        const int r = std::min(kRoots - 1, k / 3);
        t.strip[k] = r;
        t.ratio[k] = std::exp2(((float)(kLowKey + k) - rootOf(r)) / 12.0f);
    }
}

struct PrintJob
{
    int mode = kSameMode, fill = kFillAuto;
    float colour = 0.5f;
};

// the recording nearest to a key: a little rather from below than from above
inline const Source* nearest(const std::vector<Source>& s, float target)
{
    const Source* b = nullptr;
    float d = 1e9f;
    for (const Source& q : s) { const float e = target >= q.midi ? target - q.midi : 1.2f * (q.midi - target); if (e < d) { d = e; b = &q; } }
    return b;
}

// All strips from one or many recordings. `step` hears how far it is and says whether to go on; `fetch` reads the
// recording of a source that came without one (a folder is not held in memory as a whole).
template <class Step, class Fetch>
std::shared_ptr<Tape> printTape(const std::vector<Source>& src, const PrintJob& job, Step&& step, Fetch&& fetch)
{
    if (src.empty()) return nullptr;
    auto t = std::make_shared<Tape>();
    t->name = src[0].a.name;
    size_t tuned = 0;
    for (const Source& s : src) tuned += s.pitched;
    if (src.size() > 1 && tuned * 2 < src.size())
    {
        // a folder of noises, hits or phrases: one to a key, as they are, from the lowest key up
        t->pitched = false;
        const int n = (int)std::min<size_t>(src.size(), kKeyCount);
        for (int k = 0; k < kKeyCount; ++k) { t->strip[k] = k < n ? k : -1; t->ratio[k] = 1.0f; }
        for (int k = 0; k < n; ++k)
        {
            if (!step(k, n)) return nullptr;
            Source s = src[(size_t)k];
            if (s.a.x.empty() && !fetch(s)) s.a.x.assign(64, 0.0f);
            s.pitched = false;
            t->strips.push_back(finishStrip(atPitch(s, 60.0f, kSpeedMode), job.fill, job.colour));
        }
        return t;
    }
    std::vector<Source> use;
    for (const Source& s : src) if (s.pitched || src.size() == 1) use.push_back(s);
    t->pitched = tuned > 0;
    t->root = use[0].midi;
    mapKeys(*t);
    const Source* had = nullptr;
    Source one;
    for (int r = 0; r < kRoots; ++r)
    {
        if (!step(r, kRoots)) return nullptr;
        const Source* q = nearest(use, rootOf(r));
        if (q != had) { one = *q; had = q; if (one.a.x.empty() && !fetch(one)) one.a.x.assign(64, 0.0f); }
        one.pitched = true;                                                    // a drum still follows the keys, from its Root
        t->strips.push_back(finishStrip(atPitch(one, rootOf(r), job.mode), job.fill, job.colour));
    }
    return t;
}

// ---- factory tapes on disk ----------------------------------------------------------------------------------------------
inline bool saveTape(const std::string& path, const Tape& t)
{
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const int32_t head[4] = { 0x31545053, (int32_t)t.rate, (int32_t)t.strips.size(), t.pitched };    // "SPT1"
    bool ok = std::fwrite(head, 4, 4, f) == 4 && std::fwrite(t.strip, 4, kKeyCount, f) == kKeyCount && std::fwrite(t.ratio, 4, kKeyCount, f) == kKeyCount;
    for (const Strip& s : t.strips) { const int32_t h[3] = { s.n, s.loopA, s.loopB }; ok = ok && std::fwrite(h, 4, 3, f) == 3; }
    for (const Strip& s : t.strips) ok = ok && std::fwrite(s.d.data(), 2, s.d.size(), f) == s.d.size();
    return std::fclose(f) == 0 && ok;
}
inline std::shared_ptr<Tape> loadTape(const std::string& path)
{
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return nullptr;
    auto t = std::make_shared<Tape>();
    int32_t head[4] = {};
    bool ok = std::fread(head, 4, 4, f) == 4 && head[0] == 0x31545053 && head[1] >= 8000 && head[1] <= 96000 && head[2] >= 1 && head[2] <= kKeyCount
              && std::fread(t->strip, 4, kKeyCount, f) == kKeyCount && std::fread(t->ratio, 4, kKeyCount, f) == kKeyCount;
    if (ok)
    {
        t->rate = (float)head[1];
        t->pitched = head[3] != 0;
        t->strips.resize((size_t)head[2]);
        for (int k = 0; k < kKeyCount; ++k) ok = ok && t->strip[k] >= -1 && t->strip[k] < head[2] && t->ratio[k] > 0.2f && t->ratio[k] < 5.0f;
        for (Strip& s : t->strips)
        {
            int32_t h[3] = {};
            ok = ok && std::fread(h, 4, 3, f) == 3 && h[0] > 0 && h[0] <= head[1] * 20 && h[1] >= 0 && h[2] >= 0 && h[2] <= h[0] && (h[2] == 0 || h[1] < h[2]);
            s.n = h[0]; s.loopA = h[1]; s.loopB = h[2];
        }
        for (Strip& s : t->strips) if (ok) { s.d.resize((size_t)s.n + kGuard); ok = std::fread(s.d.data(), 2, s.d.size(), f) == s.d.size(); }
    }
    std::fclose(f);
    return ok ? t : nullptr;
}

}  // namespace sp
