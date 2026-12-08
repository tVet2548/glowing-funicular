// ffmpeg::Recorder: raw frames in, encoded video file out.
//   writeFrame -> [copy into a bounded queue] -> worker: sws_scale (+ vertical flip via negative strides) to the encoder's
//   pixel format -> optional colorspace filter -> encoder -> muxer.  The queue lets the game render the next frame while the
//   previous one is encoded; it is bounded by memory (config::resolve), never by frame count alone.
// The public API is that of FFmpeg API v2.
// DO NOT add a single member to Recorder::Impl in recorder.hpp. Every consumer allocates it with ITS OWN copy of that header, so one
// extra byte here is heap corruption inside somebody else's mod, and you will never find it. Extra state goes in State, looked up by
// the Impl address. Yes, it is ugly. No, there is no better way.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

#if defined(__clang__)
#pragma clang diagnostic ignored "-Wmismatched-tags" // recorder.hpp forward-declares FFmpeg structs as classes
#elif defined(_MSC_VER)
#pragma warning(disable : 4099)
#endif
#include "recorder.hpp"

#include "config.hpp"
#include "ffmpeg_util.hpp"
#include "render_log.hpp"
#include "sysinfo.hpp"

using ffmpeg::utils::getErrorString;

// RenderSettings::PixelFormat / HardwareAccelerationType are plain copies of FFmpeg's enums (numbers of 7.0, still the same in 9.0).
// If these ever fire, FFmpeg renumbered a format that is in use and the public enums must be re-synced before building.
// PixelFormat::NB is not checked: it only counts the formats, FFmpeg raises it with every release, and nobody can pass it as a format.
static_assert(int(ffmpeg::PixelFormat::YUV420P) == AV_PIX_FMT_YUV420P);
static_assert(int(ffmpeg::PixelFormat::RGB24) == AV_PIX_FMT_RGB24);
static_assert(int(ffmpeg::PixelFormat::NV12) == AV_PIX_FMT_NV12);
static_assert(int(ffmpeg::PixelFormat::BGRA) == AV_PIX_FMT_BGRA);
static_assert(int(ffmpeg::PixelFormat::RGBA) == AV_PIX_FMT_RGBA);
static_assert(int(ffmpeg::PixelFormat::RGB0) == AV_PIX_FMT_RGB0);
static_assert(int(ffmpeg::PixelFormat::BGR0) == AV_PIX_FMT_BGR0);
static_assert(int(ffmpeg::PixelFormat::CUDA) == AV_PIX_FMT_CUDA);
static_assert(int(ffmpeg::PixelFormat::D3D11) == AV_PIX_FMT_D3D11);
static_assert(int(ffmpeg::PixelFormat::VIDEOTOOLBOX) == AV_PIX_FMT_VIDEOTOOLBOX);
static_assert(int(ffmpeg::PixelFormat::MEDIACODEC) == AV_PIX_FMT_MEDIACODEC);
static_assert(int(ffmpeg::PixelFormat::D3D12) == AV_PIX_FMT_D3D12);
static_assert(int(ffmpeg::HardwareAccelerationType::CUDA) == AV_HWDEVICE_TYPE_CUDA);
static_assert(int(ffmpeg::HardwareAccelerationType::D3D11VA) == AV_HWDEVICE_TYPE_D3D11VA);

BEGIN_FFMPEG_NAMESPACE_V

namespace {
int64_t nowUs() { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ---- per-recorder state outside the ABI-fixed Impl ------------------------------------------------------------------
struct Slot { std::vector<uint8_t> data; };
struct State {
    config::Values cfg;
    config::Resolved res;
    AVPixelFormat in = AV_PIX_FMT_NONE;
    bool flip = false;
    std::string codecName;
    // async queue
    std::thread worker;
    std::mutex m;
    std::condition_variable cvWork, cvSpace;
    std::vector<std::unique_ptr<Slot>> slots;
    std::vector<Slot*> freeSlots;
    std::deque<Slot*> ready;
    bool started = false, usedWorker = false, closing = false;
    std::string error; // first worker error, reported by the next writeFrame and by stop
    // profile, microseconds. gap = time between two writeFrame calls (the game), call = time spent inside writeFrame on the
    // caller's thread, wait = part of it blocked on a full queue (the encoder is behind), encode = work done by the encoder side.
    std::atomic<int64_t> encodeUs{0}, callUs{0}, waitUs{0}, gapUs{0};
    int64_t firstUs = 0, prevEndUs = 0, maxGapUs = 0;
    int64_t slowFrames = 0; // frames that took the game more than 100 ms: the heavy-level fingerprint
};
std::mutex& g_mx = *new std::mutex; // immortal: see main.cpp
std::unordered_map<const void*, std::unique_ptr<State>>& g_states = *new std::unordered_map<const void*, std::unique_ptr<State>>;
State* stateOf(const void* key) { std::lock_guard g(g_mx); auto it = g_states.find(key); return it == g_states.end() ? nullptr : it->second.get(); }
State& makeState(const void* key) { std::lock_guard g(g_mx); auto& p = g_states[key]; p = std::make_unique<State>(); return *p; }
void dropState(const void* key) { std::lock_guard g(g_mx); g_states.erase(key); }

// Impl is a private nested class, so helpers are templates: they see it through deduction, never by name.
template <class I>
void release(I& s) {
    if (s.m_filterGraph) avfilter_graph_free(&s.m_filterGraph); // also frees the filter contexts it owns
    s.m_buffersrcCtx = s.m_buffersinkCtx = s.m_colorspaceCtx = s.m_vflipCtx = nullptr;
    if (s.m_swsCtx) { sws_freeContext(s.m_swsCtx); s.m_swsCtx = nullptr; }
    if (s.m_packet) av_packet_free(&s.m_packet);
    if (s.m_filteredFrame) av_frame_free(&s.m_filteredFrame);
    if (s.m_convertedFrame) av_frame_free(&s.m_convertedFrame);
    if (s.m_frame) av_frame_free(&s.m_frame);
    if (s.m_codecContext) avcodec_free_context(&s.m_codecContext);
    if (s.m_hwDevice) av_buffer_unref(&s.m_hwDevice);
    if (s.m_formatContext) {
        if (s.m_formatContext->pb && !(s.m_formatContext->oformat->flags & AVFMT_NOFILE)) avio_closep(&s.m_formatContext->pb);
        avformat_free_context(s.m_formatContext);
        s.m_formatContext = nullptr;
    }
    s.m_videoStream = nullptr; s.m_codec = nullptr;
    s.m_init = false;
}

// Encoder by encoder name ("h264_nvenc") or by codec name ("h264" -> its default encoder), like `ffmpeg -c:v`.
const AVCodec* findEncoder(const std::string& name) {
    const AVCodec* c = avcodec_find_encoder_by_name(name.c_str());
    if (!c)
        if (const AVCodecDescriptor* d = avcodec_descriptor_get_by_name(name.c_str())) c = avcodec_find_encoder(d->id);
    return c && c->type == AVMEDIA_TYPE_VIDEO ? c : nullptr;
}

std::vector<AVPixelFormat> supportedFormats(const AVCodec* codec) {
    const AVPixelFormat* list = nullptr; // AVCodec::pix_fmts is gone since FFmpeg 8: only the config query is left
    avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_PIX_FORMAT, 0, reinterpret_cast<const void**>(&list), nullptr);
    std::vector<AVPixelFormat> out;
    for (; list && *list != AV_PIX_FMT_NONE; ++list) out.push_back(*list);
    return out;
}

// Pixel format the encoder gets: `prefer` if offered, else the input format itself (rgb encoders), else the encoder's own
// first software format (the encoder lists its favourite first). Hardware surface formats are skipped: frames live in RAM.
AVPixelFormat chooseEncoderFormat(const AVCodec* codec, AVPixelFormat input, AVPixelFormat prefer, std::string& why) {
    const auto list = supportedFormats(codec);
    if (list.empty()) { why = "codec lists no pixel formats, using the input format"; return input; }
    AVPixelFormat firstSoft = AV_PIX_FMT_NONE;
    bool hasInput = false, hasPrefer = false;
    for (auto f : list) {
        const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(f);
        if (!d || (d->flags & AV_PIX_FMT_FLAG_HWACCEL)) continue;
        if (firstSoft == AV_PIX_FMT_NONE) firstSoft = f;
        hasInput |= f == input;
        hasPrefer |= prefer != AV_PIX_FMT_NONE && f == prefer;
    }
    if (hasPrefer) { why = "the encoder's native format"; return prefer; }
    if (hasInput) { why = "codec supports the input format"; return input; }
    if (firstSoft != AV_PIX_FMT_NONE) { why = "the codec's first software format"; return firstSoft; }
    why = "codec only offers hardware surface formats";
    return AV_PIX_FMT_NONE;
}

// One frame (nullptr = flush) into the encoder, then everything it produced into the file.
template <class I>
geode::Result<> encodeFrame(I& s, AVFrame* frame) {
    if (int r = avcodec_send_frame(s.m_codecContext, frame); r < 0) return geode::Err("Error while sending frame: " + getErrorString(r));
    return ffmpeg::utils::drainPackets(s.m_codecContext, s.m_videoStream, s.m_formatContext, s.m_packet);
}

// Callers like XdBot hand over "colorspace=all=bt709:...": the filter's name is ours to add, it is not one of its options.
bool stripFilterName(std::string& args) {
    constexpr std::string_view kName = "colorspace=";
    if (args.rfind(kName, 0) != 0) return false;
    args.erase(0, kName.size());
    return true;
}

struct Candidate { const AVCodec* codec; AVPixelFormat prefer; bool hw; };

// Opens one encoder with its output file. Anything that fails returns an error and the caller releases.
template <class I>
geode::Result<> setup(I& s, State& st, const RenderSettings& rs, const Candidate& cand) {
    const auto path = ffmpeg::utils::pathToUtf8(rs.m_outputFile);
    int r = avformat_alloc_output_context2(&s.m_formatContext, nullptr, nullptr, path.c_str()); // container from the extension
    if (r < 0 || !s.m_formatContext) r = avformat_alloc_output_context2(&s.m_formatContext, nullptr, "mp4", path.c_str());
    if (r < 0 || !s.m_formatContext) return geode::Err("Could not create output context: " + getErrorString(r));
    s.m_codec = cand.codec;
    s.m_videoStream = avformat_new_stream(s.m_formatContext, nullptr);
    if (!s.m_videoStream) return geode::Err("Could not create video stream.");
    s.m_codecContext = avcodec_alloc_context3(s.m_codec);
    if (!s.m_codecContext) return geode::Err("Could not allocate video codec context.");
    AVCodecContext* ctx = s.m_codecContext;

    if (cand.hw && rs.m_hardwareAccelerationType != HardwareAccelerationType::NONE) {
        r = av_hwdevice_ctx_create(&s.m_hwDevice, static_cast<AVHWDeviceType>(static_cast<int>(rs.m_hardwareAccelerationType)), nullptr, nullptr, 0);
        if (r < 0) return geode::Err("Could not create hardware device context: " + getErrorString(r));
        ctx->hw_device_ctx = av_buffer_ref(s.m_hwDevice);
    }

    const auto input = st.in;
    std::string why;
    const AVPixelFormat enc = chooseEncoderFormat(s.m_codec, input, cand.prefer, why);
    if (enc == AV_PIX_FMT_NONE) return geode::Err("Codec does not have any supported pixel formats.");
    const AVPixFmtDescriptor* ed = av_pix_fmt_desc_get(enc);
    if (((ed->log2_chroma_w && (rs.m_width & 1)) || (ed->log2_chroma_h && (rs.m_height & 1))))
        return geode::Err("Width and height must be even for " + std::string(av_get_pix_fmt_name(enc)) + " (got " + std::to_string(rs.m_width) + "x" + std::to_string(rs.m_height) + ").");

    // colour: the RGB frames are converted with the matrix players assume for the size (BT.709 for HD) and the stream says so.
    // When the caller supplies its own colorspace filter it manages colour itself: nothing is changed (v2.0.0 behaviour).
    const bool rgbIn = av_pix_fmt_desc_get(input)->flags & AV_PIX_FMT_FLAG_RGB, yuvOut = !(ed->flags & AV_PIX_FMT_FLAG_RGB);
    const bool callerManaged = !rs.m_colorspaceFilters.empty() && st.cfg.matrix == 0;
    const bool useBt709 = st.cfg.matrix == 2 || (st.cfg.matrix == 0 && (rs.m_height >= 720 || rs.m_width >= 1280));
    const bool setMatrix = rgbIn && yuvOut && !callerManaged;

    ctx->codec_type = AVMEDIA_TYPE_VIDEO;
    ctx->width = static_cast<int>(rs.m_width);
    ctx->height = static_cast<int>(rs.m_height);
    ctx->time_base = AVRational{1, rs.m_fps};
    ctx->framerate = AVRational{rs.m_fps, 1};
    ctx->sample_aspect_ratio = AVRational{1, 1};
    ctx->pix_fmt = enc;
    ctx->bit_rate = rs.m_bitrate;
    ctx->gop_size = rs.m_fps; // a keyframe every second
    if (setMatrix) {
        ctx->colorspace = useBt709 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
        ctx->color_primaries = useBt709 ? AVCOL_PRI_BT709 : AVCOL_PRI_SMPTE170M;
        ctx->color_trc = useBt709 ? AVCOL_TRC_BT709 : AVCOL_TRC_SMPTE170M;
        ctx->color_range = AVCOL_RANGE_MPEG;
    }
    // mp4/mov/mkv keep codec headers (avcC...) in the file header, so the encoder must produce them as extradata
    if (s.m_formatContext->oformat->flags & AVFMT_GLOBALHEADER) ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    const std::string cname = s.m_codec->name;
    // TODO: MediaCodec could take a Surface instead of YUV from RAM, which skips this whole CPU colour conversion on phones (TODO.md).
    if (cname == "libx264" || cname == "libx264rgb" || cname == "libx265") av_opt_set(ctx->priv_data, "preset", st.res.preset.c_str(), 0);

    if ((r = avcodec_open2(ctx, s.m_codec, nullptr)) < 0) return geode::Err("Could not open codec: " + getErrorString(r));
    if ((r = avcodec_parameters_from_context(s.m_videoStream->codecpar, ctx)) < 0) return geode::Err("Could not copy codec parameters: " + getErrorString(r));
    s.m_videoStream->time_base = ctx->time_base;
    s.m_videoStream->avg_frame_rate = ctx->framerate;
    if (!(s.m_formatContext->oformat->flags & AVFMT_NOFILE) && (r = avio_open(&s.m_formatContext->pb, path.c_str(), AVIO_FLAG_WRITE)) < 0)
        return geode::Err("Could not open output file: " + getErrorString(r));
    if ((r = avformat_write_header(s.m_formatContext, nullptr)) < 0) return geode::Err("Could not write header: " + getErrorString(r));

    // input frame wraps the caller's bytes (no copy); the converted frame is what the encoder reads
    s.m_frame = av_frame_alloc();
    s.m_convertedFrame = av_frame_alloc();
    s.m_filteredFrame = av_frame_alloc();
    s.m_packet = av_packet_alloc();
    if (!s.m_frame || !s.m_convertedFrame || !s.m_filteredFrame || !s.m_packet) return geode::Err("Could not allocate frames.");
    s.m_frame->format = input;
    s.m_frame->width = ctx->width;
    s.m_frame->height = ctx->height;
    s.m_convertedFrame->format = enc;
    s.m_convertedFrame->width = ctx->width;
    s.m_convertedFrame->height = ctx->height;
    if ((r = av_frame_get_buffer(s.m_convertedFrame, 0)) < 0) return geode::Err("Could not allocate raw picture buffer: " + getErrorString(r));

    static const int kQuality[] = {0, SWS_FAST_BILINEAR, SWS_BILINEAR, SWS_BICUBIC};
    s.m_swsCtx = sws_alloc_context();
    if (!s.m_swsCtx) return geode::Err("Could not create sws context.");
    av_opt_set_int(s.m_swsCtx, "srcw", ctx->width, 0);
    av_opt_set_int(s.m_swsCtx, "srch", ctx->height, 0);
    av_opt_set_int(s.m_swsCtx, "src_format", input, 0);
    av_opt_set_int(s.m_swsCtx, "dstw", ctx->width, 0);
    av_opt_set_int(s.m_swsCtx, "dsth", ctx->height, 0);
    av_opt_set_int(s.m_swsCtx, "dst_format", enc, 0);
    av_opt_set_int(s.m_swsCtx, "sws_flags", kQuality[st.res.scalerQuality], 0);
    av_opt_set_int(s.m_swsCtx, "threads", st.res.scalerThreads, 0);
    if (sws_init_context(s.m_swsCtx, nullptr, nullptr) < 0) return geode::Err("Could not create sws context.");
    if (setMatrix)
        sws_setColorspaceDetails(s.m_swsCtx, sws_getCoefficients(SWS_CS_DEFAULT), 1 /*full-range RGB*/, sws_getCoefficients(useBt709 ? SWS_CS_ITU709 : SWS_CS_ITU601), 0, 0, 1 << 16, 1 << 16);
    const int expected = av_image_get_buffer_size(input, ctx->width, ctx->height, 1);
    if (expected < 0) return geode::Err("Could not compute the frame size: " + getErrorString(expected));
    s.m_expectedSize = static_cast<size_t>(expected);

    // filter graph only for the caller's colorspace filter; the vertical flip is done for free inside sws_scale
    if (!rs.m_colorspaceFilters.empty()) {
        s.m_filterGraph = avfilter_graph_alloc();
        if (!s.m_filterGraph) return geode::Err("Could not allocate filter graph.");
        char args[256];
        snprintf(args, sizeof args, "video_size=%dx%d:pix_fmt=%d:time_base=%d/%d:pixel_aspect=1/1", ctx->width, ctx->height, static_cast<int>(enc), ctx->time_base.num, ctx->time_base.den);
        if ((r = avfilter_graph_create_filter(&s.m_buffersrcCtx, avfilter_get_by_name("buffer"), "in", args, nullptr, s.m_filterGraph)) < 0) return geode::Err("Could not create input for filter graph: " + getErrorString(r));
        if ((r = avfilter_graph_create_filter(&s.m_buffersinkCtx, avfilter_get_by_name("buffersink"), "out", nullptr, nullptr, s.m_filterGraph)) < 0) return geode::Err("Could not create output for filter graph: " + getErrorString(r));
        if ((r = avfilter_graph_create_filter(&s.m_colorspaceCtx, avfilter_get_by_name("colorspace"), "colorspace", rs.m_colorspaceFilters.c_str(), nullptr, s.m_filterGraph)) < 0)
            return geode::Err("Could not create colorspace for filter graph: " + getErrorString(r));
        if ((r = avfilter_link(s.m_buffersrcCtx, 0, s.m_colorspaceCtx, 0)) < 0 || (r = avfilter_link(s.m_colorspaceCtx, 0, s.m_buffersinkCtx, 0)) < 0)
            return geode::Err("Could not link filters: " + getErrorString(r));
        if ((r = avfilter_graph_config(s.m_filterGraph, nullptr)) < 0) return geode::Err("Could not configure filter graph: " + getErrorString(r));
    }

    st.codecName = cname;
    RenderLog::get().line("Recorder ready: encoder=" + cname + " (" + s.m_codec->long_name + ") container=" + s.m_formatContext->oformat->name + " " + std::to_string(rs.m_width) + "x" +
                          std::to_string(rs.m_height) + " @" + std::to_string(rs.m_fps) + "fps bitrate=" + std::to_string(rs.m_bitrate) + "\n  input format " + av_get_pix_fmt_name(input) +
                          " -> encoder format " + av_get_pix_fmt_name(enc) + " (" + why + ")\n  colour: " + (setMatrix ? (useBt709 ? "BT.709 matrix, tagged" : "BT.601 matrix, tagged") : "legacy (untagged)") +
                          "  flip: " + (st.flip ? "in the scaler" : "no") + "  colorspace filter: " + (rs.m_colorspaceFilters.empty() ? "none" : rs.m_colorspaceFilters) +
                          "  hw device: " + (s.m_hwDevice ? "yes" : "no") + "  frame size: " + std::to_string(s.m_expectedSize) + " bytes");
    return geode::Ok();
}

// One frame, on whichever thread owns the encoder: scale (+flip) -> filter -> encode -> mux.
template <class I>
geode::Result<> encodeOne(I& s, State& st, const uint8_t* bytes) {
    uint8_t* data[4] = {};
    int linesize[4] = {};
    int r = av_image_fill_arrays(data, linesize, const_cast<uint8_t*>(bytes), st.in, s.m_frame->width, s.m_frame->height, 1);
    if (r < 0) return geode::Err("Failed to fill image arrays: " + getErrorString(r));
    // Flip for free: start at the last row and walk upwards with negative strides. Looks like voodoo shit, but it is the official
    // way and it is tested with threaded sws. Do NOT "simplify" this back to a vflip filter: that copy ate ~8 ms per 1080p frame.
    if (st.flip) {
        const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(st.in);
        const int planes = av_pix_fmt_count_planes(st.in);
        for (int p = 0; p < planes; ++p) {
            const int h = (p == 1 || p == 2) ? AV_CEIL_RSHIFT(s.m_frame->height, d->log2_chroma_h) : s.m_frame->height;
            data[p] += static_cast<ptrdiff_t>(h - 1) * linesize[p];
            linesize[p] = -linesize[p];
        }
    }
    if ((r = av_frame_make_writable(s.m_convertedFrame)) < 0) return geode::Err("Could not make the frame writable: " + getErrorString(r)); // the encoder may still hold the last one
    sws_scale(s.m_swsCtx, data, linesize, 0, s.m_frame->height, s.m_convertedFrame->data, s.m_convertedFrame->linesize);
    s.m_convertedFrame->pts = static_cast<int64_t>(s.m_frameCount++);

    AVFrame* toEncode = s.m_convertedFrame;
    if (s.m_filterGraph) {
        if (auto f = s.filterFrame(s.m_convertedFrame, s.m_filteredFrame); f.isErr()) return f;
        if (!s.m_filteredFrame->data[0]) return geode::Ok(); // graph is still buffering
        toEncode = s.m_filteredFrame;
    }
    auto r2 = encodeFrame(s, toEncode);
    if (toEncode == s.m_filteredFrame) av_frame_unref(s.m_filteredFrame);
    return r2;
}

template <class I>
void startWorker(I& s, State& st) {
    try {
        for (int i = 0; i < st.res.queueFrames; ++i) {
            st.slots.push_back(std::make_unique<Slot>());
            st.slots.back()->data.resize(s.m_expectedSize);
            st.freeSlots.push_back(st.slots.back().get());
        }
    } catch (const std::exception&) { // not enough memory for the queue: encode inline instead
        st.slots.clear(); st.freeSlots.clear();
        RenderLog::get().line("Frame queue could not be allocated, encoding on the render thread instead.");
        return;
    }
    st.started = st.usedWorker = true;
    st.worker = std::thread([&s, &st] {
        for (;;) {
            Slot* slot;
            {
                std::unique_lock lk(st.m);
                st.cvWork.wait(lk, [&] { return !st.ready.empty() || st.closing; });
                if (st.ready.empty()) return; // closing and drained
                slot = st.ready.front();
                st.ready.pop_front();
            }
            const int64_t t0 = nowUs();
            geode::Result<> r = geode::Ok(); // st.m is NOT held while encoding. Hold it here and the render thread starves on a full queue.
            try { r = encodeOne(s, st, slot->data.data()); } catch (const std::exception& e) { r = geode::Err(std::string("Unexpected error while encoding: ") + e.what()); }
            st.encodeUs += nowUs() - t0;
            {
                std::lock_guard lk(st.m);
                if (r.isErr() && st.error.empty()) st.error = r.unwrapErr();
                st.freeSlots.push_back(slot);
            }
            st.cvSpace.notify_one();
        }
    });
}

std::string ms(int64_t us, int64_t frames) { char b[32]; std::snprintf(b, sizeof b, "%.1f", frames ? us / 1000.0 / frames : 0.0); return b; }
} // namespace

geode::Result<> Recorder::Impl::init(const RenderSettings& original) {
    if (m_init) return geode::Err("Recorder is already initialized.");
    RenderSettings normalised = original;
    const bool strippedName = stripFilterName(normalised.m_colorspaceFilters);
    const RenderSettings& rs = normalised;
    try {
        if (rs.m_width == 0 || rs.m_height == 0 || rs.m_fps == 0) return geode::Err("Width, height and fps must be greater than zero.");
        if (rs.m_width > 16384 || rs.m_height > 16384) return geode::Err("Resolution is larger than 16384 pixels.");
        if (rs.m_codec.empty()) return geode::Err("No codec was given.");
        const AVCodec* primary = findEncoder(rs.m_codec);
        if (!primary) return geode::Err("Could not find encoder. (" + rs.m_codec + ")");
        const auto input = static_cast<AVPixelFormat>(static_cast<int>(rs.m_pixelFormat));
        if (!av_pix_fmt_desc_get(input)) return geode::Err("Unknown input pixel format.");

        State& st = makeState(this);
        st.cfg = config::get();
        st.in = input;
        const size_t frameBytes = static_cast<size_t>(av_image_get_buffer_size(input, static_cast<int>(rs.m_width), static_cast<int>(rs.m_height), 1));
        const auto dev = sysinfo::device();
        st.res = config::resolve(st.cfg, dev, frameBytes);
        // The flip needs plain row-major planes; palette formats would break it, so those keep a real vflip (not supported here)
        st.flip = rs.m_doVerticalFlip && !(av_pix_fmt_desc_get(input)->flags & AV_PIX_FMT_FLAG_PAL);
        auto& log = RenderLog::get();
        if (strippedName) log.line("The colorspace filter text started with 'colorspace=': that prefix was ignored.");
        log.line("Device: " + std::to_string(dev.cores) + " cores, RAM " + std::to_string(dev.ramTotalMb) + " MB total / " + std::to_string(dev.ramAvailMb) + " MB free\nSettings resolved: " + st.res.why);

        std::vector<Candidate> cands;
        const std::string pname = primary->name;
        if (pname.find("_mediacodec") != std::string::npos) { // NV12 is what Android encoders take natively; planar is the second chance
            cands.push_back({primary, AV_PIX_FMT_NV12, true});
            cands.push_back({primary, AV_PIX_FMT_YUV420P, true});
        } else cands.push_back({primary, AV_PIX_FMT_NONE, true});
        if (st.cfg.fallback)
            for (const char* alt : {"libx264", "mpeg4"})
                if (const AVCodec* c = findEncoder(alt); c && (c != primary || rs.m_hardwareAccelerationType != HardwareAccelerationType::NONE)) cands.push_back({c, AV_PIX_FMT_NONE, false});

        std::string firstError, tried;
        for (size_t i = 0; i < cands.size(); ++i) {
            auto r = setup(*this, st, rs, cands[i]);
            if (r.isOk()) {
                if (i > 0) log.line("NOTE: the requested encoder '" + rs.m_codec + "' could not start (" + firstError + "); running with '" + st.codecName + "' instead.");
                break;
            }
            release(*this);
            tried += (tried.empty() ? "" : ", ") + std::string(cands[i].codec->name);
            log.line(std::string("Encoder '") + cands[i].codec->name + "' failed: " + r.unwrapErr());
            if (firstError.empty()) firstError = r.unwrapErr();
            if (i + 1 == cands.size()) { dropState(this); return geode::Err(firstError + (cands.size() > 1 ? " (tried: " + tried + ")" : "")); }
        }

        m_frameCount = 0;
        m_init = true;
        if (st.res.async) startWorker(*this, st);
        log.line(std::string("Pipeline: ") + (st.started ? "queue of " + std::to_string(st.res.queueFrames) + " frame(s) = " + std::to_string((st.res.queueFrames * m_expectedSize) >> 20) + " MB, encoding on a worker thread" : "encoding on the render thread") +
                 "  process memory: " + std::to_string(sysinfo::rssMb()) + " MB");
        return geode::Ok();
    } catch (const std::exception& e) {
        release(*this);
        dropState(this);
        return geode::Err(std::string("Unexpected error while starting the recorder: ") + e.what());
    }
}

geode::Result<> Recorder::Impl::filterFrame(AVFrame* inputFrame, AVFrame* outputFrame) {
    if (!m_filterGraph) return geode::Err("There is no filter graph.");
    int r = av_buffersrc_add_frame_flags(m_buffersrcCtx, inputFrame, AV_BUFFERSRC_FLAG_KEEP_REF);
    if (r < 0) return geode::Err("Could not feed frame to filter graph: " + getErrorString(r));
    r = av_buffersink_get_frame(m_buffersinkCtx, outputFrame);
    // EAGAIN: the graph wants more input first. outputFrame stays empty and the caller must check for that.
    if (r < 0 && r != AVERROR(EAGAIN)) return geode::Err("Could not retrieve frame from filter graph: " + getErrorString(r));
    return geode::Ok();
}

geode::Result<> Recorder::filterFrame(AVFrame* inputFrame, AVFrame* outputFrame) const {
    return m_impl->filterFrame(inputFrame, outputFrame);
}

geode::Result<> Recorder::Impl::writeFrame(std::span<uint8_t const> frameData) {
    if (!m_init) return geode::Err("Recorder is not initialized.");
    if (frameData.size() != m_expectedSize) return geode::Err("Frame data size does not match expected dimensions.");
    State* st = stateOf(this);
    if (!st) return geode::Err("Recorder is not initialized.");
    try {
        const int64_t t0 = nowUs();
        if (st->prevEndUs) { const int64_t gap = t0 - st->prevEndUs; st->gapUs += gap; st->maxGapUs = std::max(st->maxGapUs, gap); st->slowFrames += gap > 100000; } else st->firstUs = t0;
        geode::Result<> r = geode::Ok();
        int64_t waited = 0;
        if (!st->started) {
            r = encodeOne(*this, *st, frameData.data());
            st->encodeUs += nowUs() - t0;
        } else {
            std::unique_lock lk(st->m);
            if (!st->error.empty()) return geode::Err(st->error); // a worker failure is reported to the very next call
            if (st->freeSlots.empty()) {
                const int64_t w0 = nowUs();
                st->cvSpace.wait(lk, [&] { return !st->freeSlots.empty(); });
                waited = nowUs() - w0;
            }
            Slot* slot = st->freeSlots.back();
            st->freeSlots.pop_back();
            lk.unlock();
            std::memcpy(slot->data.data(), frameData.data(), frameData.size());
            lk.lock();
            st->ready.push_back(slot);
            st->cvWork.notify_one();
        }
        const int64_t t1 = nowUs();
        st->waitUs += waited;
        st->callUs += t1 - t0 - waited;
        st->prevEndUs = t1;
        return r;
    } catch (const std::exception& e) {
        return geode::Err(std::string("Unexpected error while writing a frame: ") + e.what());
    }
}

void Recorder::Impl::stop() {
    State* st = stateOf(this);
    auto& log = RenderLog::get();
    try {
        if (st && st->started) { // let the worker finish everything that is queued
            { std::lock_guard lk(st->m); st->closing = true; }
            st->cvWork.notify_all();
            if (st->worker.joinable()) st->worker.join();
            st->started = false;
            if (!st->error.empty()) log.line("Encoder error: " + st->error);
        }
        if (m_init) {
            // flush the filter graph (a buffering graph holds frames back), then the encoder, then close the file
            if (m_filterGraph && av_buffersrc_add_frame_flags(m_buffersrcCtx, nullptr, 0) >= 0) {
                while (av_buffersink_get_frame(m_buffersinkCtx, m_filteredFrame) >= 0) {
                    const bool failed = encodeFrame(*this, m_filteredFrame).isErr();
                    av_frame_unref(m_filteredFrame);
                    if (failed) break;
                }
            }
            auto d = encodeFrame(*this, nullptr);
            const int t = av_write_trailer(m_formatContext);
            log.line("Recorder stopped: " + std::to_string(m_frameCount) + " frames encoded" + (d.isErr() ? "; flush problem: " + d.unwrapErr() : std::string()) +
                     (t < 0 ? "; trailer problem: " + getErrorString(t) : std::string()));
            if (st && m_frameCount > 0) {
                const int64_t n = static_cast<int64_t>(m_frameCount), wall = std::max<int64_t>(1, st->prevEndUs - st->firstUs);
                const double waitShare = 100.0 * st->waitUs / wall;
                const bool encoderBound = st->usedWorker ? waitShare > 10.0 : (100.0 * st->encodeUs / wall) > 40.0;
                log.line("Render profile (per frame): game/render " + ms(st->gapUs, n) + " ms | handing the frame over " + ms(st->callUs, n) + " ms | encoder work " + ms(st->encodeUs, n) +
                         " ms | waiting for a free queue slot " + ms(st->waitUs, n) + " ms (" + std::to_string(static_cast<int>(waitShare)) + "% of the time)\n  game frame time: worst " + ms(st->maxGapUs, 1) + " ms, " + std::to_string(st->slowFrames) + " frame(s) over 100 ms (a heavy level lags in bursts: the video still has every frame, one per writeFrame call)\n  -> " +
                         (encoderBound ? "ENCODER-BOUND: the encoder is the limit. A faster preset, a smaller resolution/bitrate or a larger queue helps."
                                       : "RENDER-BOUND: the game's own rendering is the limit; the encoder keeps up, so encoder settings will not make this render faster."));
            }
        }
    } catch (const std::exception& e) {
        log.line(std::string("Unexpected error while stopping the recorder: ") + e.what());
    }
    release(*this);
    dropState(this);
}

std::vector<std::string> Recorder::getAvailableCodecs() {
    std::vector<std::string> names;
    void* it = nullptr;
    while (const AVCodec* c = av_codec_iterate(&it))
        if (av_codec_is_encoder(c) && c->type == AVMEDIA_TYPE_VIDEO) names.emplace_back(c->name);
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

END_FFMPEG_NAMESPACE_V
