// What recorder mods (Echo, XdBot, Eclipse) call through the vtable: one entry per Recorder / AudioMixer function, each wrapped so that
// nothing throws into the caller, plus the checks that make a lost sound visible (mux verdict, sync report, toasts).
// Split out of the former main.cpp; behaviour is unchanged.
#include <chrono>
#include <fstream>
#include <span>
#include <thread>

#include "audio_mixer.hpp"
#include "audio_stats.hpp"
#include "config.hpp"
#include "ffmpeg_util.hpp"
#include "glue.hpp"
#include "mp4_describe.hpp"
#include "recorder.hpp"
#include "sysinfo.hpp"
#include "vtable.hpp"

using namespace geode::prelude;
namespace fs = std::filesystem;
namespace cfg = ffmpeg::config;
using namespace glue;
using ffmpeg::events::impl::VTable;
using ffmpeg::events::impl::VTABLE_VERSION;
using ffmpeg::utils::guarded;

namespace {

std::string audioLine(const std::string& text) { // the audio track line of describe(), or ""
    auto p = text.find(": audio ");
    if (p == std::string::npos) return {};
    auto s = text.rfind('\n', p), e = text.find('\n', p);
    s = s == std::string::npos ? 0 : s + 1;
    return text.substr(s, e - s);
}

// The audio/video length check of the mixer (SYNC REPORT in the log) must never be silent either: say it on screen.
void warnSyncMismatch() {
    const auto sy = cfg::lastSync();
    if (!sy.mismatch) return;
    notify(fmt::format("FFmpeg API: sound and picture differ by {:.1f} s (video {:.1f} s, audio {:.1f} s). The sound was not stretched, so it may be out of step. See the render log.",
                       std::abs(sy.audioSec - sy.videoSec), sy.videoSec, sy.audioSec), NotificationIcon::Warning, 10.f);
}

// The capture rate seen in a clean render is kept between sessions: it settles later renders whose lengths disagree (see config.hpp).
void rememberCaptureRate() {
    const int r = cfg::learnedRate();
    if (r > 0 && r != Mod::get()->getSavedValue<int>("capture-rate")) Mod::get()->setSavedValue<int>("capture-rate", r);
}

// Common tail of both mix calls: re-read the output and say plainly whether it has working audio.
#ifndef FFMPEG_FINALCHECK_SECONDS
#define FFMPEG_FINALCHECK_SECONDS 15
#endif
// Recorder mods move the mixed file over the video AFTER mixVideoRaw/mixVideoAudio returns (Echo: video.mp4 + video.part.mp4), so what the
// player finally gets cannot be seen from inside the call. Look again a little later, write where the sound ended up at the end of the
// render log, and say so on screen when the file the user will open has no sound. Read-only: it never touches the files.
void scheduleFinalCheck(fs::path video, fs::path out, fs::path logFile) {
    std::thread([video = std::move(video), out = std::move(out), logFile = std::move(logFile)] {
        std::this_thread::sleep_for(std::chrono::seconds(FFMPEG_FINALCHECK_SECONDS));
        try {
            std::error_code ec;
            auto hasAudio = [&](const fs::path& p) { return fs::exists(p, ec) && !audioLine(mp4::describe(p)).empty(); };
            const bool vExists = fs::exists(video, ec), oExists = out != video && fs::exists(out, ec);
            const auto vName = video.filename().string(), oName = out.filename().string();
            std::string verdict;
            bool bad = false;
            if (hasAudio(video)) verdict = "OK: " + vName + " has the audio track";
            else if (oExists && hasAudio(out)) {
                bad = vExists;
                verdict = vExists ? "PROBLEM: the sound is in " + oName + ", but " + vName + " has NO audio track: the recorder mod did not move the mixed file over the video. Play or rename " + oName
                                  : "NOTE: the sound is in " + oName + " (" + vName + " is gone: the recorder mod left the mixed file under that name)";
            } else if (!vExists && !oExists) verdict = "NOTE: neither " + vName + " nor " + oName + " exists any more (the recorder mod moved or deleted them)";
            else { bad = true; verdict = "PROBLEM: " + (vExists ? vName : oName) + " has no audio track"; }
            std::ofstream(logFile, std::ios::app) << "[after " << FFMPEG_FINALCHECK_SECONDS << " s] FINAL CHECK: " << verdict << "\n" << siblings({video, out});
            if (bad) notify("FFmpeg API: " + verdict, NotificationIcon::Warning, 12.f);
        } catch (...) {}
    }).detach();
}

Result<> finishMix(Result<> mixed, const char* what, const fs::path& video, const fs::path& out, int64_t startMs, bool inputSilent) {
    const auto took = nowMs() - startMs;
    clearMarker(); // mixing was the last step; whatever happened, the game survived it
    if (mixed.isErr()) {
        RL().line(fmt::format("{} FAILED after {} ms: {}\noutput: {}\n===== END: MUX FAILED (the video stays without sound) =====", what, took, mixed.unwrapErr(), fileLine(out)));
        notify(fmt::format("FFmpeg API: the sound could not be added ({}). The video was saved without sound.", shortened(mixed.unwrapErr())), NotificationIcon::Error, 9.f);
        return mixed;
    }
    const auto after = fileReport(out);
    RL().line(fmt::format("{} ok in {} ms\noutput: {}files next to the video/output:\n{}", what, took, after, siblings({video, out})));
    const auto a = audioLine(after);
    std::string verdict;
    if (a.empty()) verdict = "PROBLEM: the output has NO audio track";
    else if (a.find("samples=0") != std::string::npos) verdict = "PROBLEM: the audio track has 0 samples";
    else if (a.find("AudioSpecificConfig=MISSING") != std::string::npos) verdict = "PROBLEM: audio track without AudioSpecificConfig (Android players refuse it)";
    else if (inputSilent) verdict = "NOTE: muxing worked but the captured audio was silent (capture problem on the recorder's side, not the mux)";
    else verdict = "OK: the output has a working audio track";
    if (verdict.rfind("PROBLEM", 0) == 0) notify("FFmpeg API: the video has no working sound track. Details are in the render log.", NotificationIcon::Warning, 8.f);
    const auto logFile = RL().file();
    RL().line("===== END: " + verdict + " =====");
    warnSyncMismatch();
    if (verdict.rfind("PROBLEM", 0) != 0) scheduleFinalCheck(video, out, logFile);
    return Ok();
}

// ---- the vtable ---------------------------------------------------------------------------------------------------------
// Numbers of ONE recorder: with globals, a second recorder (or a probe) mixed its counts into the render that was running.
struct Stats {
    std::atomic<uint64_t> frames{0}, bytes{0}, writeErrors{0};
    std::atomic<int64_t> lastProgressMs{0};
    void reset() { frames = 0; bytes = 0; writeErrors = 0; lastProgressMs = nowMs(); }
};
struct Handle { ffmpeg::Recorder rec; bool ready = false; fs::path out; Stats st; }; // Recorder::stop() needs an init() first; this makes misuse safe

void* vCreate() {
    try { RL().line("createRecorder()"); return new Handle; } catch (...) { return nullptr; }
}

void vStop(void* p) {
    auto* h = static_cast<Handle*>(p);
    if (!h) return;
    try {
        RL().line(fmt::format("stopRecorder: {} frames written, {} write errors", h->st.frames.load(), h->st.writeErrors.load()));
        const auto t0 = nowMs();
        if (h->ready) h->rec.stop();
        h->ready = false;
        RL().line(fmt::format("stopRecorder took {} ms\nvideo file: {}", nowMs() - t0, fileReport(h->out)));
        watchdog(g_session.load(), h->out);
    } catch (const std::exception& e) { RL().line(std::string("stopRecorder: unexpected error: ") + e.what()); }
}

void vDelete(void* p) {
    auto* h = static_cast<Handle*>(p);
    try {
        if (h && h->ready) h->rec.stop(); // never leave the file open
        delete h;
        RL().line("deleteRecorder");
    } catch (...) {}
}

Result<> vInit(void* p, const ffmpeg::RenderSettings& s) {
  return guarded("starting the recorder", [&]() -> Result<> {
    auto* h = static_cast<Handle*>(p);
    if (!h) return Err("Invalid recorder.");
    if (h->ready) { h->rec.stop(); h->ready = false; } // init twice: finish the first file
    h->out = s.m_outputFile;
    beginSession();
    h->st.reset(); // a render starts here: probe recorders that are created and dropped never leave a log
    std::error_code ec;
    const auto space = fs::space(s.m_outputFile.parent_path(), ec);
    RL().line(fmt::format("initRecorder: codec='{}' {}x{} @{}fps bitrate={} hwaccel={} pixfmt={} vflip={} colorspace='{}'\noutput={} (free space in its folder: {} MB)",
        s.m_codec, s.m_width, s.m_height, s.m_fps, s.m_bitrate, static_cast<int>(s.m_hardwareAccelerationType), static_cast<int>(s.m_pixelFormat),
        s.m_doVerticalFlip, s.m_colorspaceFilters, s.m_outputFile.string(), ec ? -1 : static_cast<long long>(space.available >> 20)));
    auto r = h->rec.init(s);
    h->ready = r.isOk();
    RL().line(r.isErr() ? fmt::format("initRecorder FAILED: {}", r.unwrapErr()) : std::string("initRecorder ok"));
    if (r.isErr()) clearMarker(); // nothing is running
    return r;
  });
}

Result<> vWrite(void* p, std::span<uint8_t const> data) {
  return guarded("writing a frame", [&]() -> Result<> {
    auto* h = static_cast<Handle*>(p);
    if (!h || !h->ready) return Err("Recorder is not initialized.");
    auto r = h->rec.writeFrame(data);
    const auto n = ++h->st.frames;
    h->st.bytes += data.size();
    if (r.isErr() && ++h->st.writeErrors <= 5) RL().line(fmt::format("writeFrame #{} FAILED: {}", n, r.unwrapErr()));
    auto now = nowMs(), last = h->st.lastProgressMs.load();
    if (n == 1) RL().line(fmt::format("first frame: {} bytes", data.size()));
    else if (now - last >= 5000 && h->st.lastProgressMs.compare_exchange_strong(last, now))
        RL().line(fmt::format("progress: {} frames, {} MB of raw frames, {} write errors | process {} MB, free RAM {} MB", n, h->st.bytes.load() >> 20, h->st.writeErrors.load(),
                              sysinfo::rssMb(), sysinfo::availMb()));
    return r;
  });
}

std::vector<std::string> vCodecs() {
    try {
        auto c = ffmpeg::Recorder::getAvailableCodecs();
        if (RL().active()) RL().line(fmt::format("getAvailableCodecs: {} encoders", c.size()));
        return c;
    } catch (...) { return {}; }
}

// Storage almost full before the sound goes in: say so now, a full disk in the middle of the mux would cost the sound.
void warnLowSpace(const fs::path& video, const fs::path& out) {
    const auto freeB = ffmpeg::utils::freeBytes(out);
    std::error_code ec;
    const auto videoB = fs::file_size(video, ec);
    if (!freeB || ec || *freeB >= videoB + (64ull << 20)) return;
    RL().line(fmt::format("WARNING: only {} MB are free where the output goes and the video is {} MB: the sound may not fit", *freeB >> 20, videoB >> 20));
    notify(fmt::format("Storage almost full ({} MB free): free some space or the sound may be lost.", *freeB >> 20), NotificationIcon::Warning, 8.f);
}

// Both mix calls start the same way. A mix without a render before it (XdBot muxing a file) still gets its own log.
void startMix() {
    g_mixSeen = true;
    cfg::setLastSync({});
    applySettings();
    if (!RL().active() && Mod::get()->getSettingValue<bool>("render-log")) beginSession();
    setMarker();
}

Result<> vMixRaw(const fs::path& video, std::span<float> raw, const fs::path& out) {
  return guarded("mixing audio", [&]() -> Result<> {
    startMix();
    warnLowSpace(video, out);
    const auto stats = audioStats(raw);
    RL().line(fmt::format("mixVideoRaw(video={}, out={})\nvideo before mux: {}raw audio: {} stereo frames = {:.2f}s @44100 / {:.2f}s @48000\n{}",
        video.string(), out.string(), fileReport(video), raw.size() / 2, raw.size() / 2 / 44100.0, raw.size() / 2 / 48000.0, stats));
    const auto t0 = nowMs();
    auto res = finishMix(ffmpeg::AudioMixer::mixVideoRaw(video, raw, out), "mixVideoRaw", video, out, t0, stats.find("SILENT") != std::string::npos);
    rememberCaptureRate();
    return res;
  });
}

Result<> vMixAudio(const fs::path& video, const fs::path& audio, const fs::path& out) {
  return guarded("mixing audio", [&]() -> Result<> {
    startMix();
    warnLowSpace(video, out);
    RL().line(fmt::format("mixVideoAudio(video={}, audio={}, out={})\nvideo before mux: {}audio file: {}", video.string(), audio.string(), out.string(), fileReport(video), fileLine(audio)));
    const auto t0 = nowMs();
    return finishMix(ffmpeg::AudioMixer::mixVideoAudio(video, audio, out), "mixVideoAudio", video, out, t0, false);
  });
}

} // namespace

bool provideVTable(VTable& vt, size_t version) {
    if (version != VTABLE_VERSION) return false; // a consumer with another layout expects different slots
    vt = {vCreate, vDelete, vInit, vStop, vWrite, vCodecs, vMixAudio, vMixRaw};
    return true;
}
