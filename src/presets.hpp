#pragma once
// Settings presets: flat JSON objects {"setting-key": value, ...}. The built-in ones are listed here; "Copy settings as JSON" /
// "Paste settings from JSON" in the settings window use the same format, so a preset can be shared as plain text.
// A preset only lists the settings it wants to change. Pure std (testable on a PC); matjson is not needed for a flat object.
#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "settings_defs.hpp"

namespace presets {
struct Value { char kind = 's'; bool b = false; long long i = 0; std::string s; }; // kind as in settings::Def
using Entries = std::vector<std::pair<std::string, Value>>;

struct Preset { const char* name; const char* json; };
// The names are the options of the "preset" dropdown in mod.json (test/check_settings.py keeps them in step, and checks every value).
inline constexpr Preset kPresets[] = {
    {"Low-end phone", R"JSON({"profile": "Low-end phone", "async-encode": "Auto", "queue-frames": 0, "queue-memory-mb": 0, "scaler-threads": 0, "scaler-quality": "Auto", "x264-preset": "Auto"})JSON"},
    {"Balanced", R"JSON({"profile": "Balanced", "async-encode": "Auto", "queue-frames": 0, "queue-memory-mb": 0, "scaler-threads": 0, "scaler-quality": "Auto", "x264-preset": "Auto"})JSON"},
    {"High-end", R"JSON({"profile": "High-end", "async-encode": "Auto", "queue-frames": 0, "queue-memory-mb": 0, "scaler-threads": 0, "scaler-quality": "Auto", "x264-preset": "Auto"})JSON"},
    {"Max quality", R"JSON({"profile": "High-end", "queue-frames": 6, "queue-memory-mb": 256, "scaler-quality": "Best", "x264-preset": "slow", "color-matrix": "Auto (BT.709 for HD)", "audio-bitrate": 256})JSON"},
    // Impossible-list levels (Open Window and friends): the GAME needs the RAM and the CPU, so the encoder stays small and never competes
    // for them; the audio is never stretched beyond the bounded fit; every other safety net stays on.
    {"Heavy-level-safe", R"JSON({"profile": "Low-end phone", "async-encode": "On", "queue-frames": 2, "queue-memory-mb": 96, "scaler-threads": 2, "scaler-quality": "Fast", "x264-preset": "veryfast", "encoder-fallback": true, "low-memory-guard": true, "audio-sync": "Fit to video length", "audio-max-stretch": 10, "audio-trim": true, "fast-start": false, "render-log": true, "log-keep": 30})JSON"},
};

// Parses a flat JSON object (strings, integers, true/false). false + `err` on anything else; nothing is half-accepted.
inline bool parse(std::string_view t, Entries& out, std::string& err) {
    out.clear();
    size_t p = 0;
    auto ws = [&] { while (p < t.size() && std::isspace(static_cast<unsigned char>(t[p]))) ++p; };
    auto str = [&](std::string& r) -> bool {
        if (p >= t.size() || t[p] != '"') return false;
        ++p; r.clear();
        while (p < t.size() && t[p] != '"') {
            if (t[p] == '\\') {
                if (++p >= t.size()) return false;
                const char c = t[p];
                if (c == '"' || c == '\\' || c == '/') r += c; else if (c == 'n') r += '\n'; else return false;
            } else r += t[p];
            ++p;
        }
        if (p >= t.size()) return false;
        ++p;
        return true;
    };
    ws();
    if (p >= t.size() || t[p] != '{') { err = "not a JSON object"; return false; }
    ++p; ws();
    if (p < t.size() && t[p] == '}') ++p;
    else for (;;) {
        ws();
        std::string k;
        if (!str(k)) { err = "expected a setting name in quotes"; return false; }
        ws();
        if (p >= t.size() || t[p] != ':') { err = "expected ':' after \"" + k + "\""; return false; }
        ++p; ws();
        Value v;
        if (p < t.size() && t[p] == '"') { v.kind = 's'; if (!str(v.s)) { err = "bad text for \"" + k + "\""; return false; } }
        else if (t.compare(p, 4, "true") == 0) { v.kind = 'b'; v.b = true; p += 4; }
        else if (t.compare(p, 5, "false") == 0) { v.kind = 'b'; p += 5; }
        else {
            size_t q = p;
            if (q < t.size() && t[q] == '-') ++q;
            const size_t digits = q;
            while (q < t.size() && std::isdigit(static_cast<unsigned char>(t[q]))) ++q;
            if (q == digits || q - digits > 9) { err = "bad value for \"" + k + "\""; return false; }
            v.kind = 'i'; v.i = std::stoll(std::string(t.substr(p, q - p))); p = q;
        }
        out.emplace_back(std::move(k), std::move(v));
        ws();
        if (p < t.size() && t[p] == ',') { ++p; continue; }
        if (p < t.size() && t[p] == '}') { ++p; break; }
        err = "expected ',' or '}'"; return false;
    }
    ws();
    if (p != t.size()) { err = "text after the closing '}'"; return false; }
    return true;
}

// Every key must be a real setting with the right kind of value, each only once. (Ranges and dropdown options are enforced by Geode.)
inline bool validate(const Entries& e, std::string& err) {
    for (size_t n = 0; n < e.size(); ++n) {
        const settings::Def* def = nullptr;
        for (auto& d : settings::kDefs) if (e[n].first == d.key) def = &d;
        if (!def) { err = "unknown setting \"" + e[n].first + "\""; return false; }
        if (def->kind != e[n].second.kind) { err = "wrong kind of value for \"" + e[n].first + "\""; return false; }
        for (size_t m = 0; m < n; ++m) if (e[m].first == e[n].first) { err = "\"" + e[n].first + "\" appears twice"; return false; }
    }
    return true;
}

inline const Preset* find(std::string_view name) {
    for (auto& p : kPresets) if (name == p.name) return &p;
    return nullptr;
}

inline std::string toJson(const Entries& e) {
    std::string o = "{\n";
    for (size_t n = 0; n < e.size(); ++n) {
        const auto& [k, v] = e[n];
        o += "  \"" + k + "\": ";
        if (v.kind == 'b') o += v.b ? "true" : "false";
        else if (v.kind == 'i') o += std::to_string(v.i);
        else { o += '"'; for (char c : v.s) { if (c == '"' || c == '\\') o += '\\'; o += c; } o += '"'; }
        o += n + 1 < e.size() ? ",\n" : "\n";
    }
    return o + "}";
}
} // namespace presets
