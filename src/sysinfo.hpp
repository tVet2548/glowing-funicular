#pragma once
// Memory/CPU facts for the render log and the low-memory guard. /proc on Linux/Android, GlobalMemoryStatusEx on Windows,
// sysctl + Mach on macOS; anything else reports "unknown" (-1).
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>
#include "config.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX // recorder.cpp uses std::min / std::max
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h> // PROCESS_MEMORY_COUNTERS: the Windows SDK 10.0.26100 windows.h no longer pulls it in (kernel32 exports K32GetProcessMemoryInfo, no extra lib)
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <sys/sysctl.h>
#include <unistd.h>
#endif

namespace sysinfo {
// Value of a "Key:   123 kB" line of a /proc file in MB, or -1.
inline long long procMb(const char* file, const char* key) {
    std::ifstream f(file);
    std::string line;
    const size_t n = std::strlen(key);
    while (std::getline(f, line))
        if (line.compare(0, n, key) == 0) { long long kb = -1; std::sscanf(line.c_str() + n, " %lld", &kb); return kb < 0 ? -1 : kb / 1024; }
    return -1;
}

// RAM of the machine in MB: total and what is free for new allocations (-1 = unknown).
inline void ram(long long& totalMb, long long& availMb) {
    totalMb = availMb = -1;
#if defined(_WIN32)
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    if (GlobalMemoryStatusEx(&m)) { totalMb = static_cast<long long>(m.ullTotalPhys >> 20); availMb = static_cast<long long>(m.ullAvailPhys >> 20); }
#elif defined(__APPLE__)
    uint64_t total = 0;
    size_t len = sizeof total;
    if (sysctlbyname("hw.memsize", &total, &len, nullptr, 0) == 0) totalMb = static_cast<long long>(total >> 20);
    vm_statistics64_data_t vm{};
    mach_msg_type_number_t cnt = HOST_VM_INFO64_COUNT;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm), &cnt) == KERN_SUCCESS) {
        const long long page = sysconf(_SC_PAGESIZE);
        availMb = (static_cast<long long>(vm.free_count) + static_cast<long long>(vm.inactive_count)) * page >> 20; // free + reclaimable cache
    }
#else
    totalMb = procMb("/proc/meminfo", "MemTotal:");
    availMb = procMb("/proc/meminfo", "MemAvailable:");
#endif
}

inline long long availMb() { long long t, a; ram(t, a); return a; }

// Memory this process uses, in MB (-1 = unknown).
inline long long rssMb() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    pmc.cb = sizeof pmc;
    return K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc) ? static_cast<long long>(pmc.WorkingSetSize >> 20) : -1;
#elif defined(__APPLE__)
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t cnt = MACH_TASK_BASIC_INFO_COUNT;
    return task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &cnt) == KERN_SUCCESS ? static_cast<long long>(info.resident_size >> 20) : -1;
#else
    return procMb("/proc/self/status", "VmRSS:");
#endif
}

inline ffmpeg::config::Device device() {
    ffmpeg::config::Device d;
    d.cores = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    ram(d.ramTotalMb, d.ramAvailMb);
    return d;
}
} // namespace sysinfo
