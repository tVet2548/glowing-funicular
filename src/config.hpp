#pragma once
// Settings as the library sees them. main.cpp fills `Values` from the mod settings; recorder/mixer read a snapshot per
// render. "auto" (0 / empty) means "decide from the device profile", see resolve(). Pure std, so it is unit-tested on a PC.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <mutex>
#include <string>
#include <string_view>

namespace ffmpeg::config {
enum Profile { kAuto = 0, kLow = 1, kBalanced = 2, kHigh = 3 };

struct Values {
    // audio
    int audioBitrateKbps = 128;
    bool syncFit = true;    // audio is fitted to the video length; false = audio speed is never changed
    int audioOffsetMs = 0;  // >0 delays the audio, <0 plays it earlier (+-30 s: a slow device can start the music that late)
    bool faststart = false; // moov atom in front of the data in the final mp4 (Discord/web previews). OFF: it rewrites the whole file, see fastStartSkipReason
    bool audioTrim = true;  // audio longer than the video is cut where the video ends
    int maxStretchPct = 10; // audio files are only fitted when within this % of the video length
    // performance
    int profile = kAuto;
    int async = 0;          // 0 auto, 1 on, 2 off
    int queueFrames = 0;    // 0 auto
    int queueMemMb = 0;     // 0 auto
    int scalerThreads = 0;  // 0 auto
    int scalerQuality = 0;  // 0 auto, 1 fast, 2 normal, 3 best
    std::string x264Preset = "auto";
    int matrix = 0;         // 0 auto (BT.709 for HD), 1 BT.601, 2 BT.709
    bool fallback = true;   // retry with libx264 / mpeg4 when the chosen encoder cannot start
    bool lowMemoryGuard = true;
    // logging
    bool verboseFfmpeg = false;
};

struct Device { int cores = 4; long long ramTotalMb = -1, ramAvailMb = -1; }; // -1 = unknown

struct Resolved {
    Profile profile = kBalanced;
    bool async = true;
    int queueFrames = 4;
    int scalerThreads = 2;
    int scalerQuality = 2;
    std::string preset = "veryfast";
    std::string why; // one line for the render log
};

inline Values& stored() { static Values& v = *new Values; return v; } // immortal: read by detached threads
inline std::mutex& storedMx() { static std::mutex& m = *new std::mutex; return m; }
// ---- audio / video length agreement ----------------------------------------------------------------------------------------
// The library never receives timestamps, only two lengths. Speeding the audio up or down to make them agree only fixes the two ends:
// when the real difference is not uniform (a heavy level that lags in bursts, frames skipped by the caller) the middle is
// wrong AND the pitch changes. So the audio may absorb at most FFMPEG_FIT_MAX_MS in total, which bounds the error this library can
// ever introduce, anywhere in the file, to that value. A larger difference is reported, never smeared.
#ifndef FFMPEG_FIT_MAX_MS
#define FFMPEG_FIT_MAX_MS 120
#endif
inline double maxFitSeconds(const Values& v, double videoSec) {
    return std::min(FFMPEG_FIT_MAX_MS / 1000.0, std::max(0.0, videoSec * v.maxStretchPct / 100.0));
}

struct RatePick { int rate; const char* how; int learn; }; // learn > 0: a clean match, remember this standard rate
// mixVideoRaw has no sample-rate parameter: the capture rate is guessed from the buffer length and the video length.
// Capture rates are standard ones, so a guess far from every standard rate means "the lengths disagree", not "odd rate".
inline RatePick pickCaptureRate(double derived, double videoSec, double maxFitSec, int prior) {
    static constexpr int kStd[] = {22050, 24000, 32000, 44100, 48000, 88200, 96000};
    int best = 44100;
    double bd = 1e9, sd = 1e9;
    for (int c : kStd) {
        const double d = std::fabs(std::log(derived / c));
        if (d < bd) { sd = bd; best = c; bd = d; }
        else if (d < sd) sd = d;
    }
    const double devSec = std::fabs(derived / best - 1.0) * videoSec; // what stretching to this standard rate would have to absorb
    const int legacy = static_cast<int>(std::lround(derived));
    if (devSec <= maxFitSec) return {legacy, "lengths agree: audio fitted to the video", (devSec <= 0.04 && videoSec >= 10.0) ? best : 0};
    if (prior > 0) return {prior, "lengths differ: using the capture rate seen earlier", 0};
    if (bd <= 0.3 && sd - bd >= 0.03) return {best, "lengths differ: using the nearest standard rate", 0};
    return {legacy, "lengths differ and the rate is ambiguous: derived from the length", 0};
}

// +faststart reads and rewrites the whole finished file. On a tablet with 350 MB of free RAM (Samsung SM-X210, 190 MB render) that second pass
// got the game killed or stuck AFTER the sound was mixed, so the caller never heard "done" and kept the silent video. It therefore runs
// only as an optional step on a copy, and only when it is cheap. nullptr = go ahead, otherwise why not.
#ifndef FFMPEG_FASTSTART_MAX_MB
#define FFMPEG_FASTSTART_MAX_MB 64
#endif
inline const char* fastStartSkipReason(unsigned long long fileBytes, long long ramAvailMb, unsigned long long diskAvailBytes) {
    if (fileBytes > (static_cast<unsigned long long>(FFMPEG_FASTSTART_MAX_MB) << 20)) return "the file is large";
    if (ramAvailMb >= 0 && ramAvailMb < 1024) return "free RAM is low";
    if (diskAvailBytes < fileBytes + (32ull << 20)) return "not enough free disk space for a copy";
    return nullptr;
}

struct SyncReport { double videoSec = 0, audioSec = 0; bool mismatch = false; };
inline SyncReport& lastSyncRef() { static SyncReport& r = *new SyncReport; return r; }
inline void setLastSync(const SyncReport& r) { std::lock_guard g(storedMx()); lastSyncRef() = r; }
inline SyncReport lastSync() { std::lock_guard g(storedMx()); return lastSyncRef(); }
inline std::atomic<int>& learnedRate() { static std::atomic<int>& a = *new std::atomic<int>(0); return a; } // capture rate seen in a clean render

inline Values get() { std::lock_guard g(storedMx()); return stored(); }
inline void set(const Values& v) { std::lock_guard g(storedMx()); stored() = v; }

// Profile of a device: low-end phones get a small queue, few threads and the fastest x264 preset.
inline Profile detectProfile(const Device& d) {
    if (d.cores <= 4 || (d.ramTotalMb > 0 && d.ramTotalMb < 3600)) return kLow;
    if (d.cores >= 8 && d.ramTotalMb >= 7500) return kHigh;
    return kBalanced;
}

// Turns the settings + device + frame size into concrete numbers. The queue is bounded by memory, not only by a count:
// 4 frames of 4K RGBA are already 130 MB, which kills a phone.
inline Resolved resolve(const Values& v, const Device& d, size_t frameBytes) {
    Resolved r;
    r.profile = v.profile != kAuto ? static_cast<Profile>(v.profile) : detectProfile(d);
    const int cores = std::max(1, d.cores);
    int frames = 4, capMb = 96, threads = std::min(cores, 4), quality = 2;
    std::string preset = "veryfast";
    switch (r.profile) {
        case kLow:  frames = 2; capMb = 32;  threads = std::min(cores, 2); quality = 1; preset = "ultrafast"; break;
        case kHigh: frames = 6; capMb = 256; threads = std::min(cores, 6); quality = 3; preset = "faster"; break;
        default: break;
    }
    if (v.queueFrames > 0) frames = v.queueFrames;
    if (v.queueMemMb > 0) capMb = v.queueMemMb;
    if (v.scalerThreads > 0) threads = v.scalerThreads;
    if (v.scalerQuality > 0) quality = v.scalerQuality;
    if (v.x264Preset != "auto" && !v.x264Preset.empty()) preset = v.x264Preset;

    const size_t mb = std::max<size_t>(1, frameBytes >> 20);
    const int byMem = static_cast<int>(std::max<size_t>(1, static_cast<size_t>(capMb) / mb));
    std::string note;
    if (byMem < frames) { note = " (cut from " + std::to_string(frames) + " by the " + std::to_string(capMb) + " MB queue cap)"; frames = byMem; }
    r.async = v.async != 2;
    if (v.lowMemoryGuard && d.ramAvailMb >= 0) {
        if (d.ramAvailMb < 400) { r.async = false; note += " [async off: only " + std::to_string(d.ramAvailMb) + " MB free]"; }
        else if (d.ramAvailMb < 900 && frames > 1) { frames = 1; note += " [queue 1: only " + std::to_string(d.ramAvailMb) + " MB free]"; }
    }
    r.queueFrames = std::clamp(frames, 1, 16);
    r.scalerThreads = std::clamp(threads, 1, 16);
    r.scalerQuality = std::clamp(quality, 1, 3);
    r.preset = preset;
    static const char* names[] = {"auto", "low-end", "balanced", "high-end"};
    r.why = std::string("profile=") + names[r.profile] + (v.profile == kAuto ? " (detected)" : "") + " async=" + (r.async ? "on" : "off") +
            " queue=" + std::to_string(r.queueFrames) + " frame(s)" + note + " scaler-threads=" + std::to_string(r.scalerThreads) + " preset=" + r.preset;
    return r;
}

// The dropdown texts of mod.json -> values. Anything unknown means "auto/default", so an old saved value can never break a render.
inline int indexOf(std::string_view v, std::initializer_list<const char*> names) {
    int i = 0;
    for (const char* n : names) { if (v.rfind(n, 0) == 0) return i; ++i; } // prefix match: "Auto (BT.709 for HD)" -> "Auto"
    return 0;
}

// `b(key)`, `i(key)`, `s(key)` read a bool / integer / string setting.
template <class B, class I, class S>
Values fromSettings(B b, I i, S s) {
    Values v;
    v.profile = indexOf(s("profile"), {"Auto", "Low-end", "Balanced", "High-end"});
    v.async = indexOf(s("async-encode"), {"Auto", "On", "Off"});
    v.queueFrames = std::clamp<int>(static_cast<int>(i("queue-frames")), 0, 16);
    v.queueMemMb = std::clamp<int>(static_cast<int>(i("queue-memory-mb")), 0, 1024);
    v.scalerThreads = std::clamp<int>(static_cast<int>(i("scaler-threads")), 0, 16);
    v.scalerQuality = indexOf(s("scaler-quality"), {"Auto", "Fast", "Normal", "Best"});
    v.x264Preset = std::string(s("x264-preset"));
    if (v.x264Preset == "Auto" || v.x264Preset.empty()) v.x264Preset = "auto";
    v.matrix = indexOf(s("color-matrix"), {"Auto", "BT.601", "BT.709"});
    v.fallback = b("encoder-fallback");
    v.lowMemoryGuard = b("low-memory-guard");
    v.audioBitrateKbps = std::clamp<int>(static_cast<int>(i("audio-bitrate")), 32, 512);
    v.syncFit = indexOf(s("audio-sync"), {"Fit", "Never"}) == 0;
    v.audioOffsetMs = std::clamp<int>(static_cast<int>(i("audio-offset-ms")), -30000, 30000);
    v.audioTrim = b("audio-trim");
    v.faststart = b("fast-start");
    v.maxStretchPct = std::clamp<int>(static_cast<int>(i("audio-max-stretch")), 0, 100);
    v.verboseFfmpeg = b("verbose-ffmpeg-log");
    return v;
}
} // namespace ffmpeg::config
