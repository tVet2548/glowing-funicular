#pragma once
#include <Geode/Geode.hpp>
namespace geode {
enum class NotificationIcon { None, Loading, Success, Warning, Error, Info };
struct Notification {
    static inline std::string lastText;
    static Notification* create(std::string_view text, NotificationIcon = NotificationIcon::None, float = 1.f) { lastText = text; static Notification n; return &n; }
    void show() {}
};
}
