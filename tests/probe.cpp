// Spoolz verification, without a host: the machine, the player's own samples, changes under held keys, every program.
//   probe [part ...]          machine user swap bank stress cpu (default: all)
//   probe --levels FILE       writes the loudness, peak and balance of every program as JSON
#define SPOOLZ_PROBE
#include "../src/Spoolz.cpp"
#include <cstdlib>
#if defined(_WIN32)
#include <direct.h>
static void folder(const char* p) { _mkdir(p); }
#else
#include <sys/stat.h>
static void folder(const char* p) { mkdir(p, 0755); }
#endif

static int gFails = 0;
static void check(bool ok, const char* what, double got = 0.0)
{
    std::printf("  %s: %s (%.4g)\n", ok ? "PASS" : "FAIL", what, got);
    std::fflush(stdout);
    gFails += !ok;
}
static double secs() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
constexpr int SR = 44100, BL = 128;
struct Out { std::vector<float> L, R;
    double rms(double t0, double t1) const { double e = 0; size_t a = (size_t)(t0 * SR), b = std::min(L.size(), (size_t)(t1 * SR)); for (size_t i = a; i < b; ++i) e += 0.5 * (L[i] * L[i] + R[i] * R[i]); return std::sqrt(e / std::max<double>(1, (double)b - (double)a)); }
    double peak() const { double p = 0; for (size_t i = 0; i < L.size(); ++i) p = std::max(p, (double)std::max(std::fabs(L[i]), std::fabs(R[i]))); return p; }
    bool finite() const { for (size_t i = 0; i < L.size(); ++i) if (!std::isfinite(L[i]) || !std::isfinite(R[i])) return false; return true; }
    float hear(double t0, double t1) const { Audio a; a.rate = SR; a.x.assign(L.begin() + (long)(t0 * SR), L.begin() + (long)(t1 * SR)); float m = 0; return detectPitch(a, m) ? m : 0; } };
struct Note { double t; int n, v; double d; };
struct Set { double t; int id; float v; };
static mpc::MidiEvent ev(int a, int b, int c) { mpc::MidiEvent e{}; e.data[0] = (uint8_t)a; e.data[1] = (uint8_t)b; e.data[2] = (uint8_t)c; return e; }
static Out play(Spoolz& p, std::vector<Note> notes, double seconds, std::vector<Set> sets = {})
{
    Out o;
    const size_t n = (size_t)(seconds * SR) / BL * BL;
    o.L.resize(n); o.R.resize(n);
    std::vector<mpc::MidiEvent> m;
    for (size_t i = 0; i < n; i += BL)
    {
        auto now = [&](double t) { return (size_t)(t * SR) / BL * BL == i; };
        m.clear();
        for (const Set& s : sets) if (now(s.t)) { p.set(s.id, s.v); p.testLoad(); }
        for (const Note& q : notes) { if (now(q.t + q.d)) m.push_back(ev(0x80, q.n, 0)); if (now(q.t)) m.push_back(ev(0x90, q.n, q.v)); }
        mpc::ProcessContext c{};
        float* out[2] = { &o.L[i], &o.R[i] };
        c.outputs = out; c.numOutputs = 2; c.numFrames = BL; c.sampleRate = SR; c.midi = m.data(); c.numMidiEvents = (int)m.size();
        p.process(c);
    }
    return o;
}
// a machine in perfect order, dry
static std::unique_ptr<Spoolz> fresh(bool perfect = true)
{
    auto p = std::make_unique<Spoolz>();
    if (perfect) for (int j : { kwow, kflutter, kdrift, ksag, kwear, khiss, kbleed, kmech, krmix, kstart, kwidth }) p->set(j, 0);
    p->set(kstation, 2);
    p->testLoad();
    play(*p, {}, 0.05);
    return p;
}
static void put16(std::vector<uint8_t>& b, uint32_t v) { b.push_back((uint8_t)v); b.push_back((uint8_t)(v >> 8)); }
static void put32(std::vector<uint8_t>& b, uint32_t v) { put16(b, v & 0xffff); put16(b, v >> 16); }
static void writeWav(const std::string& path, const std::vector<float>& x, int rate, int channels = 1)
{
    std::vector<uint8_t> b;
    for (char c : std::string("RIFF")) b.push_back((uint8_t)c);
    put32(b, (uint32_t)(36 + x.size() * 2 * channels));
    for (char c : std::string("WAVEfmt ")) b.push_back((uint8_t)c);
    put32(b, 16); put16(b, 1); put16(b, channels); put32(b, rate); put32(b, rate * 2 * channels); put16(b, 2 * channels); put16(b, 16);
    for (char c : std::string("data")) b.push_back((uint8_t)c);
    put32(b, (uint32_t)(x.size() * 2 * channels));
    for (float v : x) for (int c = 0; c < channels; ++c) put16(b, (uint16_t)(int16_t)(v * 30000));
    std::FILE* f = std::fopen(path.c_str(), "wb");
    std::fwrite(b.data(), 1, b.size(), f);
    std::fclose(f);
}
static std::vector<float> tone(double midi, int rate, double s)
{
    std::vector<float> x;
    const double hz = 440 * std::exp2((midi - 69) / 12);
    for (int i = 0; i < (int)(rate * s); ++i) { double v = 0; for (int h = 1; h <= 9; ++h) v += std::sin(2 * kPiD * hz * h * i / rate + h) / h; x.push_back((float)(0.3 * v * std::min(1.0, i / 800.0))); }
    return x;
}
static std::vector<float> hit(uint32_t s, int rate, double secs)
{
    std::vector<float> x;
    for (int i = 0; i < (int)(rate * secs); ++i) { s = s * 1664525u + 1013904223u; x.push_back((float)((double)(int32_t)s / 2.5e9 * std::exp(-i / (0.05 * rate)))); }
    return x;
}

static void machinePart()
{
    std::printf("MACHINE\n");
    {
        double worst = 0; int silent = 0;
        auto p = fresh();
        for (int t = 1; t <= kTapes; ++t)
        {
            p->set(ktapeb, (float)t); p->testLoad(); play(*p, {}, 0.1);
            for (int n : { 48, 55, 62, 69, 76 })
            {
                Out o = play(*p, { { 0, n, 100, 1.4 } }, 2.0);
                if (o.rms(0.3, 1.2) < 0.003) ++silent;
                const float h = o.hear(0.35, 1.3);
                float e = h - (float)n; e -= 12 * std::round(e / 12);                      // the octave is the tape's own business
                if (h > 0 && t != 4 && t != 5 && t != 9) worst = std::max(worst, (double)std::fabs(e));
            }
        }
        check(silent == 0, "every factory tape sounds on every key", silent);
        check(worst < 0.20, "factory tapes in tune with the keys, worst (st)", worst);
    }
    {
        auto p = fresh();
        p->set(krelease, 0);
        Out o = play(*p, { { 0, 60, 100, 9.5 } }, 10);
        check(o.rms(7.2, 7.8) > 0.01 && o.rms(8.1, 9.4) < 1e-4, "the tape ends after 8 seconds and stays silent", o.rms(8.1, 9.4));
        check(p->testEngine().reel(60).state != kEngaged, "the spring takes it", p->testEngine().reel(60).pos);
        p->set(klength, 7);
        o = play(*p, { { 0, 60, 100, 13.8 } }, 14.5);
        check(o.rms(12, 13.5) > 0.5 * o.rms(3, 5), "Endless goes on", o.rms(12, 13.5) / o.rms(3, 5));
        double lo = 1, hi = 0; for (double t = 2; t < 13.4; t += 0.1) { const double r = o.rms(t, t + 0.1); lo = std::min(lo, r); hi = std::max(hi, r); }
        check(lo > 0.35 * hi, "and has no holes", lo / hi);
        p->set(klength, 6); p->set(kret, 0);
        play(*p, { { 0, 64, 100, 5.0 } }, 5.5);
        const float mid = p->testEngine().reel(64).pos;
        check(mid > 3.5f && mid < 5.0f, "a key let go is still winding back", mid);
        play(*p, { { 0, 64, 100, 0.5 } }, 0.52);
        check(p->testEngine().reel(64).pos > mid, "and pressed again it goes on from there", p->testEngine().reel(64).pos);
        play(*p, {}, 8);
        check(p->testEngine().reel(64).pos == 0.0f && p->testEngine().activeVoices() == 0, "home again", p->testEngine().reel(64).pos);
    }
    {
        auto p = fresh();
        p->set(ktapeb, 7);
        p->testLoad();
        auto heard = [&](int n) { return play(*p, { { 0, n, 100, 1.2 } }, 3.0).hear(0.3, 1.1); };
        {
            double worst = 0; for (int n = 36; n <= 96; n += 4) worst = std::max(worst, (double)std::fabs(heard(n) - (float)n));
            check(worst < 0.3, "as it comes, 61 keys play one unbroken line, worst (st)", worst);
        }
        p->set(kkeys, 0); check(std::fabs(heard(84) - 72) < 0.2, "Fold brings C5 back an octave", heard(84));
        p->set(kkeys, 1); check(std::fabs(heard(84) - 84) < 0.2, "Vari runs the last strip faster", heard(84));
        p->set(kkeys, 2); check(play(*p, { { 0, 84, 100, 1 } }, 1.2).peak() < 1e-4, "35 Keys is silent up there", 0);
        p->set(kkeys, 0); p->set(kspeed, 0); play(*p, {}, 1); check(std::fabs(heard(72) - 60) < 0.2, "Half speed: an octave down", heard(72));
        p->set(kspeed, 1); play(*p, {}, 1); p->set(ktuneb, 7); check(std::fabs(heard(60) - 67) < 0.2, "Tune +7", heard(60));
        p->set(ktuneb, 0); p->set(kpitch, -2); play(*p, {}, 0.3); check(std::fabs(heard(60) - 58) < 0.2, "Pitch -2", heard(60));
    }
    {
        auto p = fresh();
        p->set(ktapea, 7); p->set(ktapeb, 10); p->set(kstation, 1); p->testLoad(); play(*p, {}, 0.2);
        p->set(kblend, 0); const double a = play(*p, { { 0, 60, 100, 1 } }, 3).rms(0.3, 0.9);
        p->set(kblend, 100); const double b = play(*p, { { 0, 60, 100, 1 } }, 3).rms(0.3, 0.9);
        p->set(kblend, 50); const double c = play(*p, { { 0, 60, 100, 1 } }, 3).rms(0.3, 0.9);
        check(a > 0.01 && b > 0.01 && c > 0.6 * std::min(a, b) && c < 1.4 * std::max(a, b), "A + B: Blend goes from one to the other", c / std::max(a, b));
    }
}

static void userPart()
{
    std::printf("USER\n");
    folder("build/user"); folder("build/user/notes"); folder("build/user/hits");
    writeWav("build/user/my voice.wav", tone(57.3, 48000, 3), 48000, 2);
    writeWav("build/user/beat.wav", hit(5, 44100, 1.5), 44100);
    const char* names[5] = { "pad C2", "pad F2", "pad A#2", "pad D#3", "pad G#3" };
    const int midis[5] = { 48, 53, 58, 63, 68 };
    for (int i = 0; i < 5; ++i) writeWav(std::string("build/user/notes/") + names[i] + ".wav", tone(midis[i] + 0.2, 44100, 2), 44100);
    for (int i = 0; i < 8; ++i) writeWav("build/user/hits/" + std::to_string(i) + ".wav", hit(77u + (uint32_t)i, 44100, 0.5 + 0.1 * i), 44100);

    auto p = fresh();
    p->testUser(1, "build/user/my voice.wav");
    for (int mode = 0; mode < 3; ++mode)
    {
        p->set(kmodeb, (float)mode);
        const double t0 = secs(); p->testLoad(); const double ms = 1000 * (secs() - t0);
        play(*p, {}, 0.1);
        double worst = 0;
        for (int n = 43; n <= 77; n += 2) { const float h = play(*p, { { 0, n, 100, 0.9 } }, 1.6).hear(0.25, 0.85); worst = std::max(worst, (double)std::fabs(h - (float)n)); }
        char b[96]; std::snprintf(b, sizeof b, "one WAV on every key, pitching %d (printed in %.0f ms), worst (st)", mode, ms);
        check(worst < 0.12, b, worst);
    }
    check(p->testText(kinfob) == "Root A2, heard", ("its root is found: " + p->testText(kinfob)).c_str());
    p->set(krootb, 60); p->testLoad(); play(*p, {}, 0.1);
    { const float h = play(*p, { { 0, 60, 100, 0.9 } }, 1.6).hear(0.25, 0.85); check(std::fabs(h - 57.3) < 0.15, "Root set by hand", h); }

    p->testUser(1, "build/user/beat.wav"); p->testLoad(); play(*p, {}, 0.1);
    check(play(*p, { { 0, 60, 100, 0.9 } }, 1.6).peak() > 0.02, ("a beat plays: " + p->testText(kinfob)).c_str());

    p->testUser(0, "build/user/notes"); p->testLoad(); play(*p, {}, 0.1);
    check(p->get(kstation) == 0.0f, "loading track A puts the heads on it", p->get(kstation));
    { double worst = 0; for (int n = 43; n <= 77; n += 2) { const float h = play(*p, { { 0, n, 100, 0.9 } }, 1.6).hear(0.25, 0.85); worst = std::max(worst, (double)std::fabs(h - (float)n)); }
      check(worst < 0.12 && p->testTape(0)->pitched, ("a folder of notes: " + p->testText(kinfoa)).c_str(), worst); }
    p->testUser(2, "build/user/hits"); p->testLoad(); play(*p, {}, 0.1);
    { const double on = play(*p, { { 0, 50, 100, 0.5 } }, 1.5).peak(), off = play(*p, { { 0, 51, 100, 0.5 } }, 1.5).peak();
      check(on > 0.02 && off < 1e-4 && !p->testTape(2)->pitched, ("a folder of hits: " + p->testText(kinfoc)).c_str(), off); }

    std::vector<uint8_t> st; p->saveExtraState(st);
    auto q = fresh();
    for (int j = 0; j < kSound; ++j) q->set(j, p->get(j));
    q->loadExtraState(st.data(), st.size());
    q->testLoad(); play(*q, {}, 0.1);
    check(q->testText(knamea) == "notes" && q->testText(knameb) == "beat" && q->testText(knamec) == "hits", ("a project finds its files again: " + q->testText(knamea)).c_str());
    for (size_t n = 0; n < st.size(); ++n) q->loadExtraState(st.data(), n);                        // cut short: ignored
    q->testUser(1, "build/user/gone.wav"); q->testLoad(); play(*q, {}, 0.1);
    check(q->testText(kinfob) == "File missing" && play(*q, { { 0, 60, 100, 0.5 } }, 1).finite(), ("a missing file is said: " + q->testText(kstatus)).c_str());

    // Lock keeps the tapes through a program pick, and a pick without it does not
    q->set(ktapeb, 3); q->set(klock, 1); q->beforePick(); for (int j = 0; j < kLive0; ++j) q->set(j, q->param(j).def); q->afterPick();
    check(q->get(ktapeb) == 3.0f && q->get(ktapea) == 0.0f, "Lock keeps the tapes", q->get(ktapeb));
    // keys
    q->testAwake(); q->testBrowse();
    q->set(kstation, 0); q->set(kpickb, 1 - q->get(kpickb)); q->testBrowse(); check(q->get(kstation) == 2.0f, "touching B puts the heads on B", q->get(kstation));
    q->set(kpickb, 1 - q->get(kpickb)); q->testBrowse(); check(q->get(kstation) == 3.0f, "touching it again: between B and C", q->get(kstation));
    q->set(ktapea, 12); q->set(kanext, 1 - q->get(kanext)); q->testBrowse(); check(q->get(ktapea) == 0.0f, "after the last tape comes your own", q->get(ktapea));
}

static double kink(const std::vector<float>& x, double t0, double t1)
{
    double m = 0;
    for (size_t i = (size_t)(t0 * SR); i + 2 < (size_t)(t1 * SR) && i + 2 < x.size(); ++i) m = std::max(m, (double)std::fabs(x[i + 2] - 2 * x[i + 1] + x[i]));
    return m;
}
static void swapPart()
{
    std::printf("SWAP\n");
    auto p = fresh();
    for (auto [what, id, v] : { std::tuple<const char*, int, float>{ "another tape", ktapeb, 7 }, { "the station", kstation, 3 }, { "a tape on the mixed track", ktapec, 1 }, { "the tone", ktone, 20 }, { "the level", klevelb, 20 } })
    {
        Out o = play(*p, { { 0, 55, 100, 2 }, { 0, 62, 100, 2 }, { 0, 67, 100, 2 } }, 5, { { 1.0, id, v } });
        const double a = std::max(kink(o.L, 0.3, 0.98), kink(o.L, 1.1, 1.9)), b = kink(o.L, 0.99, 1.09);
        check(b < 1.6 * a && o.rms(1.2, 1.9) > 0.003, (std::string("no click when a held chord changes ") + what).c_str(), b / a);
    }
    Out o = play(*p, { { 0, 60, 100, 1 } }, 1.5);
    check(kink(o.L, 0.95, 1.2) < 1.6 * kink(o.L, 0.3, 0.9), "no click at key up", kink(o.L, 0.95, 1.2) / kink(o.L, 0.3, 0.9));
}

static std::vector<Note> phrase()
{
    std::vector<Note> n;
    const int ch[4][3] = { { 57, 60, 64 }, { 53, 60, 65 }, { 55, 59, 62 }, { 55, 60, 64 } };
    for (int c = 0; c < 4; ++c) for (int k : ch[c]) n.push_back({ c * 1.2, k, 100, 1.1 });
    return n;
}
static void bankPart(const char* file)
{
    std::printf("BANK\n");
    std::FILE* f = file ? std::fopen(file, "w") : nullptr;
    if (f) std::fprintf(f, "{");
    int i = 0, bad = 0;
    double lo = 0, hi = -100;
    auto p = std::make_unique<Spoolz>();
    for (const Program& pr : factoryBank)
    {
        for (int j = 0; j < kSound; ++j) p->set(j, p->param(j).def);
        for (int k = 0; k < pr.count; ++k) p->set(pr.values[k].id, pr.values[k].value);
        p->testLoad(); p->reset(); play(*p, {}, 0.05);
        const Out o = play(*p, phrase(), 5.5);
        // roughly what the ear weighs: less bass, the loudest quarter
        std::vector<double> q; double z = 0, l2 = 0, r2 = 0;
        double e = 0; int n = 0;
        for (size_t k = 0; k < o.L.size(); ++k)
        {
            const double m = 0.5 * (o.L[k] + o.R[k]);
            z += 0.0215 * (m - z);                                                               // 150 Hz
            e += (m - 0.75 * z) * (m - 0.75 * z); l2 += o.L[k] * o.L[k]; r2 += o.R[k] * o.R[k];
            if (++n == 4410) { q.push_back(e / n); e = 0; n = 0; }
        }
        std::sort(q.begin(), q.end());
        double s = 0; for (size_t k = q.size() / 2; k < q.size(); ++k) s += q[k];
        const double db = 10 * std::log10(s / (double)(q.size() - q.size() / 2) + 1e-12), lean = 10 * std::log10((r2 + 1e-12) / (l2 + 1e-12));
        if (f) std::fprintf(f, "%s\n \"%s\": [%.2f, %.2f]", i ? "," : "", pr.name, db, lean);
        const bool own = !std::strcmp(pr.name, "Your Own Tapes");                               // silent until something is loaded
        const bool ok = o.finite() && o.peak() < 0.985 && (own || db > -30);
        bad += !ok;
        if (!own) { lo = std::min(lo, db); hi = std::max(hi, db); }
        std::printf("   %2d %-20s %6.1f dB  peak %.2f  lean %+.1f%s\n", i, pr.name, db, o.peak(), lean, ok ? "" : "   <<<");
        ++i;
    }
    if (f) { std::fprintf(f, "\n}\n"); std::fclose(f); }
    check(bad == 0, "every program sounds, none clips", bad);
    if (!file) check(hi - lo < 2.0, "all equally loud, spread (dB)", hi - lo);
}

static void stressPart()
{
    std::printf("STRESS\n");
    auto p = std::make_unique<Spoolz>();
    Rng r; r.seed(99);
    double peak = 0; bool fine = true;
    for (int round = 0; round < 60; ++round)
    {
        for (int j = 0; j < kSound; ++j)
        {
            const mpc::Param& d = p->param(j);
            const float u = r.uni() < 0.3f ? (r.uni() < 0.5f ? 0.0f : 1.0f) : r.uni();
            if (j == ktapea || j == ktapeb || j == ktapec) { if (round % 6 == 0) p->set(j, std::round(1 + u * (kTapes - 1))); }
            else if (j != kvolume) p->set(j, d.min + (d.max - d.min) * u);
        }
        p->set(kvolume, 0);
        p->testLoad();
        std::vector<Note> n;
        for (int k = 0; k < 24; ++k) n.push_back({ r.uni() * 0.5, (int)(r.uni() * 127), 1 + (int)(r.uni() * 126), r.uni() * 0.45 });
        const Out o = play(*p, n, 1.0);
        peak = std::max(peak, o.peak()); fine = fine && o.finite();
    }
    check(fine, "sixty random machines stay finite");
    check(peak < 1.0, "and below full scale", peak);
    for (int j = 0; j < kSound; ++j) p->set(j, p->param(j).def);
    p->testLoad();
    play(*p, {}, 12);
    const Out o = play(*p, {}, 1);
    check(o.peak() < 1e-4 && p->testEngine().activeVoices() == 0, "silence afterwards", o.peak());
}

static void cpuPart()
{
    std::printf("CPU\n");
    auto p = fresh(false);
    p->set(kstation, 1); p->set(kchorus, 40); p->set(kecho, 20); p->set(kdrive, 30); p->set(klength, 7);
    p->testLoad();
    std::vector<Note> n; for (int k = 0; k < 16; ++k) n.push_back({ 0, 45 + 2 * k, 100, 9.5 });
    double t = secs(); play(*p, n, 10); const double full = (secs() - t) / 10 * 100;
    n.resize(4); play(*p, {}, 3); t = secs(); play(*p, n, 10); const double four = (secs() - t) / 10 * 100;
    std::printf("  16 keys, two tracks, all effects: %.2f %% of one core here; 4 keys: %.2f %%\n", full, four);
    check(full < 6, "light enough", full);
}

// eight programs one after the other, the last one playing somebody's own sample: docs/demo
static void demo(const char* file, const char* own)
{
    struct Part { const char* program; int kind; double sec; };
    const Part parts[] = { { "Rainy Day Flute", 0, 11 }, { "Three Violins", 1, 10 }, { "Court Of Rain", 1, 11 }, { "Whole Orchestra", 1, 10 }, { "Late Tenor", 2, 10 },
                           { "Echo Guitar", 3, 9 }, { "Attic Tapes", 1, 11 }, { "Your Own Tapes", 3, 10 } };
    const int chords[4][4] = { { 57, 60, 64, 71 }, { 53, 60, 64, 69 }, { 55, 59, 62, 69 }, { 52, 59, 62, 67 } };
    const int tune[] = { 76, 74, 71, 72, 69, 67, 71, 69 };
    std::vector<float> x;
    auto p = std::make_unique<Spoolz>();
    for (const Part& q : parts)
    {
        for (const Program& pr : factoryBank) if (!std::strcmp(pr.name, q.program))
        {
            for (int j = 0; j < kSound; ++j) p->set(j, p->param(j).def);
            for (int k = 0; k < pr.count; ++k) p->set(pr.values[k].id, pr.values[k].value);
        }
        if (!std::strcmp(q.program, "Your Own Tapes")) { p->testUser(0, own); p->set(kmodea, 1); p->set(krmix, 24); }
        p->testLoad(); p->reset(); play(*p, {}, 0.05);
        std::vector<Note> n;
        if (q.kind == 0) for (int c = 0; c < 4; ++c) for (int k = 0; k < 4; ++k) n.push_back({ 2.2 * c + 0.55 * k, chords[c][k], 90, k == 3 ? 0.7 : 0.52 });
        if (q.kind == 0) for (int c = 0; c < 4; ++c) n.push_back({ 2.2 * c + 0.05, tune[2 * c] - 12, 90, 2.05 });
        if (q.kind == 1) for (int c = 0; c < 4; ++c) for (int k = 0; k < 4; ++k) n.push_back({ 2.1 * c + 0.02 * k, chords[c][k], 95, 2.0 });
        if (q.kind == 2) for (int c = 0; c < 8; ++c) n.push_back({ 1.05 * c, tune[c] - 12, 95, c % 2 ? 1.2 : 0.95 });
        if (q.kind == 3) for (int c = 0; c < 4; ++c) for (int k = 0; k < 6; ++k) n.push_back({ 1.8 * c + 0.3 * k, chords[c][(k * 3) % 4] + (k > 3 ? 12 : 0), 95, 0.5 });
        const Out o = play(*p, n, q.sec);
        for (size_t i = 0; i < o.L.size(); ++i)
        {
            const float fade = std::min(1.0f, (float)(o.L.size() - i) / (float)SR);
            x.push_back(o.L[i] * fade); x.push_back(o.R[i] * fade);
        }
        std::printf("  %-18s peak %.2f\n", q.program, o.peak());
    }
    std::vector<uint8_t> b;                                      // 16-bit stereo
    for (char c : std::string("RIFF")) b.push_back((uint8_t)c);
    put32(b, (uint32_t)(36 + x.size() * 2));
    for (char c : std::string("WAVEfmt ")) b.push_back((uint8_t)c);
    put32(b, 16); put16(b, 1); put16(b, 2); put32(b, SR); put32(b, SR * 4); put16(b, 4); put16(b, 16);
    for (char c : std::string("data")) b.push_back((uint8_t)c);
    put32(b, (uint32_t)(x.size() * 2));
    for (float v : x) put16(b, (uint16_t)(int16_t)std::lround(std::clamp(v, -1.0f, 1.0f) * 32000));
    if (std::FILE* f = std::fopen(file, "wb")) { std::fwrite(b.data(), 1, b.size(), f); std::fclose(f); }
}

int main(int argc, char** argv)
{
    if (argc > 3 && std::string(argv[1]) == "--demo") { demo(argv[2], argv[3]); return 0; }
    if (argc > 2 && std::string(argv[1]) == "--levels") { bankPart(argv[2]); return 0; }
    auto want = [&](const char* s) { if (argc < 2) return true; for (int i = 1; i < argc; ++i) if (!std::strcmp(argv[i], s)) return true; return false; };
    if (want("machine")) machinePart();
    if (want("user")) userPart();
    if (want("swap")) swapPart();
    if (want("bank")) bankPart(nullptr);
    if (want("stress")) stressPart();
    if (want("cpu")) cpuPart();
    std::printf(gFails ? "%d FAILED\n" : "ALL PASS\n", gFails);
    return gFails != 0;
}
