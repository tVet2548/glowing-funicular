#pragma once
// Device facts for the top of the render log. `getprop(key)` is injected: __system_property_get on Android.
#include <functional>
#include <string>

inline std::string deviceInfo(const std::function<std::string(const char*)>& getprop) {
    // Whitelist only: never dump serials/IMEI-like props. One UI shows up in ro.build.version.oneui (80000 = One UI 8.0).
    static const char* keys[] = {
        "ro.product.manufacturer", "ro.product.brand", "ro.product.model", "ro.product.device", "ro.product.name",
        "ro.build.version.release", "ro.build.version.sdk", "ro.build.version.codename", "ro.build.version.security_patch",
        "ro.build.version.oneui", "ro.build.display.id", "ro.build.fingerprint", "ro.build.type",
        "ro.product.cpu.abi", "ro.product.cpu.abilist", "ro.soc.manufacturer", "ro.soc.model", "ro.hardware",
        "ro.board.platform", "ro.config.low_ram", "ro.config.media_vol_steps", "ro.product.locale",
    };
    std::string out;
    for (const char* k : keys) {
        std::string v = getprop(k);
        out += std::string(k) + std::string(k[0] ? 34 - std::min<size_t>(34, std::char_traits<char>::length(k)) : 0, ' ') + " = " + (v.empty() ? "(unset)" : v) + "\n";
    }
    return out;
}
