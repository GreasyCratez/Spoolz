// files_test.cpp - the player's own samples, end to end, on Linux with the real folder layout (tools/files_test.py):
// browse, load, play in tune across the keys, a folder by pitch, a folder of hits, save, reopen, broken and missing files.
#include "mpc_vst2_abi.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <map>
#include <string>
#include <thread>
#include <vector>
static int bad;
static void check(bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); bad += !ok; }
static VstIntPtr host(AEffect* e, VstInt32 op, VstInt32 i, VstIntPtr, void*, float v)
{
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterAutomate && e) e->setParameter(e, i, v);
    return 0;
}
struct Rig
{
    AEffect* fx; std::map<std::string, int> id; std::vector<float> L;
    VstIntPtr d(int op, int i = 0, VstIntPtr v = 0, void* p = nullptr, float o = 0) { return fx->dispatcher(fx, op, i, v, p, o); }
    explicit Rig(AEffect* e) : fx(e)
    {
        d(effOpen); d(effSetSampleRate, 0, 0, nullptr, 44100); d(effSetBlockSize, 0, 128); d(effMainsChanged, 0, 1);
        for (int i = 0; i < fx->numParams; ++i) { char b[256] = {}; d(effGetParamName, i, 0, b); id[b] = i; }
    }
    ~Rig() { d(effClose); }
    std::string text(const char* n) { char b[256] = {}; d(effGetParamDisplay, id.at(n), 0, b); return b; }
    void run(double sec) { float l[128], r[128]; float* o[2] = { l, r }; L.clear();
        for (int b = 0; b < sec * 344.5; ++b) { fx->processReplacing(fx, o, o, 128); L.insert(L.end(), l, l + 128); std::this_thread::sleep_for(std::chrono::microseconds(1200)); } }
    void press(const char* n) { const int i = id.at(n); fx->setParameter(fx, i, fx->getParameter(fx, i) > .5f ? 0.f : 1.f); run(.15); }
    void set(const char* n, float v) { fx->setParameter(fx, id.at(n), v); }
    void note(int k, bool on) { VstMidiEvent m{}; m.type = kVstMidiType; m.byteSize = sizeof m; m.midiData[0] = (char)(on ? 0x90 : 0x80); m.midiData[1] = (char)k; m.midiData[2] = 100;
        VstEvents e{}; e.numEvents = 1; e.events[0] = (VstEvent*)&m; d(effProcessEvents, 0, 0, &e); }
    int line(const std::string& want) { for (int k = 1; k <= 7; ++k) if (text(("Browse Line " + std::to_string(k)).c_str()).find(want) != std::string::npos) return k; return 0; }
    bool seek(const std::string& want) { for (int n = 0; n < 12 && !line(want); ++n) press("Browse Up"); for (int n = 0; n < 12 && !line(want); ++n) press("Browse Down"); return line(want) > 0; }
    bool pick(const std::string& want) { if (!seek(want)) return false; const int k = line(want); press(("Browse Pick " + std::to_string(k)).c_str()); return true; }
    void show(const char* t) { std::printf("   %s: %s\n", t, text("Browse Path").c_str()); for (int k = 1; k <= 7; ++k) std::printf("      | %s\n", text(("Browse Line " + std::to_string(k)).c_str()).c_str()); std::printf("      status: %s / %s / %s\n", text("Status").c_str(), text("Name A").c_str(), text("Info A").c_str()); }
    bool wait(const char* n, const char* want, double sec = 20) { for (double t = 0; t < sec; t += .3) { if (text(n).find(want) != std::string::npos) return true; run(.3); } return false; }
    double hz()                                                        // autocorrelation: the first strong peak, 80..800 Hz
    {
        std::vector<double> c(560); const size_t o = L.size() / 3; double top = 0;
        for (int lag = 50; lag < 560; ++lag) { double s = 0, e = 1e-9; for (size_t i = o; i < o + 12000; ++i) { s += L[i] * L[i + lag]; e += .5 * (L[i] * L[i] + L[i + lag] * L[i + lag]); } top = std::fmax(top, c[lag] = s / e); }
        for (int g = 55; g < 550; ++g) if (c[g] > .9 * top && c[g] >= c[g - 1] && c[g] >= c[g + 1])
            return 44100.0 / (g + .5 * (c[g - 1] - c[g + 1]) / (c[g - 1] - 2 * c[g] + c[g + 1]));
        return 0;
    }
    double peak() { double m = 0; for (float x : L) m = std::fmax(m, std::fabs(x)); return m; }
};
int main(int, char** a)
{
    void* h = dlopen(a[1], RTLD_NOW);
    if (!h) { std::printf("%s\n", dlerror()); return 1; }
    auto entry = (AEffect* (*)(audioMasterCallback))dlsym(h, "VSTPluginMain");
    auto t0 = std::chrono::steady_clock::now();
    AEffect* made = entry(host);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("made in %.0f ms\n", ms); check(ms < 60, "the host does not wait for the tapes");
    Rig* r = new Rig(made);
    r->run(2); r->show("start");
    r->note(60, true); r->run(.8); check(r->peak() > .02, "the factory tapes are found and play"); r->note(60, false);
    r->d(effSetProgram, 0, r->fx->numPrograms - 1); r->run(1);                                   // Init
    if (r->line("Spoolz Tapes")) r->pick("Spoolz Tapes");
    r->show("Spoolz Tapes");
    check(r->seek("Sub") && r->seek("Tone A3"), "the folder lists the files and the sub-folders");
    check(r->line("notes") == 0 && r->line("song") == 0, "and not other kinds of file");
    r->pick("Tone A3"); check(r->wait("Info A", "heard"), "a touch prints the file on track A"); r->show("loaded");
    for (int k : { 45, 57, 69, 76 })
    {
        r->note(k, true); r->run(1.2); const double want = 440 * std::pow(2, (k - 69) / 12.0), got = r->hz();
        std::printf("   key %d: %.1f Hz, wanted %.1f, peak %.3f\n", k, got, want, r->peak());
        check(std::fabs(got / want - 1) < .012 && r->peak() > .02, "in tune"); r->note(k, false); r->run(.6);
    }
    void* chunk = nullptr; VstIntPtr size = r->d(effGetChunk, 0, 0, &chunk); std::vector<char> tone((char*)chunk, (char*)chunk + size);
    r->pick("Sub"); r->run(.3); check(r->pick("Deep"), "a file in a sub-folder"); check(r->wait("Name A", "Deep") && r->wait("Info A", "Root"), "loads (24-bit stereo 96 kHz)");
    size = r->d(effGetChunk, 0, 0, &chunk); std::vector<char> state((char*)chunk, (char*)chunk + size);
    { Rig q(entry(host)); q.d(effSetChunk, 0, size, state.data()); check(q.wait("Info A", "Root") && q.text("Name A") == "Deep", "a saved project finds it again"); }
    r->press("Browse Back"); r->run(.3);
    check(r->pick("Broken"), "a broken file"); r->run(1); std::printf("   status: %s\n", r->text("Status").c_str());
    check(r->text("Status").find("Cannot read") == 0, "says it cannot be read"); r->note(60, true); r->run(.8); check(r->peak() > .01, "and the old tape still plays"); check(r->text("Name A") == "Deep", "and keeps its name"); r->note(60, false);
    r->set("Load To", .5f); r->run(.2);
    check(r->pick("By Note"), "a folder opens"); r->run(.3); r->press("Load Folder");
    check(r->wait("Info B", "by pitch"), "Load Folder prints it on track B, by pitch"); std::printf("   B: %s, %s\n", r->text("Name B").c_str(), r->text("Info B").c_str());
    r->note(52, true); r->run(1.2); std::printf("   key 52: %.1f Hz\n", r->hz()); check(std::fabs(r->hz() / 164.81 - 1) < .012, "in tune, from the nearest file"); r->note(52, false);
    r->press("Browse Back"); r->run(.3); r->set("Load To", 1); r->run(.2); check(r->pick("Hits"), "a folder of hits"); r->run(.3); r->press("Load Folder");
    check(r->wait("Info C", "one a key"), "goes one to a key"); std::printf("   C: %s, %s\n", r->text("Name C").c_str(), r->text("Info C").c_str());
    check(r->text("Name A") == "Deep", "track A keeps its own");
    delete r;
    std::rename((std::string(a[2]) + "/Sub/Deep.wav").c_str(), (std::string(a[2]) + "/Sub/gone.wav").c_str());
    { Rig q(entry(host)); q.d(effSetChunk, 0, size, state.data()); check(q.wait("Status", "Missing"), "a missing file is named"); std::printf("   status: %s\n", q.text("Status").c_str()); }
    { Rig q(entry(host)); q.d(effSetChunk, 0, (VstInt32)tone.size(), tone.data()); check(q.wait("Info A", "heard"), "the other project still opens"); }
    {   // the Banks folder in the plugin's own folder, on the Bank knob: no file page needed
        std::string plug = a[1]; for (int k = 0; k < 2; ++k) plug = plug.substr(0, plug.find_last_of('/'));
        const auto rest = [] { std::this_thread::sleep_for(std::chrono::milliseconds(2100)); };     // the quiet after a load
        const auto is = [](Rig& q, const char* n, const char* want) {
            for (int k = 0; k < 60 && q.text(n) != want; ++k) q.run(.3);
            if (q.text(n) != want) std::printf("   %s is \"%s\", wanted \"%s\"\n", n, q.text(n).c_str(), want);
            return q.text(n) == want; };
        const auto turn = [](Rig& q, int n) { q.set("Bank", n / 99.f); q.run(1.5); };
        std::vector<char> kept;
        {
            Rig q(entry(host)); rest(); q.run(1);
            q.d(effSetProgram, 0, q.fx->numPrograms - 1); q.run(1);
            check(q.line("Banks") > 0, "the file page has a Banks place");
            check(is(q, "Bank", "None"), "Bank is at None");
            turn(q, 1); check(is(q, "Bank", "Alpha") && is(q, "Name A", "Alpha"), "Bank 1 loads the first file");
            q.note(60, true); q.run(1); check(q.peak() > .01, "and it sounds"); q.note(60, false);
            turn(q, 3); check(is(q, "Name A", "Beta"), "a file in a folder inside");
            turn(q, 4); check(is(q, "Name A", "Own"), "a Banks folder straight in the plugin's folder");
            turn(q, 2); check(q.text("Name A") == "Own" && q.text("Status").find("Cannot read") == 0, "a broken file changes nothing and says so");
            turn(q, 70); check(q.text("Bank") == "--" && q.text("Name A") == "Own", "past the last file nothing changes");
            q.set("Load To", .5f); q.run(.6); check(is(q, "Bank", "None") && q.text("Name B") != "Own", "Load To the other place: the knob shows what is there");
            turn(q, 1); check(is(q, "Name B", "Alpha") && q.text("Name A") == "Own", "and loads there only");
            q.set("Load To", 0); q.run(.6); check(is(q, "Bank", "Own") && q.text("Name A") == "Own", "back: the knob shows the first place's file, nothing reloaded");
            void* c = nullptr; const VstIntPtr n = q.d(effGetChunk, 0, 0, &c); kept.assign((char*)c, (char*)c + n);
        }
        std::remove((plug + "/Content/Banks/Bad.wav").c_str());                  // the files after it move down one
        Rig q(entry(host)); q.d(effSetChunk, 0, (VstIntPtr)kept.size(), kept.data()); q.run(1); rest(); q.run(1);
        check(is(q, "Name A", "Own") && is(q, "Name B", "Alpha") && is(q, "Bank", "Own"), "a project brings file and knob back");
        check((int)(q.fx->getParameter(q.fx, q.id.at("Bank")) * 99 + .5f) == 3, "the knob at the file's new number");
        if (q.line("Spoolz Tapes")) q.pick("Spoolz Tapes");
        check(q.pick("Tone A3"), "a file from the file page"); check(is(q, "Name A", "Tone A3") && is(q, "Bank", "None"), "puts the knob at None");
    }
    std::printf(bad ? "FAILED\n" : "PASS\n");
    return bad != 0;
}
