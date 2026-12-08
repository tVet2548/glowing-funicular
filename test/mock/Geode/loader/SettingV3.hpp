// Mock of the setting-node classes/events src/settings_ui.cpp uses, with the construction order of the real Geode:
//   IntSettingNodeV3 ctor -> SettingNodeV3::init -> setContentSize -> SettingNodeSizeChangeEventV3 -> (only then) the derived
//   node builds its controls. updateState() is virtual and the derived one needs those controls: reaching it early is a SIGSEGV.
#pragma once
#include <Geode/Geode.hpp>
#include <cstdio>
namespace cocos2d { struct ccColor3B { unsigned char r, g, b; }; struct ccColor4B { unsigned char r, g, b, a; };
    struct CCLabelBMFont { ccColor3B color{255, 255, 255}; void setColor(ccColor3B c) { color = c; } }; struct CCNode {}; }
namespace geode {
using cocos2d::ccColor3B; using cocos2d::ccColor4B; using cocos2d::CCLabelBMFont;
struct SettingNodeV3;
template <class D, class Sig> struct KeyedEvent;
template <class D, class R, class... A> struct KeyedEvent<D, R(A...)> { // listeners only hear events of their own (mod, key), like GlobalEvent
    std::string key;
    struct Handle { Handle* leak() { return this; } };
    static auto& table() { static std::vector<std::pair<std::string, std::function<R(A...)>>> t; return t; }
    Handle listen(std::function<R(A...)> f) const { table().emplace_back(key, std::move(f)); return {}; }
    R send(A... a) const { for (auto& [k, f] : table()) if (k == key && f(a...)) return true; return false; }
};
struct SettingNodeSizeChangeEventV3 : KeyedEvent<SettingNodeSizeChangeEventV3, bool(SettingNodeV3*)> { SettingNodeSizeChangeEventV3(Mod*, std::string k) { key = std::move(k); } };
struct SettingNodeValueChangeEventV3 : KeyedEvent<SettingNodeValueChangeEventV3, bool(SettingNodeV3*, bool)> { SettingNodeValueChangeEventV3(Mod*, std::string k) { key = std::move(k); } };
struct ButtonSettingPressedEventV3 : KeyedEvent<ButtonSettingPressedEventV3, bool(std::string_view)> { ButtonSettingPressedEventV3(Mod*, std::string k) { key = std::move(k); } };

struct SettingNodeV3 {
    ccColor4B bg{0, 0, 0, 0}; CCLabelBMFont label; std::string key; bool derivedReady = false;
    virtual ~SettingNodeV3() = default;
    void baseInit(std::string k) { key = std::move(k); SettingNodeSizeChangeEventV3(Mod::get(), key).send(this); }
    void setDefaultBGColor(ccColor4B c) { bg = c; updateState(nullptr); }
    virtual void updateState(cocos2d::CCNode*) {
        if (!derivedReady) { std::fputs("SEGFAULT (mock): updateState reached the derived node before its init finished\n", stderr); std::abort(); }
    }
    CCLabelBMFont* getNameLabel() const { return const_cast<CCLabelBMFont*>(&label); }
};
struct IntSettingNodeV3 : SettingNodeV3 { explicit IntSettingNodeV3(std::string k) { baseInit(std::move(k)); derivedReady = true; } };
struct BoolSettingNodeV3 : SettingNodeV3 { explicit BoolSettingNodeV3(std::string k) { baseInit(std::move(k)); derivedReady = true; } };
}
