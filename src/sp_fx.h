// sp_fx.h - after the tape machine: shelves, ensemble, width, echo, reverb, volume, a soft ceiling.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
//
// The effects chain of GreasyCratez Strataz, unchanged.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace sp {

constexpr float kPiF = 3.14159265358979f, kTwoPi = 6.28318530717959f;

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float fastTanh(float x)
{
    if (x < -3.0f) return -1.0f;
    if (x > 3.0f) return 1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
inline float flush(float x) { return (std::fabs(x) < 1e-20f || !std::isfinite(x)) ? 0.0f : x; }
inline float envCoef(float ms, float sr) { return 1.0f - std::exp(-1.0f / (std::max(0.0003f, ms * 0.001f) * sr)); }
inline float exp2f_(float x) { return std::exp(x * 0.69314718056f); }

// ---- after the voices ------------------------------------------------------------------------------------------------
constexpr float kTiny = 1e-18f;         // -360 dB: keeps the long lines out of the denormals

struct FxSet {
    float chorus = 0, chRate = 0.45f, low = 1, high = 1, echo = 0, echoSec = 0.375f, echoFb = 0.4f, echoTone = 0.55f;
    float rmix = 0.15f, rsize = 0.6f, rdamp = 0.4f, shimmer = 0, width = 1, volume = 0.5f;
};

class Fx
{
    static constexpr int kCh = 4096, kEcho = 131072, kRev = 8192, kShim = 4096;
    float ch[2][kCh], ec[2][kEcho], rv[8][kRev], sh[kShim];
    int w = 0;
    float chPh = 0, lo[2] = {}, hi[2] = {}, ez[2] = {}, rz[8] = {}, dcx[2] = {}, dcy[2] = {}, shx = 0, shy = 0, shPh = 0, sz = 0;
    FxSet s;
    float eDel = 0, rSize = 1, modPh = 0;
    bool first = true;
    static constexpr int kAp = 2048;
    float ap[4][kAp];                                                    // the reverb's left (0, 1) and right (2, 3) all-passes
    float smear(int k, int len, float x)
    {
        const float d = ap[k][(w - len) & (kAp - 1)], v = x - 0.6f * d;
        ap[k][w & (kAp - 1)] = v;
        return d + 0.6f * v;
    }
    static void near_(float& v, float to, float c) { v += (to - v) * c; }

public:
    void reset()
    {
        std::memset(ch, 0, sizeof ch); std::memset(ec, 0, sizeof ec); std::memset(rv, 0, sizeof rv); std::memset(sh, 0, sizeof sh); std::memset(ap, 0, sizeof ap);
        std::memset(lo, 0, sizeof lo); std::memset(hi, 0, sizeof hi); std::memset(ez, 0, sizeof ez); std::memset(rz, 0, sizeof rz);
        std::memset(dcx, 0, sizeof dcx); std::memset(dcy, 0, sizeof dcy);
        w = 0; chPh = shx = shy = shPh = sz = modPh = 0; first = true;
    }

    void process(const FxSet& to, float sr, float* L, float* R, int n)
    {
        const float eTo = clampf(to.echoSec * sr, 32.0f, (float)kEcho - 8.0f);
        if (first) { s = to; eDel = eTo; rSize = 0.5f + 1.25f * to.rsize; first = false; }
        const float c = 1.0f - std::exp(-(float)n / (0.011f * sr));
        near_(s.chorus, to.chorus, c); near_(s.chRate, to.chRate, c); near_(s.low, to.low, c); near_(s.high, to.high, c);
        near_(s.echo, to.echo, c); near_(s.echoFb, to.echoFb, c); near_(s.echoTone, to.echoTone, c);
        near_(s.rmix, to.rmix, c); near_(s.rsize, to.rsize, c); near_(s.rdamp, to.rdamp, c); near_(s.shimmer, to.shimmer, c);
        near_(s.width, to.width, c);
        const float v0 = s.volume;
        near_(s.volume, to.volume, c);
        const float dv = (s.volume - v0) / (float)n;
        const float aLo = 1.0f - std::exp(-kTwoPi * 220.0f / sr), aHi = 1.0f - std::exp(-kTwoPi * 3200.0f / sr);

        // chorus: two taps a quarter turn apart
        const float p0 = kTwoPi * chPh;
        chPh += s.chRate * (float)n / sr; chPh -= std::floor(chPh);
        const float p1 = p0 + kTwoPi * s.chRate * (float)n / sr;
        const float ms = 0.001f * sr;
        float cd[2] = { (9.0f + 4.0f * std::sin(p0)) * ms, (10.5f + 4.0f * std::cos(p0)) * ms };
        const float ce[2] = { ((9.0f + 4.0f * std::sin(p1)) * ms - cd[0]) / (float)n, ((10.5f + 4.0f * std::cos(p1)) * ms - cd[1]) / (float)n };

        const float eCoef = 1.0f - std::exp(-(float)n / (0.09f * sr));   // a new echo time slides in like tape
        const float eTarget = eDel + (eTo - eDel) * eCoef, eStep = (eTarget - eDel) / (float)n;
        const float aEz = 1.0f - std::exp(-kTwoPi * (700.0f + 11000.0f * s.echoTone * s.echoTone) / sr);

        // reverb: eight lines, Householder feedback, two of them slowly moving
        static const float len[8] = { 0.0253f, 0.0297f, 0.0341f, 0.0386f, 0.0431f, 0.0497f, 0.0563f, 0.0619f };
        const float szTo = 0.5f + 1.25f * s.rsize;
        rSize += clampf(szTo - rSize, -0.0004f * (float)n / 16.0f, 0.0004f * (float)n / 16.0f);
        modPh += 0.31f * (float)n / sr; modPh -= std::floor(modPh);
        const float m0 = std::sin(kTwoPi * modPh) * 6.0f, m1 = std::cos(kTwoPi * modPh) * 6.0f;
        float rd[8], rg[8];
        const float t60 = 0.35f * std::pow(40.0f, s.rsize);
        for (int k = 0; k < 8; ++k)
        {
            rd[k] = clampf(len[k] * rSize * sr + (k == 2 ? m0 : k == 5 ? m1 : 0.0f), 16.0f, (float)kRev - 4.0f);
            rg[k] = std::pow(10.0f, -3.0f * len[k] * rSize / t60);
        }
        static const float apLen[4] = { 149.0f, 421.0f, 211.0f, 337.0f };     // samples at 44.1 kHz
        int al[4];
        for (int k = 0; k < 4; ++k) al[k] = std::min(kAp - 1, (int)(apLen[k] * sr / 44100.0f + 0.5f));
        const float aRz = 1.0f - std::exp(-kTwoPi * (900.0f + 13000.0f * (1.0f - s.rdamp) * (1.0f - s.rdamp)) / sr);
        const bool wetR = s.rmix > 0.0005f, wetE = s.echo > 0.0005f, wetC = s.chorus > 0.0005f;

        for (int i = 0; i < n; ++i)
        {
            float x[2] = { L[i], R[i] };
            for (int q = 0; q < 2; ++q)
            {
                lo[q] += (x[q] - lo[q]) * aLo; hi[q] += (x[q] - hi[q]) * aHi;
                x[q] += lo[q] * (s.low - 1.0f) + (x[q] - hi[q]) * (s.high - 1.0f);
                ch[q][w & (kCh - 1)] = x[q];
            }
            if (wetC)
            {
                for (int q = 0; q < 2; ++q)
                {
                    const float d = cd[q] + ce[q] * (float)i;
                    const int k = (int)d;
                    const float f = d - (float)k, a = ch[q][(w - k) & (kCh - 1)], b = ch[q][(w - k - 1) & (kCh - 1)];
                    x[q] = x[q] * (1.0f - 0.3f * s.chorus) + (a + (b - a) * f) * 0.75f * s.chorus;
                }
            }
            const float mid = 0.5f * (x[0] + x[1]), side = 0.5f * (x[0] - x[1]) * s.width;
            x[0] = mid + side; x[1] = mid - side;

            // echo: ping-pong
            eDel += eStep;
            {
                const int k = (int)eDel;
                const float f = eDel - (float)k;
                float y[2];
                for (int q = 0; q < 2; ++q)
                {
                    const float a = ec[q][(w - k) & (kEcho - 1)], b = ec[q][(w - k - 1) & (kEcho - 1)];
                    ez[q] += (a + (b - a) * f - ez[q]) * aEz;
                    y[q] = ez[q];
                }
                ec[0][w & (kEcho - 1)] = kTiny + 0.7f * (x[0] + x[1]) * 0.5f + 0.3f * x[0] + fastTanh(y[1]) * s.echoFb;
                ec[1][w & (kEcho - 1)] = kTiny + 0.3f * x[1] + fastTanh(y[0]) * s.echoFb;
                if (wetE) { x[0] += y[0] * s.echo; x[1] += y[1] * s.echo; }
            }
            if (wetR || s.shimmer > 0.001f)
            {
                float y[8], sum = 0.0f;
                for (int k = 0; k < 8; ++k)
                {
                    const int d = (int)rd[k];
                    const float f = rd[k] - (float)d, a = rv[k][(w - d) & (kRev - 1)], b = rv[k][(w - d - 1) & (kRev - 1)];
                    rz[k] += (a + (b - a) * f - rz[k]) * aRz;
                    y[k] = rz[k] * rg[k];
                    sum += y[k];
                }
                // shimmer: the tail an octave up, two crossfaded heads over 4096 samples
                float up = 0.0f;
                if (s.shimmer > 0.001f)
                {
                    shPh += 1.0f / (float)kShim; if (shPh >= 1.0f) shPh -= 1.0f;
                    for (int h = 0; h < 2; ++h)
                    {
                        float p = shPh + 0.5f * (float)h; if (p >= 1.0f) p -= 1.0f;
                        const int d = (int)((1.0f - p) * (float)(kShim - 8)) + 1;
                        up += sh[(w - d) & (kShim - 1)] * (1.0f - std::fabs(2.0f * p - 1.0f));
                    }
                    const float o = up - shx + 0.995f * shy; shx = up; shy = o;   // no DC round the loop
                    sz += (o - sz) * 0.45f;
                    up = fastTanh(sz) * s.shimmer * 0.55f;
                }
                sum *= 0.25f;
                const float in0 = x[0] * 0.5f + up, in1 = x[1] * 0.5f + up;
                for (int k = 0; k < 8; ++k) rv[k][w & (kRev - 1)] = kTiny + y[k] - sum + ((k & 1) ? in1 : in0) * ((k & 2) ? -1.0f : 1.0f);
                // one tail from all eight lines, then two different all-pass pairs: they change only its timing, so both sides
                // keep the same level on every note (four lines a side leaned by up to 8 dB on held notes)
                const float tail = y[0] - y[2] + y[4] - y[6] + y[1] - y[3] + y[5] - y[7];
                float wl = 0.70710678f * tail, wr = wl;
                for (int k = 0; k < 2; ++k) { wl = smear(k, al[k], wl); wr = smear(2 + k, al[2 + k], wr); }
                sh[w & (kShim - 1)] = 0.35f * tail;
                x[0] = x[0] * (1.0f - 0.35f * s.rmix) + wl * 0.8f * s.rmix;
                x[1] = x[1] * (1.0f - 0.35f * s.rmix) + wr * 0.8f * s.rmix;
            }
            const float g = v0 + dv * (float)(i + 1);
            float* out[2] = { L + i, R + i };
            for (int q = 0; q < 2; ++q)
            {
                const float o = x[q] - dcx[q] + 0.9985f * dcy[q]; dcx[q] = x[q]; dcy[q] = o;
                const float v = o * g, a = std::fabs(v);          // clean to -3 dB, then rounded off below full scale
                *out[q] = a <= 0.7f ? v : std::copysign(0.7f + 0.28f * fastTanh((a - 0.7f) / 0.28f), v);
            }
            ++w;
        }
        eDel = eTarget;
        for (int q = 0; q < 2; ++q) { lo[q] = flush(lo[q]); hi[q] = flush(hi[q]); ez[q] = flush(ez[q]); dcy[q] = flush(dcy[q]); }
        for (float& z : rz) z = flush(z);
        shy = flush(shy); sz = flush(sz);
    }
};

}  // namespace sp
