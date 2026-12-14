// Spoolz.cpp - Spoolz: a tape-replay keyboard for standalone MPCs. Every key plays its own strip of tape: 8 seconds of
// a recorded note that starts a touch late, wobbles with the capstan, sags flat under big chords, and stops dead at the
// end of the strip until you let go. The recordings on the tape frame (flute, strings, cello, choir, brass, vibes,
// reed, organ) are synthesised here, note by note; nothing is sampled.
//
// SPDX-License-Identifier: MIT
//
// The DSP lives in src/spool_engine.h, the parameter list in src/spool_params.h and the programs in
// src/spool_programs.h (all shared with the tests). This file feeds MIDI to the engine at its sample offsets.
//
// Threads: Spoolz never calls the host (bar the preset report after a program pick, gc_preset_report.h), never writes
// its own parameters and starts no threads. prepare()/reset() can arrive on the UI thread while process() runs, so they
// only raise a flag; the engine is reset at the start of the next block, on the audio thread.
//
// MIDI: notes (G2..F5 are the 35 strips; Keys decides the rest), pitch bend (the motor, Bend Range), mod wheel (more
// wow), channel aftertouch (the pads pressed harder), sustain (holds the pads), all notes off / all sound off.

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "spool_engine.h"
#include "spool_params.h"
#include "spool_programs.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace spz;

class Spoolz : public mpc::Plugin
{
public:
    Spoolz() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        auto pct = [&](const char* id, const char* name, int idx) { addParam(floatParam(id, name, 0.0f, 100.0f, defaultValue(idx), "", 0)); };
        auto choice = [&](const char* id, const char* name, std::vector<std::string> c, int idx) { addParam(choiceParam(id, name, std::move(c), (int)defaultValue(idx))); };
        const std::vector<std::string> sounds = { "Flute", "Strings", "Cello", "Choir", "Brass", "Vibes", "Reed", "Organ" };
        // param 0: Volume (ours; the host nudges parameter 0 on load)
        addParam(floatParam("volume", "Volume", -40.0f, 6.0f, defaultValue(kVolume), "", 1));
        // the keyboard's own panel: the speed knob, the tone, the station selector, and the frame
        addParam(floatParam("pitch", "Pitch", -100.0f, 100.0f, defaultValue(kPitch), "", 0));
        pct("tone", "Tone", kTone);
        choice("station", "Station", { "A", "A+B", "B", "B+C", "C" }, kStation);
        choice("tracka", "Track A", sounds, kTrackA);
        choice("trackb", "Track B", sounds, kTrackB);
        choice("trackc", "Track C", sounds, kTrackC);
        // the tape and the transport
        pct("wow", "Wow", kWow);
        pct("flutter", "Flutter", kFlutter);
        pct("drift", "Drift", kDrift);
        pct("sag", "Sag", kSag);
        pct("wear", "Wear", kWear);
        pct("hiss", "Hiss", kHiss);
        pct("start", "Start", kStart);
        pct("return", "Return", kReturn);
        pct("release", "Release", kRelease);
        pct("mech", "Mech", kMech);
        pct("bleed", "Bleed", kBleed);
        addParam(floatParam("length", "Tape", 2.0f, 16.0f, defaultValue(kLength), "", 1));
        choice("keys", "Keys", { "Fold", "Vari", "Real" }, kKeys);
        pct("velocity", "Velocity", kVelocity);
        addParam(intParam("bendrange", "Bend Range", 0, 12, (int)defaultValue(kBendRange)));
        pct("width", "Width", kWidth);
        // BENT: bends on the transport. Plugin-only; all inert while Bend is Off (stock, bit for bit).
        pct("b_capstan", "Capstan", kBCapstan);
        pct("b_spring", "Spring", kBSpring);
        pct("b_stretch", "Stretch", kBStretch);
        pct("b_splice", "Splice", kBSplice);
        pct("b_azimuth", "Azimuth", kBAzimuth);
        pct("b_magnet", "Magnet", kBMagnet);
        choice("b_motor", "Motor", { "AC", "DC", "Crank" }, kBMotor);
        addParam(boolParam("b_bend", "Bend", false));
        if (numParams() != kNumParams) mpc::log("Spoolz: parameter count mismatch");
        for (int i = 0; i < numParams() && i < kNumParams; ++i)
            if (param(i).def != defaultValue(i)) mpc::log("Spoolz: parameter default mismatch");

        for (const ProgDef& p : programs()) addProgram(p.name, programValues(p));
        engine_.prepare(48000.0f);   // ready even if a host skipped prepare(); redone on the audio thread
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        pendingFs_.store(sampleRate > 1000.0 ? sampleRate : 48000.0, std::memory_order_release);
        resetPending_.store(true, std::memory_order_release);
    }

    void reset() override { resetPending_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        const double newFs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (newFs > 0.0) { engine_.prepare((float)newFs); resetPending_.store(true); }
        if (resetPending_.exchange(false, std::memory_order_acq_rel)) engine_.reset();

        const int n = ctx.numFrames;
        if (ctx.numOutputs < 1 || !ctx.outputs || n <= 0) return;
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        if (!outL) return;

        float v[kNumParams];
        for (int i = 0; i < kNumParams; ++i) v[i] = get(i);
        engine_.set(toSettings(v));

        int done = 0;
        int e = 0;
        while (done < n)
        {
            while (e < ctx.numMidiEvents && ctx.midi && ctx.midi[e].sampleOffset <= done) handle(ctx.midi[e++]);
            int until = n;
            if (e < ctx.numMidiEvents && ctx.midi) until = std::clamp(ctx.midi[e].sampleOffset, done + 1, n);
            for (int pos = done; pos < until;)
            {
                const int blk = std::min(kChunk, until - pos);
                engine_.render(outL + pos, outR ? outR + pos : scratch_, blk);
                pos += blk;
            }
            done = until;
        }
        while (e < ctx.numMidiEvents && ctx.midi) handle(ctx.midi[e++]);
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[48];
        const int iv = (int)std::lround(v);
        auto pctS = [&](float x) { std::snprintf(buf, sizeof buf, "%d %%", (int)std::lround(x)); return std::string(buf); };
        switch (index)
        {
            case kVolume:
                if (v <= -39.95f) { out = "-40.0 dB"; return true; }
                std::snprintf(buf, sizeof buf, "%+.1f dB", (double)v); out = buf; return true;
            case kPitch:
                std::snprintf(buf, sizeof buf, "%+d ct", iv); out = iv == 0 ? "0 ct" : buf; return true;
            case kTone: out = iv >= 100 ? "Open" : pctS(v); return true;
            case kLength: std::snprintf(buf, sizeof buf, "%.1f s", (double)v); out = buf; return true;
            case kBendRange:
                if (iv == 0) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%d st", iv); out = buf; return true;
            case kReturn:
            {
                std::snprintf(buf, sizeof buf, "%.1fx", 1.0 + 9.0 * (double)v / 100.0); out = buf; return true;
            }
            case kStart: case kRelease:
            {
                const double a = (double)v / 100.0;
                const double ms = index == kStart ? 2.0 + 25.0 * a : 5.0 + 300.0 * a * a;
                std::snprintf(buf, sizeof buf, "%d (%d ms)", iv, (int)std::lround(ms)); out = buf; return true;
            }
            case kVelocity: case kWidth: case kWow: case kFlutter: case kDrift: case kSag: case kWear: case kHiss:
            case kMech: case kBleed:
                out = iv <= 0 ? "Off" : pctS(v); return true;
            case kBCapstan: case kBSpring: case kBStretch: case kBSplice: case kBAzimuth: case kBMagnet:
                out = iv <= 0 ? "Off" : pctS(v); return true;
            default: break;
        }
        return false;
    }

private:
    static constexpr int kChunk = 256;

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Spoolz";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('S', 'p', 'o', 'l');   // == "uid" in plugin.json
        i.version = 1000;
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        i.sendsMidi = false;
        i.wantsMidi = true;
        i.tailSamples = 2 * 48000;   // the longest pad lift (Release 100: 0.3 s time constant) and the tape-end clunk
        return i;
    }

    void handle(const mpc::MidiEvent& m)
    {
        if (m.isNoteOn()) engine_.noteOn(m.note(), m.velocity());
        else if (m.isNoteOff()) engine_.noteOff(m.note());
        else if (m.isPitchBend()) engine_.pitchWheel((float)m.pitchBend() / 8192.0f);
        else if (m.isAftertouch()) engine_.pressure((float)m.data[1] / 127.0f);
        else if (m.isAllNotesOff()) engine_.allNotesOff();
        else if (m.isController())
        {
            if (m.controller() == 1) engine_.modWheel((float)m.controllerValue() / 127.0f);
            else if (m.controller() == 64) engine_.sustain(m.controllerValue() >= 64);
        }
    }

    spe::Engine engine_;
    float scratch_[kChunk] = {};
    std::atomic<double> pendingFs_{ 0.0 };
    std::atomic<bool> resetPending_{ true };
};

GC_PLUGIN_ENTRY(Spoolz)
