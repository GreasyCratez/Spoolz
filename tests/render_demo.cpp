// render_demo.cpp - renders the Spoolz demo: a run of short sections, each played on one factory program and each
// showing one thing the instrument does, into one stereo 48 kHz 16-bit WAV, so the sound can be heard before the
// plugin is installed. Uses the same engine and the same programs the plugin ships (src/spool_*.h), nothing else.
// The music (chords and tunes) is written for this demo.
//
// Build and run (from the project folder):
//   g++ -std=c++17 -O2 -Wall -Wextra -Wshadow -Werror -Isrc tests/render_demo.cpp -o build/render_demo
//   ./build/render_demo build/spoolz-demo.wav
//   ffmpeg -y -i build/spoolz-demo.wav -c:a libmp3lame -b:a 192k -ar 48000 -ac 2 docs/demo/spoolz-demo.mp3
//
// It prints each section's start time, peak, RMS and left/right balance, and checks what it can by numbers: nothing
// over -1 dBFS, no section silent where it should sound, the default program within 3 dB left/right, and digital
// silence (every 16-bit sample 0) once a held strip has run out and the other keys are up. Exit code 1 if one fails.
//
// SPDX-License-Identifier: MIT
#include "spool_engine.h"
#include "spool_params.h"
#include "spool_programs.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace spz;
static const float FS = 48000.0f;
static const int B = 128;                 // frames per render call, like a host block
using Sig = std::vector<float>;

// ---- events --------------------------------------------------------------------------------------------------------
struct Ev { float t; bool on; int note; };
using Evs = std::vector<Ev>;

static void note(Evs& e, float t, int n, float dur) { e.push_back({ t, true, n }); e.push_back({ t + dur, false, n }); }
static void chord(Evs& e, float t, float dur, std::initializer_list<int> ns) { for (int n : ns) note(e, t, n, dur); }
// a tune: {onset, note, length} triples
struct N { float t; int n; float d; };
static void tune(Evs& e, std::initializer_list<N> ns) { for (const N& x : ns) note(e, x.t, x.n, x.d); }

// ---- one section ---------------------------------------------------------------------------------------------------
struct Section
{
    const char* program;
    const char* shows;
    float dur;                 // seconds rendered (the tail included)
    Evs evs;
    int watchRunOut = -1;      // a held note whose strip should run out and stop dead
    float silenceUntil = 0.0f; // ... and digital silence from shortly after its run-out until this time (s)
    int watchRepress = -1;     // a note pressed again: print where its strip was
};

static const ProgDef* findProgram(const char* name)
{
    for (const auto& p : programs()) if (std::strcmp(p.name, name) == 0) return &p;
    return nullptr;
}

static float db(float a) { return 20.0f * std::log10(std::max(a, 1e-12f)); }
static float rms(const Sig& x, size_t a, size_t b)
{
    double s = 0;
    for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
    return (float)std::sqrt(s / (double)std::max<size_t>(1, b - a));
}

struct Rendered { Sig L, R; float runOutAt = -1.0f; float reStripPos = -1.0f; int reStripState = -1; };

static Rendered render(const Section& sec)
{
    Rendered out;
    const ProgDef* p = findProgram(sec.program);
    const std::vector<float> v = programValues(*p);
    const spe::Settings s = toSettings(v.data());
    std::unique_ptr<spe::Engine> e(new spe::Engine());   // a fresh engine per section (the strips all start home)
    e->prepare(FS);
    e->set(s);
    Evs evs = sec.evs;
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
    const int n = (int)(sec.dur * FS);
    out.L.assign((size_t)n, 0.0f); out.R.assign((size_t)n, 0.0f);
    size_t k = 0;
    for (int i = 0; i < n; i += B)
    {
        while (k < evs.size() && evs[k].t * FS <= (float)i)
        {
            const Ev& ev = evs[k++];
            if (ev.on)
            {
                if (ev.note == sec.watchRepress && out.reStripState < 0 && e->stripPos(ev.note) > 0.0f)
                {
                    out.reStripPos = e->stripPos(ev.note);
                    out.reStripState = e->stripState(ev.note);
                }
                e->noteOn(ev.note, 100);
            }
            else
                e->noteOff(ev.note);
        }
        const int m = std::min(B, n - i);
        e->set(s);
        e->render(out.L.data() + i, out.R.data() + i, m);
        if (sec.watchRunOut >= 0 && out.runOutAt < 0.0f && e->voiceRanOut(sec.watchRunOut)) out.runOutAt = (float)i / FS;
    }
    return out;
}

// ---- the demo --------------------------------------------------------------------------------------------------------
static std::vector<Section> demo()
{
    std::vector<Section> list;

    // 1. the default program: slow chords on the flute track with a tune on top (G major)
    {
        Section s{ "Field Flutes", "slow chords and a tune (the default program)", 11.2f, {} };
        chord(s.evs, 0.0f, 2.7f, { 43, 50, 54, 59 });        // Gmaj7
        chord(s.evs, 2.6f, 2.7f, { 47, 52, 55, 62 });        // Em7 over B
        chord(s.evs, 5.2f, 2.7f, { 48, 52, 55, 59 });        // Cmaj7
        chord(s.evs, 7.8f, 2.9f, { 50, 54, 57, 62 });        // D
        tune(s.evs, { { 0.4f, 71, 0.9f }, { 1.3f, 74, 0.6f }, { 1.9f, 76, 1.2f }, { 3.1f, 74, 0.5f }, { 3.6f, 71, 0.5f },
                      { 4.1f, 69, 1.0f }, { 5.2f, 67, 0.7f }, { 5.9f, 71, 0.6f }, { 6.5f, 72, 1.2f }, { 7.7f, 71, 0.5f },
                      { 8.2f, 69, 0.6f }, { 8.8f, 67, 0.5f }, { 9.3f, 66, 1.5f } });
        list.push_back(s);
    }
    // 2. strings: a B minor chord held past the end of its tape; every strip stops dead, the keys are still down
    {
        Section s{ "Violin Frame", "a held chord runs out of tape at 8 s and stops dead", 9.6f, {} };
        chord(s.evs, 0.0f, 8.8f, { 47, 54, 57, 62, 66 });   // Bm(add11): B2 F#3 A3 D4 F#4
        tune(s.evs, { { 1.6f, 69, 0.8f }, { 2.4f, 71, 0.6f }, { 3.0f, 73, 1.4f }, { 4.6f, 71, 0.7f }, { 5.3f, 69, 1.4f } });
        s.watchRunOut = 47;
        s.silenceUntil = 8.78f;
        list.push_back(s);
    }
    // 3. choir: a low D held under moving chords; the chords come up, then the D runs out of tape: dead silence
    {
        Section s{ "Eight Voices", "one held strip runs out while the other keys are up", 10.0f, {} };
        note(s.evs, 0.0f, 50, 9.3f);                         // D3, held
        chord(s.evs, 0.0f, 2.5f, { 57, 62, 66 });            // D
        chord(s.evs, 2.4f, 2.5f, { 59, 62, 67 });            // G over D
        chord(s.evs, 4.8f, 2.2f, { 57, 61, 64, 69 });        // A over D, up at 7.0 s
        s.watchRunOut = 50;
        s.silenceUntil = 9.28f;
        list.push_back(s);
    }
    // 4. two tracks blended; the top C is let go and pressed again at once, so it picks up mid-note
    {
        Section s{ "Flute & Strings", "two tracks blended; a key re-pressed plays on from mid-strip", 6.4f, {} };
        chord(s.evs, 0.0f, 3.0f, { 48, 55, 59, 62 });        // Cmaj9 (no 3rd)
        chord(s.evs, 3.0f, 2.7f, { 45, 52, 55, 60 });        // Am7
        note(s.evs, 0.2f, 72, 2.9f);                         // C5 ... up at 3.1 s
        note(s.evs, 3.4f, 72, 1.3f);                         // ... and down again 0.3 s later
        tune(s.evs, { { 4.6f, 71, 0.5f }, { 5.1f, 69, 0.6f } });
        s.watchRepress = 72;
        list.push_back(s);
    }
    // 5. vibes: a broken chord up and down, then a chord
    {
        Section s{ "Motor Vibes", "vibraphone strips, arpeggio", 4.8f, {} };
        const int arp[] = { 52, 55, 59, 62, 66, 62, 59, 55, 53, 57, 60, 64, 67, 64, 60, 57 };   // Em9 / Fmaj7#11
        for (int i = 0; i < 16; ++i) note(s.evs, 0.21f * (float)i, arp[i], 0.42f);
        chord(s.evs, 3.4f, 0.9f, { 52, 59, 62, 66 });       // Em9
        list.push_back(s);
    }
    // 6. brass: short stabs
    {
        Section s{ "Brass Section", "brass stabs", 4.8f, {} };
        const float hit[] = { 0.0f, 0.45f, 1.2f, 1.8f, 2.25f, 3.0f };
        for (int i = 0; i < 6; ++i)
        {
            if (i < 3) chord(s.evs, hit[i], 0.28f, { 50, 57, 60, 65 });   // Dm7
            else chord(s.evs, hit[i], 0.28f, { 46, 53, 58, 62 });         // Bb
        }
        chord(s.evs, 3.5f, 0.8f, { 45, 52, 57, 61 });                    // A
        list.push_back(s);
    }
    // 7. Keys Vari: notes below G2 play the bottom strip slower, so the choir drops and stretches
    {
        Section s{ "Varispeed Choir", "keys below the range slow the bottom strip down", 5.4f, {} };
        chord(s.evs, 0.0f, 1.7f, { 31, 50 });               // G1 (the G2 strip at half speed) + D3
        chord(s.evs, 1.7f, 1.7f, { 34, 53 });               // Bb1 + F3
        chord(s.evs, 3.4f, 1.5f, { 29, 48 });               // F1 + C3
        list.push_back(s);
    }
    // 8. the wobble: a hand dragging on the flywheel
    {
        Section s{ "Hand on Flywheel", "heavy wow and drift", 5.2f, {} };
        chord(s.evs, 0.0f, 4.5f, { 48, 52, 55, 59 });       // Cmaj7
        tune(s.evs, { { 0.4f, 64, 1.7f }, { 2.1f, 67, 0.9f }, { 3.0f, 62, 1.5f } });
        list.push_back(s);
    }
    // 9. BENT: bad splices, the tape skips back and stutters
    {
        Section s{ "Bent: Splice Stutter", "BENT: bad splices stutter the choir", 5.0f, {} };
        chord(s.evs, 0.0f, 4.4f, { 45, 52, 57, 60, 64 });   // Am
        list.push_back(s);
    }
    // 10. BENT: a crank instead of the motor
    {
        Section s{ "Bent: Hand Crank", "BENT: the motor swapped for a hand crank", 4.2f, {} };
        chord(s.evs, 0.0f, 3.6f, { 43, 50, 55, 59 });       // G
        tune(s.evs, { { 0.3f, 67, 0.8f }, { 1.1f, 71, 0.8f }, { 1.9f, 74, 0.9f }, { 2.8f, 71, 0.9f } });
        list.push_back(s);
    }
    return list;
}

static bool writeWav(const char* path, const Sig& L, const Sig& R, std::vector<int16_t>& pcm)
{
    const uint32_t frames = (uint32_t)L.size();
    pcm.resize((size_t)frames * 2);
    for (uint32_t i = 0; i < frames; ++i)
    {
        pcm[2 * (size_t)i] = (int16_t)std::lround(std::clamp(L[i], -1.0f, 1.0f) * 32767.0f);
        pcm[2 * (size_t)i + 1] = (int16_t)std::lround(std::clamp(R[i], -1.0f, 1.0f) * 32767.0f);
    }
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const uint32_t dataBytes = frames * 4, rate = (uint32_t)FS, byteRate = rate * 4;
    const uint16_t fmt = 1, ch = 2, align = 4, bits = 16;
    const uint32_t riffSize = 36 + dataBytes, fmtSize = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riffSize, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&fmtSize, 4, 1, f); std::fwrite(&fmt, 2, 1, f); std::fwrite(&ch, 2, 1, f); std::fwrite(&rate, 4, 1, f);
    std::fwrite(&byteRate, 4, 1, f); std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&dataBytes, 4, 1, f);
    std::fwrite(pcm.data(), 2, pcm.size(), f);   // little-endian hosts (x86, ARM)
    return std::fclose(f) == 0;
}

int main(int argc, char** argv)
{
    const char* outPath = argc > 1 ? argv[1] : "build/spoolz-demo.wav";
    const std::vector<Section> secs = demo();
    for (const Section& s : secs)
        if (!findProgram(s.program)) { std::fprintf(stderr, "render_demo: no program \"%s\"\n", s.program); return 1; }

    const size_t gap = (size_t)(0.3f * FS);
    Sig L, R;
    std::vector<size_t> at;
    std::vector<Rendered> parts;
    for (const Section& s : secs)
    {
        parts.push_back(render(s));
        Rendered& r = parts.back();   // 15 ms fade at the cut, in case a tail is still ringing
        for (size_t i = 0, f = (size_t)(0.015f * FS); i < f && i < r.L.size(); ++i)
        {
            const float g = (float)i / (float)f;
            r.L[r.L.size() - 1 - i] *= g; r.R[r.R.size() - 1 - i] *= g;
        }
        at.push_back(L.size());
        L.insert(L.end(), parts.back().L.begin(), parts.back().L.end());
        R.insert(R.end(), parts.back().R.begin(), parts.back().R.end());
        if (&s != &secs.back()) { L.insert(L.end(), gap, 0.0f); R.insert(R.end(), gap, 0.0f); }
    }

    // one gain for the whole render: its loudest sample at -1.5 dBFS (programs keep their levels relative to each other)
    float pk = 0.0f;
    for (size_t i = 0; i < L.size(); ++i) pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
    const float target = std::pow(10.0f, -1.5f / 20.0f);
    const float gain = pk > 0.0f ? target / pk : 1.0f;
    for (size_t i = 0; i < L.size(); ++i) { L[i] *= gain; R[i] *= gain; }
    // fade the last second out
    const size_t fade = (size_t)(1.0f * FS);
    for (size_t i = 0; i < fade && i < L.size(); ++i)
    {
        const float g = (float)i / (float)fade;
        L[L.size() - 1 - i] *= g; R[R.size() - 1 - i] *= g;
    }

    std::vector<int16_t> pcm;
    if (!writeWav(outPath, L, R, pcm)) { std::fprintf(stderr, "render_demo: cannot write %s\n", outPath); return 1; }

    int fails = 0;
    std::printf("Spoolz demo: %zu sections, gain %+.1f dB to a -1.5 dBFS peak\n", secs.size(), db(gain));
    std::printf("  %-6s %-22s %7s %8s %8s  %s\n", "start", "program", "peak", "RMS", "L-R", "shows");
    for (size_t k = 0; k < secs.size(); ++k)
    {
        const Section& s = secs[k];
        const size_t a = at[k], b = a + parts[k].L.size();
        float p = 0.0f;
        for (size_t i = a; i < b; ++i) p = std::max(p, std::max(std::fabs(L[i]), std::fabs(R[i])));
        const float rl = rms(L, a, b), rr = rms(R, a, b), rlr = std::sqrt(0.5f * (rl * rl + rr * rr));
        const float bal = db(rl) - db(rr);
        std::printf("  %5.1fs %-22s %6.1f %7.1f %+7.1f   %s\n", (float)a / FS, s.program, db(p), db(rlr), bal, s.shows);
        if (db(p) > -1.0f) { ++fails; std::printf("    FAIL: peak over -1 dBFS\n"); }
        if (db(rlr) < -40.0f) { ++fails; std::printf("    FAIL: nearly silent\n"); }
        // no stretch of half a second silent while keys are still being played (the run-out sections aside)
        const float lastOn = [&] { float t = 0; for (const Ev& e : s.evs) if (e.on) t = std::max(t, e.t); return t; }();
        for (float t = 0.0f; t + 0.5f <= lastOn; t += 0.25f)
        {
            const size_t c = a + (size_t)(t * FS), d = c + (size_t)(0.5f * FS);
            const float r = std::sqrt(0.5f * (rms(L, c, d) * rms(L, c, d) + rms(R, c, d) * rms(R, c, d)));
            if (db(r) < -50.0f) { ++fails; std::printf("    FAIL: silent at %.2f s while keys are played\n", t); break; }
        }
        if (k == 0 && std::fabs(bal) > 3.0f) { ++fails; std::printf("    FAIL: the default program leans %.1f dB\n", bal); }
        if (s.watchRunOut >= 0)
        {
            const float ro = parts[k].runOutAt;
            if (ro < 0.0f) { ++fails; std::printf("    FAIL: note %d never ran out\n", s.watchRunOut); continue; }
            // from the run-out until the key comes up: the tape-end clunk and the filters ring down, then every 16-bit
            // sample must be 0 (digital silence) from at most 0.5 s after the run-out until the key is let go
            const size_t c = a + (size_t)(ro * FS), d = a + (size_t)(s.silenceUntil * FS);
            size_t last = c, nz = 0;
            for (size_t i = c; i < d; ++i) if (pcm[2 * i] != 0 || pcm[2 * i + 1] != 0) last = i + 1;
            for (size_t i = c + (size_t)(0.5f * FS); i < d; ++i) nz += (pcm[2 * i] != 0) + (pcm[2 * i + 1] != 0);
            float mx = 0.0f;
            for (size_t i = c + (size_t)(0.5f * FS); i < d; ++i) mx = std::max(mx, std::max(std::fabs(L[i]), std::fabs(R[i])));
            std::printf("    note %d's strip ran out at %.2f s; digital silence from %.2f s until the key came up at %.2f s"
                        " (float peak there %.0f dBFS)\n", s.watchRunOut, ro, (float)(last - a) / FS, s.silenceUntil, db(mx));
            const size_t c2 = c + (size_t)(0.5f * FS);
            if (d <= c2 || nz != 0) { ++fails; std::printf("    FAIL: not digital silence after the run-out\n"); }
        }
        if (s.watchRepress >= 0)
        {
            if (parts[k].reStripState < 0) { ++fails; std::printf("    FAIL: the re-pressed key started from home\n"); }
            else std::printf("    note %d pressed again with its strip at %.2f s (%s)\n", s.watchRepress, parts[k].reStripPos,
                             parts[k].reStripState == spe::kReturning ? "winding back" : "still playing");
        }
    }
    std::printf("wrote %s: %.1f s, 48 kHz 16-bit stereo, peak %.1f dBFS\n", outPath, (float)L.size() / FS, db(target));
    if (fails) std::printf("%d demo check(s) failed\n", fails);
    return fails ? 1 : 0;
}
