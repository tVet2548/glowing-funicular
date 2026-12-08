#pragma once
// Level check of captured audio: tells "capture was silent" apart from "mux dropped the audio".
#include <cmath>
#include <cstdio>
#include <span>
#include <string>
#include <vector>
#include <algorithm>

// Where the sound is in time: loudness per bucket (5 s, or longer so that there are at most 24) and the time of the first sound above
// -40 dB / -20 dB, in 20 ms windows. When a slow device starts the music late the first loud time shows by how much, so the user can
// enter it as the audio offset. `pcm` is stereo at `rate`.
inline std::string soundMap(std::span<const float> pcm, int rate) {
    const size_t frames = pcm.size() / 2, win = static_cast<size_t>(rate / 50);
    if (frames < win) return "sound map: too short";
    const double total = static_cast<double>(frames) / rate;
    const double bucket = std::max(5.0, std::ceil(total / 24.0));
    std::vector<double> sum(static_cast<size_t>(total / bucket) + 1, 0.0);
    std::vector<size_t> cnt(sum.size(), 0);
    double first40 = -1, first20 = -1;
    for (size_t w = 0; w + win <= frames; w += win) {
        double e = 0;
        for (size_t i = w * 2; i < (w + win) * 2; ++i) { const double x = std::isfinite(pcm[i]) ? pcm[i] : 0.0; e += x * x; }
        const double db = 10 * std::log10(e / (win * 2) + 1e-12), t = static_cast<double>(w) / rate;
        if (first40 < 0 && db > -40) first40 = t;
        if (first20 < 0 && db > -20) first20 = t;
        const size_t b = static_cast<size_t>(t / bucket);
        sum[b] += e; cnt[b] += win * 2;
    }
    char head[160];
    std::snprintf(head, sizeof head, "sound map: first sound above -40 dB at %.1f s, above -20 dB at %.1f s; loudness (dB) per %.0f s:", first40, first20, bucket);
    std::string out = head;
    for (size_t b = 0; b < sum.size(); ++b) {
        if (!cnt[b]) continue;
        char c[32];
        std::snprintf(c, sizeof c, " %.0fs:%.0f", b * bucket, 10 * std::log10(sum[b] / cnt[b] + 1e-12));
        out += c;
    }
    return out;
}

inline std::string audioStats(std::span<const float> stereo) {
    if (stereo.empty()) return "EMPTY (0 samples)";
    double peak = 0, sum = 0; size_t quiet = 0, bad = 0;
    for (float x : stereo) {
        if (!std::isfinite(x)) { ++bad; continue; }
        double a = std::fabs(x);
        if (a > peak) peak = a;
        if (a < 1e-4) ++quiet;
        sum += double(x) * x;
    }
    double rms = std::sqrt(sum / stereo.size()), db = rms > 1e-9 ? 20 * std::log10(rms) : -120.0;
    const char* verdict = peak < 1e-4 ? "SILENT (capture produced only zeros)" : db < -60 ? "very quiet" : peak > 1.0 ? "clipping/over range" : "OK";
    char b[200];
    std::snprintf(b, sizeof b, "peak=%.4f rms=%.1f dB zero-ish=%.1f%% non-finite=%zu -> %s", peak, db, 100.0 * quiet / stereo.size(), bad, verdict);
    return b;
}
