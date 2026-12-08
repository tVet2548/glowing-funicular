#pragma once
// One text file per render: "INFO DEVICE" block first, then the render log in order. Pure std (testable on a PC).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

class RenderLog {
public:
    static RenderLog& get() { static RenderLog& l = *new RenderLog; return l; } // never destroyed: detached threads may still log at exit

    void setDir(std::filesystem::path dir) { std::lock_guard g(m_mx); m_dir = std::move(dir); }
    void setKeep(size_t n) { m_keep = n < 1 ? 1 : n; } // how many log files stay on disk
    void end() { std::lock_guard g(m_mx); m_active = false; m_file.close(); }

    // Starts a new log file; `header` is written under INFO DEVICE.
    void begin(const std::string& header) {
        std::lock_guard g(m_mx);
        m_file.close();
        m_lines = 0;
        m_active = false;
        if (m_dir.empty()) return;
        std::error_code ec;
        std::filesystem::create_directories(m_dir, ec);
        auto tp = std::chrono::system_clock::now();
        do { // millisecond stamp keeps names sorted by time; bump 1 ms on the (unlikely) collision
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(tp.time_since_epoch()).count();
            std::time_t sec = static_cast<std::time_t>(ms / 1000); std::tm tm{};
#ifdef _WIN32
            localtime_s(&tm, &sec);
#else
            localtime_r(&sec, &tm);
#endif
            char n[64]; std::strftime(n, sizeof n, "render-%Y%m%d-%H%M%S", &tm);
            m_path = m_dir / (std::string(n) + "-" + (ms % 1000 < 100 ? (ms % 1000 < 10 ? "00" : "0") : "") + std::to_string(ms % 1000) + ".log");
            tp += std::chrono::milliseconds(1);
        } while (std::filesystem::exists(m_path, ec));
        { std::ofstream(m_path, std::ios::out | std::ios::trunc); } // start empty (trunc and app cannot be combined in one open)
        m_file.open(m_path, std::ios::out | std::ios::app); // app: the crash marker and the final check append to this file through other handles; they must not be overwritten
        if (!m_file) return;
        m_file << "===== INFO DEVICE =====\n" << header << "\n\n===== RENDER LOG =====\n";
        m_file.flush();
        m_t0 = std::chrono::steady_clock::now();
        m_active = true;
        prune();
    }

    bool active() const { return m_active.load(); }
    std::filesystem::path file() const { std::lock_guard g(m_mx); return m_path; }

    // Multi-line text is indented under a single timestamp so the file stays easy to read.
    void line(const std::string& text) {
        if (!m_active) return;
        std::lock_guard g(m_mx);
        if (!m_file) return;
        if (m_lines >= kMaxLines) { if (m_lines++ == kMaxLines) m_file << "... log truncated (too many lines)\n"; m_file.flush(); return; }
        ++m_lines;
        double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_t0).count();
        char head[48]; std::snprintf(head, sizeof head, "[+%9.3fs] [t%d] ", t, threadTag());
        std::string out = head;
        for (char c : text) { out += c; if (c == '\n') out += "                          "; } // align continuation lines
        while (!out.empty() && (out.back() == ' ' || out.back() == '\n')) out.pop_back();
        m_file << out << '\n';
        m_file.flush(); // flush every line: the log must survive a crash
    }

private:
    static constexpr size_t kMaxLines = 20000;

    static int threadTag() {
        static std::atomic<int> next{1};
        thread_local int id = next++;
        return id;
    }
    void prune() { // keep the newest kKeep logs; names sort by time
        std::vector<std::filesystem::path> all; std::error_code ec;
        for (auto& e : std::filesystem::directory_iterator(m_dir, ec)) {
            auto n = e.path().filename().string();
            if (n.rfind("render-", 0) == 0 && e.path().extension() == ".log" && e.path() != m_path) all.push_back(e.path()); // never the file being written
        }
        std::sort(all.begin(), all.end());
        for (size_t i = 0; i + (m_keep - 1) < all.size(); ++i) std::filesystem::remove(all[i], ec);
    }

    mutable std::mutex m_mx;
    std::filesystem::path m_dir, m_path;
    std::ofstream m_file;
    std::chrono::steady_clock::time_point m_t0;
    std::atomic<bool> m_active{false};
    size_t m_lines = 0;
    size_t m_keep = 20;
};
