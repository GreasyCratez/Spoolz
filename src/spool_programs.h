// spool_programs.h - Spoolz factory programs, and how a full set of parameter values becomes engine settings. Shared by
// the plugin (src/Spoolz.cpp) and the tests, so the tests render exactly the programs that ship.
//
// SPDX-License-Identifier: MIT
#pragma once

#include "spool_engine.h"
#include "spool_params.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace spz {

struct KV { int p; float v; };
struct ProgDef { const char* name; std::vector<KV> kv; };

// Station 0 A, 1 A+B, 2 B, 3 B+C, 4 C. Sounds 0 Flute, 1 Strings, 2 Cello, 3 Choir, 4 Brass, 5 Vibes, 6 Reed, 7 Organ.
// The standard frame (the defaults): A Strings, B Flute, C Choir. Program 0 == the defaults.
inline const std::vector<ProgDef>& programs()
{
    static const std::vector<ProgDef> list = {
        { "Field Flutes", {} },
        { "Violin Frame", { { kStation, kStA }, { kTone, 66 }, { kWow, 22 } } },
        { "Eight Voices", { { kStation, kStC }, { kTone, 64 }, { kRelease, 32 }, { kWidth, 35 } } },
        { "Low Cello", { { kTrackA, kCello }, { kStation, kStA }, { kTone, 60 }, { kStart, 36 } } },
        { "Brass Section", { { kTrackC, kBrass }, { kStation, kStC }, { kTone, 76 }, { kStart, 40 }, { kWow, 20 } } },
        { "Motor Vibes", { { kTrackB, kVibes }, { kTone, 80 }, { kStart, 10 }, { kRelease, 40 }, { kWear, 12 } } },
        { "Clarinet Reel", { { kTrackB, kReed }, { kTone, 68 }, { kWow, 30 } } },
        { "Chapel Pipes", { { kTrackC, kOrgan }, { kStation, kStC }, { kTone, 70 }, { kWow, 12 }, { kFlutter, 14 }, { kRelease, 45 } } },
        { "Flute & Strings", { { kStation, kStAB }, { kTone, 70 } } },
        { "Strings & Brass", { { kTrackB, kBrass }, { kStation, kStAB }, { kTone, 72 }, { kStart, 36 } } },
        { "Choir & Flute", { { kStation, kStBC }, { kTone, 66 }, { kRelease, 30 } } },
        { "Worn Out Flute", { { kWear, 70 }, { kHiss, 55 }, { kWow, 45 }, { kFlutter, 40 }, { kTone, 58 }, { kDrift, 35 } } },
        { "Basement Tape", { { kStation, kStA }, { kWear, 55 }, { kHiss, 60 }, { kTone, 50 }, { kWow, 38 }, { kSag, 70 }, { kMech, 55 } } },
        { "Varispeed Choir", { { kStation, kStC }, { kKeys, kVari }, { kPitch, -18 }, { kTone, 60 }, { kWow, 35 } } },
        { "Hand on Flywheel", { { kStation, kStAB }, { kWow, 85 }, { kFlutter, 45 }, { kDrift, 60 }, { kSag, 65 } } },
        { "Short Tape", { { kLength, 3 }, { kReturn, 90 }, { kStation, kStA }, { kStart, 45 }, { kMech, 45 } } },
        { "Fresh Frame", { { kWow, 8 }, { kFlutter, 6 }, { kDrift, 5 }, { kSag, 15 }, { kWear, 0 }, { kHiss, 8 }, { kMech, 10 }, { kTone, 85 } } },
        { "Pressed Organ", { { kTrackA, kOrgan }, { kTrackB, kReed }, { kStation, kStAB }, { kTone, 66 }, { kRelease, 35 } } },
        { "Lullaby Vibes", { { kTrackB, kVibes }, { kTrackC, kChoir }, { kStation, kStBC }, { kTone, 62 }, { kWow, 40 }, { kWidth, 50 } } },
        { "Long Tape Strings", { { kLength, 16 }, { kStation, kStA }, { kReturn, 70 }, { kTone, 68 }, { kWidth, 45 } } },
        // BENT
        { "Bent: Weak Spring", { { kBBend, 1 }, { kBSpring, 70 }, { kMech, 45 } } },
        { "Bent: Hand Crank", { { kBBend, 1 }, { kBMotor, kMotorCrank }, { kStation, kStA }, { kBCapstan, 30 } } },
        { "Bent: Splice Stutter", { { kBBend, 1 }, { kBSplice, 85 }, { kBStretch, 35 }, { kStation, kStC } } },
        { "Bent: Magnet Head", { { kBBend, 1 }, { kBMagnet, 80 }, { kBAzimuth, 45 }, { kStation, kStAB }, { kWear, 40 } } },
    };
    return list;
}

inline std::vector<float> programValues(const ProgDef& p)
{
    std::vector<float> v((size_t)kNumParams);
    for (int i = 0; i < kNumParams; ++i) v[(size_t)i] = defaultValue(i);
    for (const KV& x : p.kv) v[(size_t)x.p] = x.v;
    return v;
}

// Plain parameter values -> engine settings (what the plugin does every block).
inline spe::Settings toSettings(const float* v)
{
    auto I = [&](int i) { return (int)std::lround(v[i]); };
    spe::Settings s;
    s.volumeDb = v[kVolume];
    s.pitchCents = v[kPitch];
    s.tone = v[kTone];
    s.station = std::clamp(I(kStation), 0, 4);
    s.track[0] = std::clamp(I(kTrackA), 0, kNumSounds - 1);
    s.track[1] = std::clamp(I(kTrackB), 0, kNumSounds - 1);
    s.track[2] = std::clamp(I(kTrackC), 0, kNumSounds - 1);
    s.wow = v[kWow]; s.flutter = v[kFlutter]; s.drift = v[kDrift]; s.sag = v[kSag]; s.wear = v[kWear]; s.hiss = v[kHiss];
    s.start = v[kStart]; s.ret = v[kReturn]; s.release = v[kRelease]; s.mech = v[kMech]; s.bleed = v[kBleed];
    s.length = std::clamp(v[kLength], 2.0f, 16.0f);
    s.keys = std::clamp(I(kKeys), 0, 2);
    s.velocity = v[kVelocity];
    s.bendRange = v[kBendRange];
    s.width = v[kWidth];
    s.bend = v[kBBend] >= 0.5f;
    s.bCapstan = v[kBCapstan]; s.bSpring = v[kBSpring]; s.bStretch = v[kBStretch]; s.bSplice = v[kBSplice];
    s.bAzimuth = v[kBAzimuth]; s.bMagnet = v[kBMagnet];
    s.bMotor = std::clamp(I(kBMotor), 0, 2);
    return s;
}

} // namespace spz
