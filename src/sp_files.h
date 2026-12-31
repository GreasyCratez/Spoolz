// sp_files.h - finding and reading samples for Spoolz: WAV files (folded to mono, as a tape track is), the browser's places and
// folder listings, finding a saved sample again when its drive has moved. Worker thread only (allocates, does I/O).
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
//
// File access uses only fopen/fread/opendir/readdir (no stat: its arm32 ABI broke an earlier plugin, DualBank).
// Adapted from GreasyCratez' Strain (strain_files.h).

#pragma once

#include "sp_tape.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <dirent.h>
#else
#include "win_files.h"
#endif

namespace sp {
#if defined(_WIN32)
using namespace winfs;
#endif

inline std::string lowerOf(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); return s; }
inline bool endsWithCI(const std::string& s, const char* suf)
{
    const size_t n = std::strlen(suf);
    return s.size() >= n && lowerOf(s.substr(s.size() - n)) == suf;
}
inline std::string baseName(const std::string& p) { const size_t k = p.find_last_of('/'); return k == std::string::npos ? p : p.substr(k + 1); }
inline std::string dirOf(const std::string& p) { const size_t k = p.find_last_of('/'); return k == std::string::npos ? std::string() : p.substr(0, k); }
inline std::string stem(const std::string& p)
{
    std::string b = baseName(p);
    const size_t k = b.find_last_of('.');
    return k == std::string::npos ? b : b.substr(0, k);
}
// The drive a plugin folder sits on: <drive>/VST2 Plugins/<plugin folder>
inline std::string driveOf(const std::string& pluginFolder) 
{
#if defined(_WIN32)
    (void)pluginFolder;
    return winfs::documents();                                       // Program Files cannot be written
#else
    return dirOf(dirOf(pluginFolder));
#endif
}

inline bool fileExists(const std::string& p)
{
    if (std::FILE* f = std::fopen(p.c_str(), "rb")) { std::fclose(f); return true; }
    return false;
}
inline bool dirExists(const std::string& p)
{
    if (DIR* d = opendir(p.c_str())) { closedir(d); return true; }
    return false;
}

// a name cut to fit a display line: the start and the end of it
inline std::string fitText(const std::string& s, size_t maxLen)
{
    if (s.size() <= maxLen) return s;
    const size_t tail = maxLen / 3;
    return s.substr(0, maxLen - tail - 2) + ".." + s.substr(s.size() - tail);
}

struct BrowseEntry
{
    std::string name, path;
    bool dir = false;
};

constexpr size_t kMaxListed = 10000;   // entries one folder shows (a big sample library has thousands)

// audio files the browser cannot load (so it can say why they are not listed)
inline bool isOtherAudio(const std::string& n)
{
    for (const char* e : { ".aif", ".aiff", ".mp3", ".flac", ".ogg", ".m4a", ".caf", ".wv", ".opus" })
        if (endsWithCI(n, e)) return true;
    return false;
}

// sub-folders first, then WAV files, each in name order. Every entry of the folder is read before sorting, so a
// file never goes missing in a big folder; `otherAudio` counts AIFF / MP3 / FLAC... files that are left out.
inline std::vector<BrowseEntry> listFolder(const std::string& dir, bool wavsOnly = false, int* otherAudio = nullptr)
{
    std::vector<BrowseEntry> out;
    if (otherAudio) *otherAudio = 0;
    DIR* d = opendir(dir.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d))
    {
        std::string n = e->d_name;
        if (n.empty() || n[0] == '.') continue;                  // hidden files, macOS "._" shadows
        BrowseEntry b;
        b.name = n;
        b.path = dir + "/" + n;
        bool isDir = e->d_type == DT_DIR;
        if (e->d_type != DT_DIR && e->d_type != DT_REG) isDir = dirExists(b.path);   // unknown type, links
        if (isDir && wavsOnly) continue;
        if (!isDir && !endsWithCI(n, ".wav") && !endsWithCI(n, ".wave"))
        {
            if (otherAudio && isOtherAudio(n)) ++*otherAudio;
            continue;
        }
        b.dir = isDir;
        if (!isDir) b.name = stem(n);
        out.push_back(std::move(b));
        if (out.size() >= 4 * kMaxListed) break;                 // (a runaway folder: stop reading somewhere)
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const BrowseEntry& a, const BrowseEntry& b) {
        if (a.dir != b.dir) return a.dir;
        return lowerOf(a.name) < lowerOf(b.name);
    });
    if (out.size() > kMaxListed) out.resize(kMaxListed);
    return out;
}

// where the browser starts: "Spoolz Tapes" and the root of the plugin's drive, every drive
inline std::vector<BrowseEntry> listPlaces(const std::string& pluginFolder)
{
    std::vector<BrowseEntry> out;
    auto add = [&](const std::string& name, const std::string& path) {
        for (auto& o : out) if (o.path == path) return;
        if (!dirExists(path)) return;
        BrowseEntry b;
        b.name = name; b.path = path; b.dir = true;
        out.push_back(b);
    };
    const std::string drive = driveOf(pluginFolder);
    if (!drive.empty())
    {
        add("Spoolz Tapes", drive + "/Spoolz Tapes");
        add(baseName(drive), drive);
    }
    add("Banks", pluginFolder + "/Content/Banks");
#if !defined(_WIN32)
    for (const char* root : { "/media", "/mnt" })
    {
        if (DIR* d = opendir(root))
        {
            std::vector<std::string> names;
            while (dirent* e = readdir(d))
            {
                std::string n = e->d_name;
                if (!n.empty() && n[0] != '.') names.push_back(n);
            }
            closedir(d);
            std::sort(names.begin(), names.end());
            for (auto& n : names) add(n, std::string(root) + "/" + n);
        }
    }
#else
    for (const auto& p : winfs::allPlaces()) add(p.first, p.second);
#endif
    return out;
}

// A saved path whose drive is gone or renamed: the same path on another drive.
inline std::string relocate(const std::string& path, const std::string& pluginFolder)
{
    if (path.empty() || fileExists(path)) return path;
    for (const char* root : { "/media/", "/mnt/" })
    {
        const size_t rl = std::strlen(root);
        if (path.compare(0, rl, root) != 0) continue;
        const size_t k = path.find('/', rl);
        if (k == std::string::npos) continue;
        const std::string rest = path.substr(k);
        for (const BrowseEntry& pl : listPlaces(pluginFolder))
            if (pl.path.compare(0, rl, root) == 0 && pl.path.find('/', rl) == std::string::npos && fileExists(pl.path + rest))
                return pl.path + rest;
    }
    return std::string();
}

// the same for a folder
inline std::string relocateFolder(const std::string& path, const std::string& pluginFolder)
{
    for (const char* root : { "/media/", "/mnt/" })
    {
        const size_t rl = std::strlen(root), k = path.find('/', rl);
        if (path.compare(0, rl, root) != 0 || k == std::string::npos) continue;
        for (const BrowseEntry& pl : listPlaces(pluginFolder))
            if (pl.path.compare(0, rl, root) == 0 && pl.path.find('/', rl) == std::string::npos && !listFolder(pl.path + path.substr(k), true).empty()) return pl.path + path.substr(k);
    }
    return path;
}

// Read part of a WAV (PCM 8/16/24/32 or float32, any channel count: the first two are folded to one): from
// cutIn (0..1 of the file) for at most `seconds`. Rates above 48 kHz are halved (pairs averaged) until they are not.
inline bool loadWav(const std::string& path, float cutIn, float seconds, Audio& a)
{
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t h[12];
    auto u16 = [](const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); };
    auto u32 = [&](const uint8_t* p) { return u16(p) | (u16(p + 2) << 16); };
    bool ok = std::fread(h, 1, 12, f) == 12 && (std::memcmp(h, "RIFF", 4) == 0 || std::memcmp(h, "RF64", 4) == 0) &&
              std::memcmp(h + 8, "WAVE", 4) == 0;
    uint32_t format = 0, channels = 0, rate = 0, bits = 0, dataLen = 0;
    bool haveData = false;
    while (ok && !haveData)
    {
        uint8_t ch[8];
        if (std::fread(ch, 1, 8, f) != 8) break;
        const uint32_t len = u32(ch + 4);
        if (std::memcmp(ch, "fmt ", 4) == 0 && len >= 16)
        {
            uint8_t fm[40] = { 0 };
            const size_t want = len < 40 ? len : 40;
            if (std::fread(fm, 1, want, f) != want) break;
            format = u16(fm); channels = u16(fm + 2); rate = u32(fm + 4); bits = u16(fm + 14);
            if (format == 0xFFFE && len >= 26) format = u16(fm + 24);
            if (len + (len & 1u) > want) std::fseek(f, (long)(len + (len & 1u) - want), SEEK_CUR);
        }
        else if (std::memcmp(ch, "data", 4) == 0) { dataLen = len; haveData = true; }
        else if (len == 0xFFFFFFFFu) break;                      // a broken chunk size: nothing after it can be found
        else if (std::fseek(f, (long)(len + (len & 1u)), SEEK_CUR) != 0) break;
    }
    const bool isFloat = format == 3 && bits == 32;
    if (!haveData || channels < 1 || channels > 16 || rate < 1000 || rate > 400000 ||
        !(isFloat || (format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32))))
    {
        std::fclose(f);
        return false;
    }
    int halvings = 0;
    while ((rate >> halvings) > 48000u) ++halvings;
    const size_t bytes = bits / 8, block = bytes * channels;
    // the data chunk's length is wrong in streamed and RF64 files: never believe more than the file holds
    const long here = std::ftell(f);
    size_t left = 0;
    if (here >= 0 && std::fseek(f, 0, SEEK_END) == 0) { const long end = std::ftell(f); if (end > here) left = (size_t)(end - here); }
    if (dataLen == 0 || dataLen > left) dataLen = (uint32_t)left;
    const size_t total = dataLen / block;
    size_t first = (size_t)((double)std::clamp(cutIn, 0.0f, 1.0f) * (double)total);
    const size_t least = std::min(total, (size_t)rate / 4);
    if (first > total - least) first = total - least;
    const size_t frames = std::min(total - first, (size_t)(std::clamp(seconds, 0.1f, kMaxSeconds) * (float)rate));
    if (std::fseek(f, here + (long)(first * block), SEEK_SET) != 0) { std::fclose(f); return false; }
    const bool stereo = channels >= 2;
    a.x.clear();
    a.x.reserve(frames);
    std::vector<uint8_t> buf(block * 4096);
    size_t done = 0;
    auto sampleAt = [&](const uint8_t* p) {
        float v;
        if (isFloat) { uint32_t u = u32(p); std::memcpy(&v, &u, 4); if (!(v == v) || v > 8.0f || v < -8.0f) v = 0.0f; }
        else if (bits == 8) v = (float)((int)p[0] - 128) / 128.0f;
        else if (bits == 16) v = (float)(int16_t)(p[0] | (p[1] << 8)) / 32768.0f;
        else if (bits == 24) v = (float)((int32_t)(((uint32_t)p[0] << 8) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 24)) >> 8) / 8388608.0f;
        else v = (float)(int32_t)u32(p) / 2147483648.0f;
        return v;
    };
    while (done < frames)
    {
        const size_t got = std::fread(buf.data(), block, std::min<size_t>(4096, frames - done), f);
        if (got == 0) break;
        const uint8_t* p = buf.data();
        for (size_t i = 0; i < got; ++i, p += block)
        {
            a.x.push_back(stereo ? 0.5f * (sampleAt(p) + sampleAt(p + bytes)) : sampleAt(p));
        }
        done += got;
    }
    std::fclose(f);
    for (int k = 0; k < halvings; ++k)
    {
        const size_t n = a.x.size() / 2;
        for (size_t i = 0; i < n; ++i) a.x[i] = 0.5f * (a.x[2 * i] + a.x[2 * i + 1]);
        a.x.resize(n);
    }
    if (a.x.size() < 256) return false;
    float pk = 0.0f;
    for (float x : a.x) pk = std::max(pk, std::fabs(x));
    if (pk < 1e-5f) return false;                                // silence
    a.rate = (float)(rate >> halvings);
    a.path = path;
    a.name = stem(path);
    a.fileSeconds = (double)total / (double)rate;
    return true;
}

}  // namespace sp
