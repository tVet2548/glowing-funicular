#include "benchmark.hpp"

#include <chrono>
#include <cstdio>
#include <cstdint>
#include <vector>

#include "config.hpp"
#include "recorder.hpp"
#include "sysinfo.hpp"

namespace bench {
namespace {
// Moving gradient + moving blocks + a little noise: not free for the encoder (like a level), not pure noise (which no level is).
void fill(std::vector<uint8_t>& px, int w, int h, int n) {
    uint32_t rng = 0x9E3779B9u ^ static_cast<uint32_t>(n) * 2654435761u;
    for (int y = 0; y < h; ++y) {
        uint8_t* row = px.data() + static_cast<size_t>(y) * w * 4;
        for (int x = 0; x < w; ++x) {
            rng = rng * 1664525u + 1013904223u;
            const bool box = ((x + n * 9) / 96 + (y + n * 5) / 96) % 3 == 0;
            row[x * 4 + 0] = static_cast<uint8_t>((x + n * 4) * 255 / w + (rng >> 29));
            row[x * 4 + 1] = static_cast<uint8_t>(box ? 220 : (y * 255 / h) + (rng >> 30));
            row[x * 4 + 2] = static_cast<uint8_t>(box ? 40 + n % 90 : 128 + (rng >> 29));
            row[x * 4 + 3] = 255;
        }
    }
}
} // namespace

Result run(const Params& p) {
    namespace cfg = ffmpeg::config;
    Result res;
    const size_t frameBytes = static_cast<size_t>(p.width) * p.height * 4;
    res.setup = cfg::resolve(cfg::get(), sysinfo::device(), frameBytes).why;
    ffmpeg::RenderSettings s;
    s.m_codec = "libx264"; s.m_width = p.width; s.m_height = p.height; s.m_fps = p.fps; s.m_bitrate = 8000000;
    s.m_outputFile = p.file; s.m_pixelFormat = ffmpeg::PixelFormat::RGB0; s.m_doVerticalFlip = true;
    ffmpeg::Recorder rec;
    if (auto r = rec.init(s); r.isErr()) { res.error = r.unwrapErr(); return res; }
    std::vector<uint8_t> px(frameBytes);
    double spent = 0; // only the time inside the Recorder counts: making the test picture is the benchmark's own cost
    for (int i = 0; i < p.frames; ++i) {
        fill(px, p.width, p.height, i);
        const auto t0 = std::chrono::steady_clock::now();
        auto w = rec.writeFrame(px);
        spent += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (w.isErr()) { res.error = w.unwrapErr(); rec.stop(); return res; }
    }
    const auto t0 = std::chrono::steady_clock::now();
    rec.stop(); // the queue is drained here: until then some frames were only waiting
    spent += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    res.ok = true; res.frames = p.frames; res.seconds = spent; res.fps = spent > 0 ? p.frames / spent : 0;
    return res;
}

std::string easterEgg(double fps) {
    return fps >= 300 ? " Fast enough to make Open Window sweat." : "";
}

std::string summary(const Result& r, int targetFps) {
    if (!r.ok) return "benchmark failed: " + r.error;
    char head[160];
    std::snprintf(head, sizeof head, "benchmark: %.0f frames/s (%d frames in %.1f s). ", r.fps, r.frames, r.seconds);
    std::string t = head;
    if (r.fps >= 2.0 * targetFps) t += "The encoder will not hold a " + std::to_string(targetFps) + " fps render back.";
    else if (r.fps >= targetFps) t += "Enough for " + std::to_string(targetFps) + " fps, with little to spare.";
    else {
        char slow[120];
        std::snprintf(slow, sizeof slow, "Below %d fps: a render takes at least %.1fx the length of the level. Try Low-end phone or a faster x264 preset.", targetFps, targetFps / (r.fps > 0 ? r.fps : 1));
        t += slow;
    }
    t += easterEgg(r.fps);
    return t + " (" + r.setup + ")";
}
} // namespace bench
