// Render session of the mod: the render log, the "a render is in progress" marker, the settings snapshot and the watchdog that
// notices a recorder which never hands over audio. Used by vtable.cpp (what recorder mods call) and main.cpp.
// Split out of the former main.cpp; behaviour is unchanged.
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <thread>

extern "C" {
#include <libavutil/log.h>
}
#ifdef GEODE_IS_ANDROID
#include <sys/system_properties.h>
#endif

#include "config.hpp"
#include "device_info.hpp"
#include "glue.hpp"
#include "mp4_describe.hpp"
#include "settings_defs.hpp"
#include "sysinfo.hpp"

#ifndef FFMPEG_WATCHDOG_SECONDS
#define FFMPEG_WATCHDOG_SECONDS 45
#endif

using namespace geode::prelude;
namespace fs = std::filesystem;
namespace cfg = ffmpeg::config;

namespace glue {
RenderLog& RL() { return RenderLog::get(); }
int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ---- render session state: the log and "was audio handed over" belong to the session; per-recorder numbers live in Handle ------
std::atomic<uint64_t> g_session{0};
std::atomic<bool> g_mixSeen{false};
std::atomic<int> g_ffLevel{AV_LOG_INFO};
std::atomic<int> g_mirror{0}; // 0 recorder mods + warnings, 1 all mods, 2 off

// One toast on the game's main thread (Notification must not be created anywhere else). Used so that a lost sound is never silent.
void notify(std::string text, NotificationIcon icon, float seconds) {
    Loader::get()->queueInMainThread([text = std::move(text), icon, seconds] { Notification::create(text, icon, seconds)->show(); });
}
std::string shortened(const std::string& s, size_t n) { return s.size() <= n ? s : s.substr(0, n) + "..."; }

// ---- "a render is in progress" marker: if it is still there at the next start, the game died during that render ----------
fs::path markerPath() { return saveDir() / "render-logs" / ".render-in-progress"; }
void setMarker() {
    std::error_code ec;
    fs::create_directories(markerPath().parent_path(), ec);
    std::ofstream(markerPath(), std::ios::trunc) << RL().file().string() << "\n";
}
bool renderInProgress() { std::error_code ec; return fs::exists(markerPath(), ec); }
void clearMarker() { std::error_code ec; fs::remove(markerPath(), ec); }
void reportInterruptedRender() {
    std::ifstream f(markerPath());
    std::string last;
    if (!f || !std::getline(f, last)) return;
    log::warn("The previous render did not finish normally (the game crashed or was killed). Its log: {}", last);
    std::ofstream(last, std::ios::app) << "\n===== NOTE: this render did NOT finish normally: the game crashed or was killed while it ran (or while its audio was mixed). The last lines above are the last thing it did. =====\n";
    clearMarker();
}

// Same data `getprop` prints, read from the property area (no child process).
std::string getprop(const char* key) {
#ifdef GEODE_IS_ANDROID
    char v[PROP_VALUE_MAX] = {};
    return __system_property_get(key, v) > 0 ? std::string(v) : std::string();
#else
    (void)key;
    return {};
#endif
}

std::string settingText(const settings::Def& d) {
    auto* m = Mod::get();
    if (d.kind == 'b') return m->getSettingValue<bool>(d.key) ? "on" : "off";
    if (d.kind == 'i') return std::to_string(m->getSettingValue<int64_t>(d.key));
    return m->getSettingValue<std::string>(d.key);
}

std::string settingsDump() {
    std::string out;
    for (auto& d : settings::kDefs) out += fmt::format("  {} = {}{}\n", d.key, settingText(d), d.danger ? "   (advanced)" : "");
    return out;
}

std::string headerBlock() {
    const auto dev = sysinfo::device();
    std::string mods;
    for (auto* m : Loader::get()->getAllMods()) mods += fmt::format("  {} {}{}\n", m->getID(), m->getVersion().toVString(), m->isLoaded() ? "" : " (not loaded)");
    return deviceInfo(getprop) + fmt::format("cpu cores                          = {}\nmemory total / free                = {} MB / {} MB\n", dev.cores, dev.ramTotalMb, dev.ramAvailMb) +
           fmt::format("\n-- software --\nGeode loader      = {}\nGeometry Dash     = {}\nFFmpeg API        = {} ({})\nprocess           = {}-bit\n",
                       Loader::get()->getVersion().toVString(), Loader::get()->getGameVersion(), Mod::get()->getVersion().toVString(), Mod::get()->getID(), sizeof(void*) * 8) +
           "\n-- settings of this mod --\n" + settingsDump() + "\n-- mods loaded --\n" + mods;
}

cfg::Values readSettings() {
    auto* m = Mod::get();
    return cfg::fromSettings([m](const char* k) { return m->getSettingValue<bool>(k); }, [m](const char* k) { return m->getSettingValue<int64_t>(k); },
                                [m](const char* k) { return m->getSettingValue<std::string>(k); });
}

void applySettings() {
    const auto v = readSettings();
    cfg::set(v);
    RL().setKeep(static_cast<size_t>(std::max<int64_t>(1, Mod::get()->getSettingValue<int64_t>("log-keep"))));
    g_ffLevel = v.verboseFfmpeg ? AV_LOG_VERBOSE : AV_LOG_INFO;
    g_mirror = cfg::indexOf(Mod::get()->getSettingValue<std::string>("mirror-logs"), {"Recorder", "All", "Off"});
    av_log_set_level(g_ffLevel);
}

void beginSession() {
    applySettings();
    ++g_session;
    g_mixSeen = false;
    if (!Mod::get()->getSettingValue<bool>("render-log")) { RL().end(); return; }
    RL().begin(headerBlock());
    setMarker();
    log::info("Render log: {}", RL().file().string());
}

std::string fileLine(const fs::path& p) {
    std::error_code ec;
    auto n = fs::file_size(p, ec);
    return p.string() + (ec ? " (missing)" : fmt::format(" ({} bytes)", n));
}

// How every step of the log shows a video: its path and size, then its tracks.
std::string fileReport(const fs::path& p) { return fileLine(p) + "\n" + mp4::describe(p); }

// Files recorders leave next to the video / output (.part, .unmuxed, .audio.wav ...): "audio kept aside" vs "never produced".
std::string siblings(std::initializer_list<fs::path> paths) {
    std::vector<std::string> stems;
    for (auto& p : paths) stems.push_back(p.stem().string());
    std::string r;
    std::error_code ec;
    int n = 0;
    for (auto& e : fs::directory_iterator(paths.begin()->parent_path(), ec)) {
        auto name = e.path().filename().string();
        for (auto& st : stems)
            if (name.rfind(st, 0) == 0) { if (n++ < 20) r += "  " + fileLine(e.path()) + "\n"; break; }
    }
    return r.empty() ? "  (nothing next to the output)\n" : r;
}

// A recorder that stopped but never asked for a mix usually failed to capture audio on its side (or is video-only on purpose).
void watchdogFire(uint64_t session, const fs::path& out) {
    if (g_session.load() != session || g_mixSeen.load()) return;
    RL().line(fmt::format("WATCHDOG: {} s after stopRecorder, mixVideoRaw/mixVideoAudio has NOT been called.\n"
                              "-> the recorder has not handed any audio to FFmpeg API (its own audio capture most likely failed; see its lines above) - or this render is video-only.\n"
                              "output now: {}files next to the output:\n{}(if a mix call shows up later, the log continues below)",
                              FFMPEG_WATCHDOG_SECONDS, fileReport(out), siblings({out})));
    clearMarker(); // nothing more is going to happen: the render itself ended cleanly
}

// ONE watchdog thread for the whole process (it used to be a detached thread per stopRecorder). Its state is immortal on purpose: it
// wakes while the process is already tearing down, and ThreadSanitizer caught it reading a destroyed std::filesystem::path.
// Do NOT tidy these into normal statics, that is how you get a crash on exit.
struct WatchState {
    std::mutex m;
    std::condition_variable cv;
    std::chrono::steady_clock::time_point due;
    uint64_t session = 0;
    fs::path out;
    bool armed = false, started = false;
};
WatchState& WS() { static WatchState& w = *new WatchState; return w; }

void watchdogLoop() {
    auto& w = WS();
    std::unique_lock lk(w.m);
    for (;;) {
        if (!w.armed) { w.cv.wait(lk); continue; }
        w.cv.wait_until(lk, w.due);
        if (!w.armed || std::chrono::steady_clock::now() < w.due) continue; // re-armed meanwhile, or a spurious wake-up
        w.armed = false;
        const auto session = w.session;
        const auto out = w.out;
        lk.unlock();
        watchdogFire(session, out);
        lk.lock();
    }
}

void watchdog(uint64_t session, fs::path out) { // arms it again each time: a newer stop replaces the older one (that one would be a no-op anyway)
    auto& w = WS();
    {
        std::lock_guard g(w.m);
        w.session = session;
        w.out = std::move(out);
        w.due = std::chrono::steady_clock::now() + std::chrono::seconds(FFMPEG_WATCHDOG_SECONDS);
        w.armed = true;
        if (!w.started) { w.started = true; std::thread(watchdogLoop).detach(); }
    }
    w.cv.notify_one();
}
} // namespace glue
