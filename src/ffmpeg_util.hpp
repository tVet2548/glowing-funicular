#pragma once
// Helpers shared by the recorder, the audio mixer and the glue. Each lives here once; do not copy them into a .cpp.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>

#include <Geode/Result.hpp>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
}

namespace ffmpeg::utils {
inline std::string getErrorString(int code) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, buf, sizeof buf);
    return buf;
}

// Free bytes on the volume that holds `p` (nullopt when the system cannot tell). A full disk while the sound is muxed in must be an
// error somebody sees, never a silently short or silent file: the mixer checks this before and while it writes.
inline constexpr uint64_t kMuxSpaceMargin = 8u << 20;
inline std::optional<uint64_t> freeBytes(const std::filesystem::path& p) {
    std::error_code ec;
    const auto s = std::filesystem::space(p.has_parent_path() ? p.parent_path() : std::filesystem::path("."), ec);
    if (ec) return std::nullopt;
    return static_cast<uint64_t>(s.available);
}

// FFmpeg wants UTF-8 paths on every platform (it converts to UTF-16 itself on Windows).
inline std::string pathToUtf8(const std::filesystem::path& p) {
    auto u = p.u8string();
    return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

// printf-style string builder: std::format is missing on some NDK / Apple toolchains we build with.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 1, 2)))
#endif
inline std::string sfmt(const char* f, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

// Everything the encoder has ready -> the muxer. EAGAIN/EOF just mean "nothing more right now".
inline geode::Result<> drainPackets(AVCodecContext* ctx, AVStream* stream, AVFormatContext* fmt, AVPacket* pkt) {
    for (;;) {
        int r = avcodec_receive_packet(ctx, pkt);
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return geode::Ok();
        if (r < 0) return geode::Err("Error while receiving packet: " + getErrorString(r));
        av_packet_rescale_ts(pkt, ctx->time_base, stream->time_base);
        pkt->stream_index = stream->index;
        r = av_interleaved_write_frame(fmt, pkt); // takes ownership of the packet's data
        av_packet_unref(pkt);
        if (r < 0) return geode::Err("Error while writing packet: " + getErrorString(r));
    }
}

// Nothing may unwind into the game: a bad_alloc on a phone with no RAM left must become an error message, not a crash.
template <class F>
geode::Result<> guarded(const char* what, F&& fn) try {
    return fn();
} catch (const std::exception& e) {
    return geode::Err(std::string("Unexpected error while ") + what + ": " + e.what());
}
} // namespace ffmpeg::utils
