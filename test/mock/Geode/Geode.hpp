// Minimal mock of the Geode API surface used by src/ (PC tests only). Setting values: defaults from src/settings_defs.hpp,
// overridable with env vars MOCK_<KEY> (key upper-cased, '-' -> '_') or by setSettingValue (what the reset button calls).
#pragma once
#include <mutex>
#include <asp/fs/std.hpp>
#include <Geode/Result.hpp>
#include <Geode/loader/Event.hpp>
#include <Geode/platform/cplatform.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fmt/format.h>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>
#include "settings_defs.hpp"
#define $on_mod(type) static void GEODE_CONCAT(mock_mod_, __LINE__)(); \
    static const int GEODE_CONCAT(mock_mod_init_, __LINE__) = (GEODE_CONCAT(mock_mod_, __LINE__)(), 0); \
    static void GEODE_CONCAT(mock_mod_, __LINE__)()
namespace cocos2d { // the game always has a running scene in the mock
struct CCScene {};
struct CCDirector { static CCDirector* get() { static CCDirector d; return &d; } CCScene* getRunningScene() { static CCScene s; return &s; } };
}
namespace geode {
template <class S> using Function = std::function<S>; // Geode v5: move-only; std::function accepts the same lambdas
template <class T> struct Ref { T* p = nullptr; Ref() = default; Ref(T* x) : p(x) {} T* operator->() const { return p; } T* data() const { return p; } };
struct Severity { enum Level { Trace = -1, Debug = 0, Info = 1, Warning = 2, Error = 3 }; Level m_value = Info; };
struct VersionInfo { std::string v; std::string toVString(bool = true) const { return v; } };
inline std::map<std::string, std::string>& mockSettings() { static std::map<std::string, std::string> m; return m; }
struct Mod {
    std::string id, ver = "v2.0.0";
    static Mod* get() { static Mod m{std::getenv("MOCK_MOD_ID") ? std::getenv("MOCK_MOD_ID") : "eclipse.ffmpeg-api", "v2.4.0"}; return &m; }
    asp::fs::Path getSaveDir() const { return asp::fs::Path::fromStdPath(std::getenv("MOCK_SAVE_DIR")); } // Geode v6: asp::fs::Path
    const std::string& getID() const { return id; }
    VersionInfo getVersion() const { return {ver}; }
    bool isLoaded() const { return true; }
    // saved values: bool and int, one file per key in the save dir (survives between the processes of a test)
    static std::filesystem::path savedFlag(std::string_view key) { return std::filesystem::path(std::getenv("MOCK_SAVE_DIR")) / ("saved-" + std::string(key)); }
    template <class T> T getSavedValue(std::string_view key) const {
        static_assert(std::is_same_v<T, bool> || std::is_same_v<T, int>);
        std::ifstream f(savedFlag(key)); int n = 0; if (!(f >> n)) return T{};
        return static_cast<T>(n);
    }
    template <class T> T setSavedValue(std::string_view key, T const& v) const {
        std::filesystem::create_directories(savedFlag(key).parent_path());
        if (v) std::ofstream(savedFlag(key)) << static_cast<int>(v); else std::filesystem::remove(savedFlag(key));
        return v;
    }
    template <class T> T getSettingValue(std::string_view key) const {
        std::string k(key), env = "MOCK_"; for (char c : k) env += c == '-' ? '_' : static_cast<char>(std::toupper(c));
        const settings::Def* def = nullptr; for (auto& d : settings::kDefs) if (k == d.key) def = &d;
        std::string val = def ? (def->kind == 'b' ? (def->b ? "1" : "0") : def->kind == 'i' ? std::to_string(def->i) : def->s) : "";
        if (auto it = mockSettings().find(k); it != mockSettings().end()) val = it->second;
        if (const char* e = std::getenv(env.c_str())) val = e;
        if constexpr (std::is_same_v<T, bool>) return val == "1" || val == "true";
        else if constexpr (std::is_same_v<T, int64_t>) return std::atoll(val.c_str());
        else return val;
    }
    template <class T> T setSettingValue(std::string_view key, T const& v) {
        if constexpr (std::is_same_v<T, bool>) mockSettings()[std::string(key)] = v ? "1" : "0";
        else if constexpr (std::is_same_v<T, int64_t>) mockSettings()[std::string(key)] = std::to_string(v);
        else mockSettings()[std::string(key)] = v;
        return v;
    }
};
struct Loader {
    static Loader* get() { static Loader* l = new Loader; return l; } // never destroyed, like the real one: threads may still queue at exit
    VersionInfo getVersion() { return {"v6.0.0"}; }
    std::string getGameVersion() { return "2.2091"; }
    std::vector<std::function<void()>> frameQueue;
    std::mutex frameMx; // like Geode's own queue: any thread may queue, only the game thread runs them
    void queueInMainThread(Function<void()>&& f) { std::lock_guard g(frameMx); frameQueue.push_back(std::move(f)); }
    void runMainThreadQueue() { std::vector<std::function<void()>> q; { std::lock_guard g(frameMx); q = std::move(frameQueue); frameQueue.clear(); } for (auto& f : q) f(); } // what the next game frame does
    std::vector<Mod*> getAllMods() { static Mod echo{"decks.echo", "v2.3.0-beta.1"}, ffmpegOld{"some.other-mod", "v1.0.0"}; return {Mod::get(), &echo, &ffmpegOld}; }
};
namespace log {
struct BorrowedLog { Severity m_severity; std::string_view m_content; Mod* m_mod = nullptr; };
struct LogEvent : Event<LogEvent, bool(BorrowedLog const&)> { using Event::Event; };
template <class... A> void emitFormatted(Severity::Level sev, fmt::format_string<A...> f, A&&... a) { // info/warn share this
    auto s = fmt::format(f, std::forward<A>(a)...);
    if (std::getenv("MOCK_LOG_STDERR")) std::fprintf(stderr, "[geode %s] %s\n", sev == Severity::Warning ? "WARN" : "INFO", s.c_str());
    BorrowedLog l{{sev}, s, Mod::get()}; LogEvent().send(l);
}
template <class... A> void info(fmt::format_string<A...> f, A&&... a) { emitFormatted(Severity::Info, f, std::forward<A>(a)...); }
template <class... A> void warn(fmt::format_string<A...> f, A&&... a) { emitFormatted(Severity::Warning, f, std::forward<A>(a)...); }
inline void emit(Mod* m, Severity::Level sev, std::string text) { BorrowedLog l{{sev}, text, m}; LogEvent().send(l); }
}
namespace prelude { using namespace geode; }
}
