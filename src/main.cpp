// Geode side of FFmpeg API: the entry point ($on_mod(Loaded)). It answers FetchVTableEvent (what Echo, Eclipse and other recorders use),
// mirrors other mods' log lines into the render log and shows the first-install toast.
//   session.cpp  render session: log, crash marker, settings snapshot, watchdog
//   vtable.cpp   the functions recorder mods call
//   recorder.cpp / audio_mixer.cpp  the encoding itself
// Nothing here may throw into a caller: every vtable entry catches and turns problems into an Err.
#include <Geode/Geode.hpp>
#include <Geode/ui/Notification.hpp>

#include <cstdarg>

extern "C" {
#include <libavutil/log.h>
#ifdef GEODE_IS_ANDROID
#include <libavcodec/jni.h> // av_jni_set_java_vm: MediaCodec encoders need the JavaVM
#endif
}
#ifdef GEODE_IS_ANDROID
#include <Geode/cocos/platform/android/jni/JniHelper.h>
#endif

#include "config.hpp"
#include "glue.hpp"
#include "vtable.hpp"

using namespace geode::prelude;
namespace fs = std::filesystem;
namespace cfg = ffmpeg::config;
using namespace glue;
using ffmpeg::events::impl::FetchVTableEvent;
using ffmpeg::events::impl::VTable;

// TODO: a "virtual ffmpeg.exe" for Windows mods was asked for and deliberately NOT built, see TODO.md for why before anyone tries.

namespace {
void avLog(void* ptr, int level, const char* format, va_list vl) {
    if (level > g_ffLevel.load()) return;
    va_list copy;
    va_copy(copy, vl);
    if (level <= AV_LOG_WARNING || !RL().active()) av_log_default_callback(ptr, level, format, copy);
    va_end(copy);
    if (!RL().active()) return;
    static thread_local int prefix = 1;
    char line[1024];
    av_log_format_line(ptr, level, format, vl, line, sizeof line, &prefix);
    std::string s = line;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    if (!s.empty()) RL().line("[ffmpeg] " + s);
}

// Which Geode log lines go into the render log (setting "mirror-logs").
bool mirrored(const std::string& id, bool warnOrError) {
    if (g_mirror == 2) return false;
    if (g_mirror == 1) return true;
    return id == "decks.echo" || id == "eclipse.eclipse-menu" || id == Mod::get()->getID() || warnOrError;
}
} // namespace

namespace {
// One friendly toast after a fresh install. The mod loads before the game has a scene, so this waits (a frame at a time, at most ~30 s) until
// there is one; the flag is saved only once the toast was shown.
void welcomeOnce(int framesLeft = 1800) {
    auto* m = Mod::get();
    if (m->getSavedValue<bool>("first-install-welcomed")) return;
    if (!cocos2d::CCDirector::get()->getRunningScene()) {
        if (framesLeft > 0) Loader::get()->queueInMainThread([framesLeft] { welcomeOnce(framesLeft - 1); });
        return;
    }
    m->setSavedValue("first-install-welcomed", true);
    Notification::create("FFmpeg API Extended is ready. Open its settings to tune rendering for this device.", NotificationIcon::Info, 6.f)->show();
}
} // namespace

$on_mod(Loaded) {
    Loader::get()->queueInMainThread([] { welcomeOnce(); }); // first attempt on a game frame: the scene director exists by then
    RL().setDir(saveDir() / "render-logs");
    reportInterruptedRender(); // before anything new is written
    applySettings();
    cfg::learnedRate() = Mod::get()->getSavedValue<int>("capture-rate");
    av_log_set_callback(&avLog);
    if (Mod::get()->getID() == kApiModId) log::info("FFmpeg API Extended {} is up: recorder mods find it as {}", Mod::get()->getVersion().toVString(), kApiModId);
    else log::warn("This build runs as '{}', but Echo, XdBot and Eclipse only look for '{}' and will say FFmpeg API is not installed. Set the id back in mod.json (scripts/set-mod-id.py dropin) and rebuild.", Mod::get()->getID(), kApiModId);
#ifdef GEODE_IS_ANDROID
    av_jni_set_java_vm(cocos2d::JniHelper::getJavaVM(), nullptr);
#endif

    // These events are THREAD-LOCAL (Geode port "false" = EventCenterThreadLocal). Echo asks for the vtable on the main thread when a render
    // starts, so register here, on the main thread. Register this from a worker thread and nobody will ever hear it: no error, no log, fuck all.
    // Only this vtable layout is served: a consumer with another VTABLE_VERSION expects different slots.
    FetchVTableEvent().listen([](VTable& vt, size_t version) -> bool { return provideVTable(vt, version); }).leak();

    // Mirror what other mods say to the Geode log into the render log while one is open (and what this mod says itself).
    log::LogEvent().listen([](log::BorrowedLog const& l) -> bool {
        if (!RL().active() || !l.m_mod) return false;
        const bool bad = l.m_severity.m_value == Severity::Warning || l.m_severity.m_value == Severity::Error;
        auto const& id = l.m_mod->getID();
        if (!mirrored(std::string(id), bad)) return false;
        const char* sev = "INFO";
        switch (l.m_severity.m_value) {
            case Severity::Debug: sev = "DEBUG"; break;
            case Severity::Warning: sev = "WARN"; break;
            case Severity::Error: sev = "ERROR"; break;
            case Severity::Trace: sev = "TRACE"; break;
            default: break;
        }
        // NEVER log through geode::log from in here: it fires this very listener again, infinite recursion, stack overflow, dead game.
        RL().line(fmt::format("[{} {}] {}", id, sev, l.m_content));
        return false;
    }).leak();
}

