// GreasyCratez Spoolz: a tape-replay keyboard. SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
//
// Signal flow:
//   three tapes, A, B and C: factory ones (Content/Tapes) or printed here from the player's own WAV files (sp_tape.h, on
//   a worker thread) -> up to 16 keys, each pulling its own strip past the heads (sp_engine.h) -> Drive -> Tone ->
//   shelves, ensemble, width, echo, reverb, volume (sp_fx.h) -> out
//
// Threads:
//   audio   plays; takes a finished set of tapes from pending_, gives the old one back through retired_; it alone calls
//           the host, at most eight parameter reports a block, none in the two seconds after a load
//   worker  reads files, prints tapes, browses, writes the display's texts; raises flags for the reports
//
// The parameter list comes from tools/panel.py (src/sp_params.h), the factory programs from tools/bank.py
// (src/sp_bank.h). Parameter 0 is Volume, which the MPC nudges on every load.

#include "sp_engine.h"
#include "sp_files.h"
#include "sp_bank.h"
#include "gc_preset_report.h"
#include "gc_banks.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#if defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

using namespace sp;

namespace {
int64_t nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string noteName(int n)            // the MPC's octaves: 60 = C3
{
    static const char* const k[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return std::string(k[((n % 12) + 12) % 12]) + std::to_string(n / 12 - 2);
}
constexpr int kTape[3] = { ktapea, ktapeb, ktapec }, kLevel[3] = { klevela, klevelb, klevelc };
constexpr int kRoot[3] = { kroota, krootb, krootc };                              // then Pitching, Fill, Cut In
constexpr int kTune[3] = { ktunea, ktuneb, ktunec };                              // then Fine, Pan
}  // namespace

class Spoolz : public mpc::Plugin
{
    // what one track was made from
    struct Want {
        int source = -1, root = 0, mode = 0, fill = 0;
        float cut = 0, colour = 0;
        uint32_t serial = 0;
        bool operator==(const Want& o) const { return source == o.source && root == o.root && mode == o.mode && fill == o.fill && cut == o.cut && colour == o.colour && serial == o.serial; }
    };

    static mpc::PluginInfo infoForHost()
    {
        mpc::PluginInfo i;
        i.name = "Spoolz";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('S', 'p', 'o', 'l');   // == "uid" in plugin.json
        i.version = 2030;                               // 0.2.3
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        i.tailSamples = 441000;
        return i;
    }
    static int pick(float x, int n) { return std::min(n - 1, std::max(0, (int)(x + 0.5f))); }

public:
    Spoolz() : mpc::Plugin(infoForHost()), engine_(std::make_unique<Engine>())
    {
        std::vector<float> seed((size_t)Count);
        for (int j = 0; j < Count; ++j)
        {
            mpc::Param d = descriptor(j);
            if (j >= kSound || j == kbrowse || j == kloadto) d.automatable = false;
            d.unit.clear();                                 // it is part of the text (formatValue), so no host shows it twice
            if (j == kbank) d.automatable = true;          // the Bank knob: all a host without a touch screen needs
            addParam(d);
            seed[(size_t)j] = d.def;
        }
        for (const Program& p : factoryBank)
        {
            std::vector<float> v = seed;
            for (int j = 0; j < p.count; ++j) v[(size_t)p.values[j].id] = p.values[j].value;
            addProgram(p.name, v);
        }
        pluginDir_ = pluginFolder();   // (not mpc::pluginFolder(): its static crashes at unload)
        quietUntil_.store(nowMs() + 2000);
        shelf_.look(pluginDir_);
        openFolder("", "");
        engine_->prepare(44100.0f);
        syncKeys();
#if defined(SPOOLZ_PROBE)
        firstLoad();                                        // the probe has no worker
#endif
    }

    ~Spoolz() override
    {
        stopWorker();
        delete pending_.exchange(nullptr);
        delete retired_.exchange(nullptr);
        if (incoming_ != playing_) delete incoming_;
        delete playing_;
    }

    void startWorker() { if (!worker_.joinable()) worker_ = std::thread([this] { workerLoop(); }); }
    void stopWorker()
    {
        { std::lock_guard<std::mutex> lk(wakeMutex_); stop_.store(true); }
        wake_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    // the probe (tests/probe.cpp) runs without the worker: one of its rounds, now; and an end to the quiet after a load
    void testLoad() { delete retired_.exchange(nullptr); if (restored_.exchange(false)) restored(); tapesTick(true); }
    void testBrowse() { browserTick(); }
    void testAwake() { quietUntil_.store(0); }
    void testUser(int track, const std::string& path) { loadUser(track, path); }
    std::string testText(int j) { std::string s; formatValue(j, get(j), s); return s; }
    std::shared_ptr<const Tape> testTape(int t) const { return tape_[t]; }
    Engine& testEngine() { return *engine_; }

    void prepare(double, int) override
    {
        reset();
        // the host's own thread, once: a moment for the first tapes to arrive, so a quick offline render is not silent
        if (!waited_ && worker_.joinable())
            for (int k = 0; k < 80 && !loaded_.load(std::memory_order_acquire); ++k) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        waited_ = true;
    }
    void reset() override { clear_.store(true, std::memory_order_release); }

    // ----- a program pick keeps the keys and displays as they are, and the tapes too when Lock is on ----------------
    void beforePick()
    {
        picking_.store(true, std::memory_order_release);
        for (int j = 0; j < Count; ++j) kept_[j] = get(j);
    }
    void afterPick()
    {
        auto keep = [&](int j) { set(j, kept_[j]); };
        for (int j = kSound; j < Count; ++j) keep(j);
        keep(kbrowse); keep(kloadto);
        if (kept_[klock] > 0.5f)
        {
            for (int t = 0; t < 3; ++t) { keep(kTape[t]); for (int q = 0; q < 4; ++q) keep(kRoot[t] + q); }
            keep(kprint);
        }
        picked_.store(true, std::memory_order_release);
        picking_.store(false, std::memory_order_release);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        if (ctx.numOutputs < 1) return;
        float p[kLive0];
        for (int j = 0; j < kLive0; ++j) { const float x = get(j); p[j] = std::isfinite(x) ? x : param(j).def; }
        const float rate = ctx.sampleRate >= 16000.0 && ctx.sampleRate <= 192000.0 ? (float)ctx.sampleRate : 44100.0f;
        if (clear_.exchange(false, std::memory_order_acq_rel) || engine_->fs != rate) engine_->prepare(rate);
        takeLoad();
        report(ctx.numFrames);
        Settings s = derive(p);
        engine_->set(s);
        if (s.bend != bent_) { bent_ = s.bend; if (!bent_) engine_->clearMagnet(); }
        const FxSet fx = deriveFx(p, ctx);
        int event = 0, done = 0;
        while (done < ctx.numFrames)
        {
            while (event < ctx.numMidiEvents && ctx.midi[event].sampleOffset <= done) midi(ctx.midi[event++]);
            int n = std::min(kCtl, ctx.numFrames - done);
            if (event < ctx.numMidiEvents) n = std::min(n, std::max(1, ctx.midi[event].sampleOffset - done));
            float l[kCtl], r[kCtl];
            engine_->render(fx, l, r, n);
            for (int i = 0; i < n; ++i)
            {
                ctx.outputs[0][done + i] = l[i];
                if (ctx.numOutputs > 1) ctx.outputs[1][done + i] = r[i];
            }
            done += n;
        }
        while (event < ctx.numMidiEvents) midi(ctx.midi[event++]);
        live(ctx.numFrames, rate);
    }

    bool formatValue(int j, float v, std::string& out) override
    {
        if (j == kbank) { out = shelf_.text((int)std::lround(v)); return true; }
        char b[64];
        auto text = [&](const std::string& s) { std::lock_guard<std::mutex> lk(txt_); out = s; return true; };
        auto print = [&](const char* f, double x) { std::snprintf(b, sizeof b, f, x); out = b; return true; };
        const int n = (int)std::lround(v);
        if (j >= kbrl1 && j < kbrl1 + kLines) return text(brLines_[j - kbrl1]);
        if (j >= knamea && j <= knamec) return text(name_[j - knamea]);
        if (j >= kinfoa && j <= kinfoc) return text(info_[j - kinfoa]);
        for (int t = 0; t < 3; ++t)
        {
            if (j == kTape[t]) { if (n <= 0) return text(user_[t].empty() ? std::string("Your Own") : fitText(stem(user_[t]), 14)); out = kTapeNames[std::min(n, kTapes) - 1]; return true; }
            if (j == kRoot[t]) { out = n <= 0 ? "Auto" : noteName(n); return true; }
            if (j == kTune[t]) return n ? print("%+.0f st", n) : (out = "0 st", true);
            if (j == kTune[t] + 1) return std::fabs(v) < 0.05f ? (out = "0 ct", true) : print("%+.1f ct", v);
            if (j == kTune[t] + 2) { if (n == 0) out = "Centre"; else { std::snprintf(b, sizeof b, "%s %d", n < 0 ? "L" : "R", std::abs(n)); out = b; } return true; }
        }
        switch (j)
        {
            case kstatus: return text(status_);
            case kbrpath: return text(brPath_);
            case kbrowse: return text(brPos_);
            case kpitch: return std::fabs(v) < 0.005f ? (out = "Centre", true) : print("%+.2f st", v);
            case kblend:
                if (n == 50) { out = "Even"; return true; }
                std::snprintf(b, sizeof b, "%s %d", n < 50 ? "Left" : "Right", std::abs(n - 50) * 2);
                out = b;
                return true;
            case klock: break;
            default:
                if (j >= kSound) { out.clear(); return true; }    // keys and pictures say nothing
                break;
        }
        const char* u = unitOf[j];
        if (!*u) return false;
        out = param(j).display(v) + " " + u;
        return true;
    }

    // ----- state: the player's three files or folders (parameters are saved by the framework) -----------------------
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        std::string u[3];
        { std::lock_guard<std::mutex> lk(txt_); for (int t = 0; t < 3; ++t) u[t] = user_[t]; }
        const uint32_t head[4] = { kMagic, (uint32_t)u[0].size(), (uint32_t)u[1].size(), (uint32_t)u[2].size() };
        out.resize(16);
        std::memcpy(out.data(), head, 16);
        for (const std::string& q : u) out.insert(out.end(), q.begin(), q.end());
    }
    void loadExtraState(const uint8_t* data, size_t size) override
    {
        quietUntil_.store(nowMs() + 2000);
        uint32_t head[4] = {};
        if (size >= 16) std::memcpy(head, data, 16);
        if (head[0] == kMagic && head[1] <= 4096 && head[2] <= 4096 && head[3] <= 4096 && size >= 16 + (size_t)head[1] + head[2] + head[3])
        {
            std::lock_guard<std::mutex> lk(txt_);
            const char* q = (const char*)data + 16;
            for (int t = 0; t < 3; ++t) { user_[t].assign(q, head[1 + t]); q += head[1 + t]; }
        }
        restored_.store(true, std::memory_order_release);
    }

private:
    static constexpr uint32_t kMagic = 0x324C5053;   // "SPL2"

    // ================================================ audio thread ====================================================
    void takeLoad()
    {
        if (incoming_ != playing_ && !engine_->uses(playing_) && retired_.load(std::memory_order_acquire) == nullptr)
        {
            retired_.store(playing_, std::memory_order_release);
            playing_ = incoming_;
        }
        if (incoming_ == playing_)
            if (TapeSet* l = pending_.exchange(nullptr, std::memory_order_acq_rel)) { incoming_ = l; engine_->offer(l); }
    }
    void midi(const mpc::MidiEvent& e)
    {
        const int s = e.data[0] & 0xf0;
        if (s == 0x90 && e.data[2] > 0) engine_->noteOn(e.data[1], e.data[2]);
        else if (s == 0x80 || s == 0x90) engine_->noteOff(e.data[1]);
        else if (s == 0xe0) engine_->pitchWheel((float)((e.data[1] | (e.data[2] << 7)) - 8192) / 8192.0f);
        else if (s == 0xd0) engine_->pressure((float)e.data[1] / 127.0f);
        else if (s == 0xb0)
        {
            if (e.data[1] == 1) engine_->modWheel((float)e.data[2] / 127.0f);
            else if (e.data[1] == 64) engine_->sustain(e.data[2] >= 64);
            else if (e.data[1] == 120 || e.data[1] == 123) engine_->allNotesOff();
        }
    }

    // A key flips its parameter at every touch; each flip is one press. Flips that come with a load are not.
    bool keyPressed(int j, float v)
    {
        if (std::fabs(v - keyLast_[j]) <= 0.25f) return false;
        keyLast_[j] = v;
        return nowMs() >= quietUntil_.load(std::memory_order_relaxed);
    }

    void report(int frames)
    {
        // after a program pick the preset report has the host's ear; the new tapes' names follow a quarter second later
        if (picked_.exchange(false, std::memory_order_acq_rel)) hold_ = (int)(0.25f * engine_->fs);
        if (hold_ > 0) { hold_ -= frames; return; }
        if (dirtyCount_.load(std::memory_order_acquire) <= 0) return;
        if (nowMs() < quietUntil_.load(std::memory_order_relaxed)) return;
        for (int sent = 0, i = 0; i < Count && sent < 8; ++i)
        {
            const int j = reportNext_;
            reportNext_ = (reportNext_ + 1) % Count;
            if (!dirty_[j].exchange(false, std::memory_order_acq_rel)) continue;
            dirtyCount_.fetch_sub(1, std::memory_order_acq_rel);
            notifyHostParameterChanged(j);
            ++sent;
        }
    }
    void mark(int j) { if (!dirty_[j].exchange(true, std::memory_order_acq_rel)) dirtyCount_.fetch_add(1, std::memory_order_acq_rel); }
    void put(int j, float v)                                        // any thread
    {
        const mpc::Param& d = param(j);
        v = clampf(v, d.min, d.max);
        if (d.kind != mpc::Param::Kind::Float) v = std::round(v);
        if (get(j) == v) return;
        set(j, v);
        mark(j);
    }

    // the strips behind the glass: 12 pictures a second, only what changed
    void live(int frames, float rate)
    {
        if ((liveClock_ -= frames) > 0) return;
        liveClock_ = (int)(rate / 12.0f);
        float pos[kKeyCount];
        engine_->positions(pos);
        for (int k = 0; k < kKeyCount; ++k)
        {
            const int q = pos[k] <= 0.0f ? 0 : 1 + std::min(kFrames - 2, (int)(pos[k] * (float)(kFrames - 1)));
            if (q != keyShown_[k]) { keyShown_[k] = q; put(kk01 + k, (float)q); }
        }
    }

    Settings derive(const float* p) const
    {
        Settings s;
        s.pitch = std::fabs(p[kpitch]) < 0.004f ? 0.0f : p[kpitch];
        s.tone = p[ktone];
        s.station = pick(p[kstation], 5);
        s.blend = p[kblend];
        for (int t = 0; t < 3; ++t)
        {
            const float g = p[kLevel[t]] * 0.01f;
            s.level[t] = g * g;
            s.tune[t] = std::round(p[kTune[t]]); s.fine[t] = p[kTune[t] + 1]; s.pan[t] = p[kTune[t] + 2] * 0.01f;
        }
        s.wow = p[kwow]; s.flutter = p[kflutter]; s.drift = p[kdrift]; s.sag = p[ksag];
        s.wear = p[kwear]; s.hiss = p[khiss]; s.bleed = p[kbleed];
        s.start = p[kstart]; s.release = p[krelease]; s.ret = p[kret]; s.mech = p[kmech];
        const int len = pick(p[klength], 8);
        s.length = len == 7 ? 0.0f : (float)(2 + len);
        static constexpr float speeds[3] = { 0.5f, 1.0f, 2.0f };
        s.speed = speeds[pick(p[kspeed], 3)];
        s.keys = pick(p[kkeys], 3);
        s.velocity = p[kvelocity]; s.bendRange = p[kbendrange]; s.width = std::min(100.0f, p[kwidth]); s.drive = p[kdrive];
        s.bend = p[kbend] > 0.5f;
        s.bCapstan = p[kbcapstan]; s.bSpring = p[kbspring]; s.bStretch = p[kbstretch]; s.bSplice = p[kbsplice];
        s.bAzimuth = p[kbazimuth]; s.bMagnet = p[kbmagnet]; s.bMotor = pick(p[kbmotor], 3);
        return s;
    }

    FxSet deriveFx(const float* p, const mpc::ProcessContext& ctx) const
    {
        static constexpr float beats[kEchos] = { 0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
        float bpm = (float)ctx.transport.bpm;
        if (!ctx.transport.tempoValid || !(bpm >= 20.0f && bpm <= 400.0f)) bpm = 120.0f;
        auto db = [](float x) { return std::pow(10.0f, x / 20.0f); };
        FxSet s;
        s.chorus = p[kchorus] * 0.01f; s.chRate = 0.62f; s.low = db(p[klow]); s.high = db(p[khigh]);
        s.echo = p[kecho] * 0.01f; s.echoSec = beats[pick(p[kechotime], kEchos)] * 60.0f / bpm;
        s.echoFb = p[kechofb] * 0.01f; s.echoTone = p[kechotone] * 0.01f;
        s.rmix = p[krmix] * 0.01f; s.rsize = p[krsize] * 0.01f; s.rdamp = p[krdamp] * 0.01f;
        s.volume = db(p[kvolume]) * kMaster;
        return s;
    }
    static constexpr float kMaster = 1.6f;

    // ================================================ worker thread ===================================================
    void workerLoop()
    {
#if defined(__linux__)
        setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
        firstLoad();                                        // not in the constructor: the MPC would stand still meanwhile
        std::unique_lock<std::mutex> lk(wakeMutex_);
        while (!stop_.load())
        {
            wake_.wait_for(lk, std::chrono::milliseconds(30), [this] { return stop_.load(); });
            if (stop_.load()) break;
            lk.unlock();
            delete retired_.exchange(nullptr, std::memory_order_acq_rel);
            if (!picking_.load(std::memory_order_acquire))
            {
                if (restored_.exchange(false, std::memory_order_acq_rel)) { bankShown_.clear(); restored(); tapesTick(true); }
                browserTick();
                banksTick();
                tapesTick(false);
            }
            lk.lock();
        }
    }
    void restored() { syncKeys(); for (auto& s : serial_) ++s; }
    void firstLoad() { tapesTick(true); loaded_.store(true, std::memory_order_release); }
    void syncKeys() { for (int j = kSound; j < kLive0; ++j) keyLast_[j] = get(j); }

    // the page re-reads a text when its parameter's value changes, so flip it
    void say(int j, std::string& slot, const std::string& s)
    {
        {
            std::lock_guard<std::mutex> lk(txt_);
            if (slot == s) return;
            slot = s;
        }
        set(j, get(j) > 0.5f ? 0.0f : 1.0f);
        mark(j);
    }
    void sayStatus(const std::string& s) { say(kstatus, status_, s); }

    // ----- what is on tracks A, B and C ------------------------------------------------------------------------------
    Want wanted(int t) const
    {
        Want w;
        w.source = (int)std::lround(get(kTape[t]));
        if (w.source > 0) return w;                         // a factory tape is as it is
        w.root = (int)std::lround(get(kRoot[t])); w.mode = pick(get(kRoot[t] + 1), 3); w.fill = pick(get(kRoot[t] + 2), 3);
        w.cut = get(kRoot[t] + 3); w.colour = get(kprint); w.serial = serial_[t];
        return w;
    }
    void lamps()
    {
        const int s = pick(get(kstation), 5);
        for (int t = 0; t < 3; ++t) put(klampa + t, printing_ == t ? 2.0f : (s == 2 * t || s == 2 * t - 1 || s == 2 * t + 1) ? 1.0f : 0.0f);
    }
    void tapesTick(bool now)
    {
        lamps();
        Want w[3];
        for (int t = 0; t < 3; ++t) w[t] = wanted(t);
        const int64_t at = nowMs();
        if (!(w[0] == seen_[0] && w[1] == seen_[1] && w[2] == seen_[2])) { for (int t = 0; t < 3; ++t) seen_[t] = w[t]; seenAt_ = at; }
        bool changed = false;
        for (int t = 0; t < 3; ++t)
        {
            if (w[t] == have_[t]) continue;
            // a turning knob settles first; a newly picked file or a new project does not wait
            if (!now && at - seenAt_ < 240 && !(w[t].source == 0 && w[t].serial != have_[t].serial)) continue;
            printing_ = t;
            lamps();
            std::shared_ptr<const Tape> made;
            const bool done = w[t].source > 0 ? factory(t, w[t], made) : printUser(t, w[t], made);
            printing_ = -1;
            if (!done) break;                                // something newer is wanted: next round
            have_[t] = w[t];
            tape_[t] = made;
            changed = true;
        }
        lamps();
        if (!changed) return;
        TapeSet* l = new TapeSet;
        for (int t = 0; t < 3; ++t) l->t[t] = tape_[t];
        delete pending_.exchange(l, std::memory_order_acq_rel);     // one the audio thread has not taken yet
    }

    static std::string pluginFolder()
    {
#if defined(SPOOLZ_PROBE)
        return ".";
#else
        return mpc::detail::computePluginFolder();
#endif
    }

    bool factory(int t, const Want& w, std::shared_ptr<const Tape>& out)
    {
        const char* name = kTapeNames[std::min(w.source, kTapes) - 1];
        for (int q = 0; q < 3; ++q) if (q != t && have_[q].source == w.source && tape_[q]) out = tape_[q];     // already here
        if (!out) out = loadTape(pluginDir_ + "/Content/Tapes/" + name + ".tape");
        say(knamea + t, name_[t], name);
        say(kinfoa + t, info_[t], out ? "Factory tape" : "File missing");
        if (!out) sayStatus(std::string("Missing: ") + name);
        return true;
    }

    // One WAV, or a folder of them, onto a track. False: stopped half way, because the player went on.
    bool printUser(int t, const Want& w, std::shared_ptr<const Tape>& out)
    {
        const std::string track(1, (char)('A' + t));
        std::string path;
        { std::lock_guard<std::mutex> lk(txt_); path = user_[t]; }
        if (path.empty())
        {
            say(knamea + t, name_[t], "Your Own");
            say(kinfoa + t, info_[t], "Pick one on LOAD");
            sayStatus("Pick a WAV or a folder for track " + track);
            return true;
        }
        std::string name = stem(path);
        const bool folder = !endsWithCI(path, ".wav");
        std::string found = folder ? path : relocate(path, pluginDir_);
        if (!folder && found.empty()) { shelf_.look(pluginDir_); found = shelf_.path(shelf_.find(path)); }    // the plugin was moved
        std::vector<BrowseEntry> files;
        if (folder) { name = baseName(path); files = listFolder(path, true); if (files.empty()) files = listFolder(relocateFolder(path, pluginDir_), true); }
        say(knamea + t, name_[t], fitText(name, 20));
        if (folder ? files.empty() : found.empty())
        {
            say(kinfoa + t, info_[t], "File missing");
            sayStatus("Missing: " + fitText(name, 26));
            return true;
        }
        auto stale = [&] { return stop_.load() || (!(wanted(t) == w) && !picking_.load()); };
        PrintJob job;
        job.mode = w.mode; job.fill = w.fill; job.colour = w.colour * 0.01f;
        std::vector<Source> src;
        std::string info;
        if (!folder)
        {
            sayStatus("Listening to " + fitText(name, 24) + "...");
            Source s;
            if (!loadWav(found, w.cut * 0.01f, kMaxSeconds, s.a)) { say(kinfoa + t, info_[t], "Cannot read it"); sayStatus("Cannot read " + fitText(name, 24)); return true; }
            trimStart(s.a, 0.02f);
            s.pitched = detectPitch(s.a, s.midi);
            if (!s.pitched) { const int n = noteInName(name); s.midi = n >= 24 ? (float)n : 60.0f; }
            if (w.root > 0)                                  // the player's word on the note; the ear still knows the cents
            {
                float cents = s.pitched ? s.midi - (float)w.root : 0.0f;
                cents -= 12.0f * std::round(cents / 12.0f);
                s.midi = (float)w.root + (std::fabs(cents) < 0.5f ? cents : 0.0f);
            }
            info = "Root " + noteName((int)std::lround(s.midi)) + (w.root > 0 ? "" : s.pitched ? ", heard" : ", a guess");
            src.push_back(std::move(s));
        }
        else
        {
            const size_t n = std::min<size_t>(files.size(), 96);
            std::vector<int> named(n, -1);
            std::vector<float> off;
            for (size_t i = 0; i < n; ++i)
            {
                if (stale()) return false;
                sayStatus("Listening " + std::to_string(i + 1) + " of " + std::to_string(n) + "...");
                Source s;
                if (!loadWav(files[i].path, w.cut * 0.01f, 3.0f, s.a)) continue;
                trimStart(s.a, 0.02f);
                s.pitched = detectPitch(s.a, s.midi);
                s.a.x = std::vector<float>();                // read again when its turn comes
                s.a.path = files[i].path; s.a.name = name;
                named[src.size()] = noteInName(stem(files[i].path));
                if (s.pitched && named[src.size()] >= 0) off.push_back(s.midi - (float)named[src.size()]);
                src.push_back(std::move(s));
            }
            if (!off.empty())                                // the names' octave, learnt from the files that could be heard
            {
                std::sort(off.begin(), off.end());
                const float o = 12.0f * std::round(off[off.size() / 2] / 12.0f);
                for (size_t i = 0; i < src.size(); ++i) if (!src[i].pitched && named[i] >= 0) { src[i].midi = (float)named[i] + o; src[i].pitched = true; }
            }
            if (src.empty()) { say(kinfoa + t, info_[t], "Cannot read them"); sayStatus("Nothing readable in " + fitText(name, 20)); return true; }
        }
        std::shared_ptr<Tape> made = printTape(src, job,
            [&](int k, int n) { if (stale()) return false; sayStatus("Printing track " + track + ": " + std::to_string(k + 1) + " of " + std::to_string(n)); return true; },
            [&](Source& s) { const bool ok = loadWav(s.a.path, w.cut * 0.01f, 9.0f, s.a); if (ok) trimStart(s.a, 0.02f); return ok; });
        if (!made) return false;
        if (folder) info = std::to_string(src.size()) + (made->pitched ? " files, by pitch" : " files, one a key");
        say(kinfoa + t, info_[t], info);
        sayStatus("Track " + track + ": " + fitText(name, 24));
        out = made;
        return true;
    }

    // The Bank knob: a file of the plugin's Banks folder goes on the track Load To names. It follows what is there.
    void banksTick()
    {
        const int n = bankKnob_.turned((int)std::lround(get(kbank)), nowMs() < quietUntil_.load(std::memory_order_relaxed));
        if (n == 0 && shelf_.look(pluginDir_)) mark(kbank);                       // back at None: look for new files
        const std::string file = n > 0 ? shelf_.path(n) : std::string();
        const int t = pick(get(kloadto), 3);
        if (!file.empty())
        {
            Audio a;
            if (loadWav(file, 0.0f, kMaxSeconds, a)) loadUser(t, file);
            else sayStatus("Cannot read " + fitText(stem(file), 24));
        }
        if (!bankKnob_.idle()) return;
        std::string there;                                                       // the player's file on that track
        if ((int)std::lround(get(kTape[t])) == 0) { std::lock_guard<std::mutex> lk(txt_); there = user_[t]; }
        const std::string now = std::to_string(t) + there;
        if (now == bankShown_) return;
        bankShown_ = now;
        const int place = shelf_.find(there);
        put(kbank, (float)place); bankKnob_.set(place);
        mark(kbank);                                                             // the same number may have another name now
    }

    // ----- browser: seven lines around the cursor, any of them can be touched ---------------------------------------------
    void setCursor(int c, bool moveKnob)
    {
        const int n = (int)brList_.size();
        brCursor_ = std::clamp(c, 0, n > 0 ? n - 1 : 0);
        if (!moveKnob) return;
        lastBrowse_ = n <= 1 ? 0 : (int)std::lround((double)brCursor_ * 999.0 / (double)(n - 1));
        put(kbrowse, (float)lastBrowse_);
    }
    void openFolder(const std::string& dir, const std::string& select)
    {
        brDir_ = dir;
        int other = 0;
        brList_ = dir.empty() ? listPlaces(pluginDir_) : listFolder(dir, false, &other);
        if (other > 0) sayStatus(std::to_string(other) + " AIFF/MP3/FLAC here: WAV only");
        int c = 0;
        for (size_t i = 0; i < brList_.size(); ++i) if (brList_[i].path == select) c = (int)i;
        setCursor(c, true);
        browserText();
    }
    void browserText()
    {
        const int n = (int)brList_.size();
        for (int k = 0; k < kLines; ++k)
        {
            const int i = brCursor_ + k - kLines / 2;
            std::string s;
            if (i >= 0 && i < n) s = brList_[(size_t)i].dir ? "[" + fitText(brList_[(size_t)i].name, 32) + "]" : fitText(brList_[(size_t)i].name, 34);
            if (n == 0 && k == kLines / 2) s = brDir_.empty() ? "(no drives found)" : "(no folders or WAV files)";
            say(kbrl1 + k, brLines_[k], s);
        }
        { std::lock_guard<std::mutex> lk(txt_); brPos_ = std::to_string(n > 0 ? brCursor_ + 1 : 0) + " / " + std::to_string(n); }
        mark(kbrowse);
        say(kbrpath, brPath_, brDir_.empty() ? std::string("Drives & places") : fitText(brDir_, 40));
    }
    void loadUser(int t, const std::string& path)
    {
        for (int q = 0; q < 4; ++q) if (q != 1 && q != 2) put(kRoot[t] + q, 0.0f);     // Root Auto, Cut In 0
        { std::lock_guard<std::mutex> lk(txt_); user_[t] = path; }
        ++serial_[t];
        put(kTape[t], 0.0f);
        mark(kTape[t]);                                      // its text has changed even when its value has not
        // the heads go to the track that was just filled, unless they already read it
        const int s = pick(get(kstation), 5);
        if (std::abs(s - 2 * t) > 1) put(kstation, (float)(2 * t));
    }
    void browserOpen()
    {
        if (brCursor_ < 0 || brCursor_ >= (int)brList_.size()) return;
        const BrowseEntry e = brList_[(size_t)brCursor_];
        if (e.dir) { openFolder(e.path, ""); return; }
        Audio look;                                          // a file that cannot be read leaves the track as it is
        if (!loadWav(e.path, 0.0f, 0.2f, look)) { sayStatus("Cannot read " + fitText(e.name, 24)); return; }
        loadUser(pick(get(kloadto), 3), e.path);
    }
    // the folder under the cursor, or else the one that is open
    void browserFolder()
    {
        std::string dir = brDir_;
        if (brCursor_ >= 0 && brCursor_ < (int)brList_.size() && brList_[(size_t)brCursor_].dir) dir = brList_[(size_t)brCursor_].path;
        if (dir.empty() || listFolder(dir, true).empty()) { sayStatus("No WAV files in that folder"); return; }
        loadUser(pick(get(kloadto), 3), dir);
    }
    void browserBack()
    {
        if (brDir_.empty()) return;
        const std::string from = brDir_;
        for (const BrowseEntry& pl : listPlaces(pluginDir_)) if (pl.path == from) { openFolder("", from); return; }
        const size_t k = from.find_last_of('/');
        openFolder(k == std::string::npos || k == 0 ? std::string() : from.substr(0, k), from);
    }
    void stepTape(int t, int dir)
    {
        bool own;
        { std::lock_guard<std::mutex> lk(txt_); own = !user_[t].empty(); }
        int n = (int)std::lround(get(kTape[t])) + dir;       // 0, the player's own, is in the round once there is one
        if (n > kTapes) n = own ? 0 : 1;
        if (n < 0 || (n == 0 && !own)) n = kTapes;
        put(kTape[t], (float)n);
    }
    // a touch on a track puts the heads on it; a second touch, between it and its neighbour
    void pickTrack(int t)
    {
        const int s = pick(get(kstation), 5);
        put(kstation, (float)(s != 2 * t ? 2 * t : t == 0 ? 1 : t == 1 ? 3 : 3));
    }
    bool pressed(int j) { return keyPressed(j, get(j)); }
    void browserTick()
    {
        for (int t = 0; t < 3; ++t)
        {
            if (pressed(kaprev + 2 * t)) stepTape(t, -1);
            if (pressed(kanext + 2 * t)) stepTape(t, 1);
            if (pressed(kpicka + t)) pickTrack(t);
        }
        if (pressed(kbrfolder)) browserFolder();
        if (pressed(kbrup)) { setCursor(brCursor_ - 1, true); browserText(); }
        if (pressed(kbrdown)) { setCursor(brCursor_ + 1, true); browserText(); }
        if (pressed(kbrback)) browserBack();
        if (pressed(kbropen)) browserOpen();
        for (int k = 0; k < kLines; ++k)
            if (pressed(kbrpk1 + k))
            {
                const int i = brCursor_ + k - kLines / 2;
                if (i < 0 || i >= (int)brList_.size()) continue;
                if (i != brCursor_) { setCursor(i, true); browserText(); }
                browserOpen();
            }
        const int v = (int)std::lround(get(kbrowse));               // the Browse knob: its whole travel is the list
        if (v != lastBrowse_)
        {
            lastBrowse_ = v;
            const int n = (int)brList_.size();
            const int c = n <= 1 ? 0 : std::clamp((int)std::lround((double)v * (double)(n - 1) / 999.0), 0, n - 1);
            if (c != brCursor_) { brCursor_ = c; browserText(); }
        }
    }

    // ----------------------------------------------------------------------------------------------------------------
    std::unique_ptr<Engine> engine_;
    std::string pluginDir_;
    // hand-over: worker -> pending_ -> audio (incoming_, then playing_) -> retired_ -> the worker frees it
    std::atomic<TapeSet*> pending_{ nullptr }, retired_{ nullptr };
    TapeSet* incoming_ = nullptr;
    TapeSet* playing_ = nullptr;
    std::atomic<bool> clear_{ true }, picking_{ false }, restored_{ false }, stop_{ false };
    std::atomic<int64_t> quietUntil_{ 0 };
    std::atomic<bool> dirty_[Count] = {};
    std::atomic<int> dirtyCount_{ 0 };
    std::atomic<bool> picked_{ false }, loaded_{ false };
    int hold_ = 0;
    bool waited_ = false, bent_ = false;
    int reportNext_ = 0, liveClock_ = 0, keyShown_[kKeyCount] = {};
    float keyLast_[Count] = {}, kept_[Count] = {};
    // worker
    std::thread worker_;
    std::mutex wakeMutex_, txt_;
    std::condition_variable wake_;
    std::shared_ptr<const Tape> tape_[3];
    Want seen_[3], have_[3];
    int64_t seenAt_ = 0;
    uint32_t serial_[3] = {};
    int printing_ = -1;
    gcbanks::Shelf shelf_{ gcbanks::wav }; gcbanks::Knob bankKnob_; std::string bankShown_;
    std::vector<BrowseEntry> brList_;
    std::string brDir_;
    int brCursor_ = 0, lastBrowse_ = 0;
    // texts, under txt_
    std::string user_[3], name_[3], info_[3], status_, brPath_, brPos_, brLines_[kLines];
};

// The entry: GC_PLUGIN_ENTRY's, plus the worker (started once the object is completely built, stopped on effClose before
// it is deleted) and the program pick.
namespace {
VstIntPtr spoolzDispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    Spoolz* p = e != nullptr && e->object != nullptr ? static_cast<Spoolz*>(static_cast<mpc::Plugin*>(e->object)) : nullptr;
    if (p != nullptr && opcode == effClose) p->stopWorker();
    const bool program = p != nullptr && opcode == effSetProgram;
    if (program) p->beforePick();
    const VstIntPtr r = gc::PresetReporting<Spoolz>::dispatcher(e, opcode, index, value, ptr, opt);
    if (program) p->afterPick();
    return r;
}
}  // namespace

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    AEffect* e = gc::PresetReporting<Spoolz>::create(host);
    if (e == nullptr) return nullptr;
    e->dispatcher = &spoolzDispatcher;
    if (e->object != nullptr) static_cast<Spoolz*>(static_cast<mpc::Plugin*>(e->object))->startWorker();
    return e;
}
#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) { return VSTPluginMain(host); }
#endif
