// Toy geode::Event: priority-ordered listeners, a listener returning true stops propagation (like Geode).
#pragma once
#include <Geode/Result.hpp>
#include <algorithm>
#include <functional>
#include <vector>
namespace geode {
namespace Priority { constexpr int VeryEarly = -2000; }
template <class D, class Sig> struct Event;
template <class D, class R, class... A> struct Event<D, R(A...)> {
    struct Handle { Handle* leak() { return this; } };
    Event() = default;
    static auto& receivers() { static std::vector<std::pair<int, std::function<R(A...)>>> v; return v; }
    Handle listen(std::function<R(A...)> f, int priority = 0) const {
        receivers().emplace_back(priority, std::move(f));
        std::stable_sort(receivers().begin(), receivers().end(), [](auto& a, auto& b) { return a.first < b.first; });
        return {};
    }
    bool send(A... a) const {
        auto copy = receivers();
        for (auto& [p, f] : copy) if (f(a...)) return true;
        return false;
    }
};
}
