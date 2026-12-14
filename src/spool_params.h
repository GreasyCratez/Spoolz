// spool_params.h - Spoolz's parameter list: indices, ids, ranges and defaults, shared by the plugin and the tests.
// Identity rule: once released, never reorder or remove; append new parameters at the end (after BENT).
//
// SPDX-License-Identifier: MIT
#pragma once

namespace spz {

enum ParamIndex
{
    kVolume = 0,     // dB, -40..+6 (param 0: the host nudges it on load; it is only the output level)
    // the instrument's own panel, in the order of the real tape-replay keyboard's front: Pitch, Tone, Station
    kPitch,          // motor speed, cents -100..+100 (the speed / "tuning" knob)
    kTone,           // 0..100 treble cut, 100 = open
    kStation,        // choice A, A+B, B, B+C, C: where the head block sits on the three-track frame
    kTrackA,         // choice: which recording is on track A of the frame
    kTrackB,
    kTrackC,
    // the tape and the transport (ours: what the real machine does, made adjustable)
    kWow,            // 0..100 slow capstan / flywheel wobble
    kFlutter,        // 0..100 fast flutter
    kDrift,          // 0..100 motor speed wandering over seconds
    kSag,            // 0..100 motor drag when many keys are down (notes go flat)
    kWear,           // 0..100 worn tape: duller, drop-outs that sit at the same place on each strip
    kHiss,           // 0..100 tape noise of every strip on a head
    kStart,          // 0..100 how slowly the pinch roller gets the tape up to speed (pitch scoop, soft onset)
    kReturn,         // 0..100 return spring: how fast a strip winds back (0 = as slow as it played, 100 = 10x)
    kRelease,        // 0..100 how slowly the pressure pad lifts off the head
    kMech,           // 0..100 key clack and pad thump
    kBleed,          // 0..100 crosstalk from the neighbouring track
    kLength,         // seconds 2..16 of tape per strip (the real one: 8)
    kKeys,           // choice Fold / Vari / Real: what keys outside the 35-note G2-F5 range do
    kVelocity,       // 0..100 how much the key velocity sets the level (the real keyboard has none: 0)
    kBendRange,      // 0..12 semitones the pitch wheel moves the motor
    kWidth,          // 0..100 strips spread across the stereo field (the real one is mono: 0)
    // BENT: plugin-only bends on the transport. All inert while Bend is Off (bit-identical stock sound).
    kBCapstan,       // 0..100 capstan speed pot: the motor hunts and drags hard under load
    kBSpring,        // 0..100 tired return springs: strips stop short of the start, notes begin part-way in
    kBStretch,       // 0..100 stretched tape: every strip sags flat and crinkles towards its end
    kBSplice,        // 0..100 bad splices: the tape skips back at each splice (stutters)
    kBAzimuth,       // 0..100 head knocked off azimuth: comb, dull top, more bleed
    kBMagnet,        // 0..100 magnetised head: each play erases its strip a little more (persists while loaded)
    kBMotor,         // choice AC / DC / Crank: the motor swapped
    kBBend,          // bool: the master switch. Off = stock, bit for bit
    kNumParams
};

enum Sound { kFlute, kStrings, kCello, kChoir, kBrass, kVibes, kReed, kOrgan, kNumSounds };
enum Station { kStA, kStAB, kStB, kStBC, kStC };
enum KeysMode { kFold, kVari, kReal };
enum MotorKind { kMotorAC, kMotorDC, kMotorCrank };

inline const char* soundName(int i)
{
    static const char* n[kNumSounds] = { "Flute", "Strings", "Cello", "Choir", "Brass", "Vibes", "Reed", "Organ" };
    return (i >= 0 && i < kNumSounds) ? n[i] : "?";
}

// Defaults == the first factory program ("Field Flutes": the flute track of the standard frame).
inline float defaultValue(int i)
{
    switch (i)
    {
        case kVolume: return -3.0f;
        case kPitch: return 0.0f;
        case kTone: return 72.0f;
        case kStation: return (float)kStB;
        case kTrackA: return (float)kStrings;
        case kTrackB: return (float)kFlute;
        case kTrackC: return (float)kChoir;
        case kWow: return 25.0f;
        case kFlutter: return 20.0f;
        case kDrift: return 15.0f;
        case kSag: return 40.0f;
        case kWear: return 20.0f;
        case kHiss: return 25.0f;
        case kStart: return 30.0f;
        case kReturn: return 50.0f;
        case kRelease: return 20.0f;
        case kMech: return 25.0f;
        case kBleed: return 12.0f;
        case kLength: return 8.0f;
        case kKeys: return (float)kFold;
        case kVelocity: return 0.0f;
        case kBendRange: return 2.0f;
        case kWidth: return 25.0f;
        case kBMotor: return (float)kMotorAC;
        default: return 0.0f;   // bends 0, Bend Off
    }
}

} // namespace spz
