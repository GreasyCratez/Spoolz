// print_tape.cpp - makes one factory tape with the plugin's own printer (src/sp_tape.h). Fed by tools/make_tapes.py:
//   out PATH
//   colour 0..1       fill auto|once|loop       trim 0..1
//   group GAIN MODE LO0 LO1 HI0 HI1 OCTAVE      a set of recordings; it fades in from LO0 to LO1 and out from HI0 to HI1
//   src PATH [MIDI]   a WAV of the group; MIDI: its pitch, when it is known
#include "../src/sp_files.h"
#include <cstdlib>
#include <iostream>
#include <sstream>
using namespace sp;
struct Group { float gain = 1; int mode = kSameMode; float lo0 = 0, lo1 = 0, hi0 = 200, hi1 = 201; int oct = 0; std::vector<Source> src; };
int main()
{
    std::string line, out;
    float colour = .5f, trim = .05f;
    int fill = kFillAuto;
    std::vector<Group> g;
    while (std::getline(std::cin, line))
    {
        std::istringstream s(line);
        std::string k;
        s >> k;
        if (k == "out") { std::getline(s >> std::ws, out); while (!out.empty() && out.back() == '\r') out.pop_back(); }
        else if (k == "colour") s >> colour;
        else if (k == "trim") s >> trim;
        else if (k == "fill") { s >> k; fill = k == "once" ? kFillOnce : k == "loop" ? kFillLoop : kFillAuto; }
        else if (k == "group") { Group q; s >> q.gain >> k >> q.lo0 >> q.lo1 >> q.hi0 >> q.hi1 >> q.oct; q.mode = k == "speed" ? kSpeedMode : k == "voice" ? kVoiceMode : kSameMode; g.push_back(q); }
        else if (k == "src")
        {
            float midi = -1;
            s >> midi;
            std::string p;
            std::getline(s >> std::ws, p);
            while (!p.empty() && p.back() == '\r') p.pop_back();
            Source q;
            if (!loadWav(p, 0, kMaxSeconds, q.a)) { std::cout << "cannot read " << p << "\n"; return 1; }
            trimStart(q.a, trim);
            q.pitched = true;
            float heard = 0;
            const bool ok = detectPitch(q.a, heard);
            if (std::getenv("SURVEY")) std::printf("  %.2f %.1fs %s\n", ok ? heard : 0.0f, (double)q.a.x.size() / q.a.rate, p.substr(p.rfind('/') + 1).c_str());
            if (midi <= 0 && !ok) { std::cout << "  no pitch: " << p << "\n"; continue; }
            // the name says which octave, the recording says exactly how high
            q.midi = midi <= 0 || (ok && std::fabs(heard - midi) < 0.7f) ? heard : midi;
            // every recording at the same level, so neighbours match
            double e = 0; for (float v : q.a.x) e += (double)v * v;
            const float n = (float)(0.1 / std::sqrt(e / (double)q.a.x.size() + 1e-12));
            for (float& v : q.a.x) v *= n;
            g.back().src.push_back(std::move(q));
        }
    }
    Tape t;
    mapKeys(t);
    float worst = 0;
    int looped = 0;
    for (int r = 0; r < kRoots; ++r)
    {
        std::vector<float> sum;
        for (const Group& q : g)
        {
            const float target = rootOf(r) + 12.0f * (float)q.oct;
            auto ramp = [](float x, float a, float b) { return b <= a ? (x >= a ? 1.0f : 0.0f) : std::min(1.0f, std::max(0.0f, (x - a) / (b - a))); };
            const float gain = q.gain * ramp(rootOf(r), q.lo0, q.lo1) * (1.0f - ramp(rootOf(r), q.hi0, q.hi1));
            if (gain < 0.01f || q.src.empty()) continue;
            const Source* s = nearest(q.src, target);
            worst = std::max(worst, std::fabs(s->midi - target));
            const std::vector<float> y = atPitch(*s, target, q.mode);
            if (y.size() > sum.size()) sum.resize(y.size(), 0.0f);
            for (size_t i = 0; i < y.size(); ++i) sum[i] += gain * y[i];
        }
        t.strips.push_back(finishStrip(std::move(sum), fill, colour));
        looped += t.strips.back().loopB > 0;
    }
    if (!saveTape(out, t)) { std::cout << "cannot write " << out << "\n"; return 1; }
    size_t n = 0; for (const Strip& s : t.strips) n += s.d.size() * 2;
    std::printf("%s: %zu strips, %d looped, widest shift %.1f st, %.1f MB\n", out.c_str(), t.strips.size(), looped, worst, n / 1e6);
    return 0;
}
