// ffmpeg::AudioMixer: puts audio into a finished video file as AAC (video packets are copied, not re-encoded).
//   mixVideoRaw   interleaved stereo float samples -> AAC 44.1 kHz stereo -> mp4
//   mixVideoAudio any audio file (wav, mp3, ogg, flac, m4a ...) -> decoded here -> same path
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

extern "C" {
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
}

#include "audio_mixer.hpp"
#include "config.hpp"
#include "ffmpeg_util.hpp"
#include "audio_stats.hpp"
#include "render_log.hpp"
#include "sysinfo.hpp"

BEGIN_FFMPEG_NAMESPACE_V

namespace {
using ffmpeg::utils::getErrorString;
using ffmpeg::utils::sfmt;
constexpr int kRate = 44100;                       // every player takes AAC at 44.1 kHz
constexpr int kFrame = 1024;                       // AAC-LC frame
constexpr int kMinRate = 8000, kMaxRate = 192000;  // plausible capture rates; anything else is not stretched
constexpr size_t kTrimSlack = kRate / 20;          // 50 ms: a capture one video frame longer than the video is not "too long"

template <auto F> struct Del { template <class T> void operator()(T* p) const { F(p); } };
void closeIn(AVFormatContext* c) { avformat_close_input(&c); }
void freeOut(AVFormatContext* c) {
    if (!c) return;
    if (c->pb && !(c->oformat->flags & AVFMT_NOFILE)) avio_closep(&c->pb);
    avformat_free_context(c);
}
void freeCodec(AVCodecContext* c) { avcodec_free_context(&c); }
void freeFrame(AVFrame* f) { av_frame_free(&f); }
void freePacket(AVPacket* p) { av_packet_free(&p); }
void freeSwr(SwrContext* s) { swr_free(&s); }
using InFmt = std::unique_ptr<AVFormatContext, Del<closeIn>>;
using OutFmt = std::unique_ptr<AVFormatContext, Del<freeOut>>;
using Codec = std::unique_ptr<AVCodecContext, Del<freeCodec>>;
using Frame = std::unique_ptr<AVFrame, Del<freeFrame>>;
using Packet = std::unique_ptr<AVPacket, Del<freePacket>>;
using Swr = std::unique_ptr<SwrContext, Del<freeSwr>>;

// A failed mux must not leave a half-written mp4 next to the video (a recorder would take it for the result). Declared before the
// output context, so the file is already closed when this runs. Regular files only: never a device or a directory.
struct PartialOutput {
    const std::filesystem::path& out;
    const std::filesystem::path& video;
    bool armed = false;
    ~PartialOutput() {
        std::error_code ec;
        if (armed && std::filesystem::is_regular_file(out, ec) && !std::filesystem::equivalent(out, video, ec)) std::filesystem::remove(out, ec);
    }
};

geode::Result<> openInput(InFmt& out, const std::filesystem::path& p) {
    AVFormatContext* c = nullptr;
    if (int r = avformat_open_input(&c, ffmpeg::utils::pathToUtf8(p).c_str(), nullptr, nullptr); r < 0)
        return geode::Err("Could not open file " + p.filename().string() + ": " + getErrorString(r));
    out.reset(c);
    if (int r = avformat_find_stream_info(c, nullptr); r < 0) return geode::Err("Error finding stream information: " + getErrorString(r));
    return geode::Ok();
}

double seconds(const AVFormatContext* c) { return c->duration > 0 ? static_cast<double>(c->duration) / AV_TIME_BASE : 0.0; }
double videoSeconds(const std::filesystem::path& video) { InFmt in; return openInput(in, video).isOk() ? seconds(in.get()) : 0.0; }

// Stereo float at `from` Hz -> stereo float at 44.1 kHz. Same rate = no copy (a 10 min capture is ~230 MB).
geode::Result<> toOutputRate(std::span<const float> in, int from, std::vector<float>& owned, std::span<const float>& view) {
    if (from == kRate) { view = in; return geode::Ok(); }
    AVChannelLayout st;
    av_channel_layout_default(&st, 2);
    SwrContext* raw = nullptr;
    if (int r = swr_alloc_set_opts2(&raw, &st, AV_SAMPLE_FMT_FLT, kRate, &st, AV_SAMPLE_FMT_FLT, from, 0, nullptr); r < 0)
        return geode::Err("Failed to set up swr context: " + getErrorString(r));
    Swr swr(raw);
    if (int r = swr_init(swr.get()); r < 0) return geode::Err("Failed to initialize swr context: " + getErrorString(r));
    const int64_t inFrames = static_cast<int64_t>(in.size() / 2);
    const int64_t cap = av_rescale_rnd(inFrames, kRate, from, AV_ROUND_UP) + 4096;
    owned.resize(static_cast<size_t>(cap) * 2);
    const uint8_t* ip = reinterpret_cast<const uint8_t*>(in.data());
    uint8_t* op = reinterpret_cast<uint8_t*>(owned.data());
    int n = swr_convert(swr.get(), &op, static_cast<int>(cap), &ip, static_cast<int>(inFrames));
    if (n < 0) return geode::Err("Failed to convert audio: " + getErrorString(n));
    op = reinterpret_cast<uint8_t*>(owned.data() + static_cast<size_t>(n) * 2);
    // swr keeps a damn tail of samples inside. Skip this flush and every resampled capture comes out a few ms short.
    int tail = swr_convert(swr.get(), &op, static_cast<int>(cap - n), nullptr, 0);
    if (tail < 0) return geode::Err("Failed to flush resampler: " + getErrorString(tail));
    owned.resize(static_cast<size_t>(n + tail) * 2);
    view = owned;
    return geode::Ok();
}

// Any audio file -> stereo float at the file's own rate (`rate`). Decoder and resampler are flushed at the end.
geode::Result<> decodeFile(const std::filesystem::path& file, std::vector<float>& pcm, int& rate) {
    InFmt in;
    if (auto r = openInput(in, file); r.isErr()) return r;
    const int aIdx = av_find_best_stream(in.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (aIdx < 0) return geode::Err("No audio stream found");
    const AVCodec* dec = avcodec_find_decoder(in->streams[aIdx]->codecpar->codec_id);
    if (!dec) return geode::Err("Decoder not found");
    Codec dc(avcodec_alloc_context3(dec));
    if (!dc) return geode::Err("Failed to allocate codec context");
    // Parameters FIRST, open SECOND. v2.0.0 had them the other way round, so every single WAV died with EINVAL. Shit order, zero audio.
    if (int r = avcodec_parameters_to_context(dc.get(), in->streams[aIdx]->codecpar); r < 0) return geode::Err("Failed to copy codec parameters to codec context: " + getErrorString(r));
    if (int r = avcodec_open2(dc.get(), dec, nullptr); r < 0) return geode::Err("Failed to open codec: " + getErrorString(r));
    if (dc->ch_layout.nb_channels == 0) av_channel_layout_default(&dc->ch_layout, 2);
    rate = dc->sample_rate > 0 ? dc->sample_rate : kRate;

    AVChannelLayout st;
    av_channel_layout_default(&st, 2);
    SwrContext* raw = nullptr; // decoded audio -> stereo float, same rate: this only fixes layout and sample format
    if (int r = swr_alloc_set_opts2(&raw, &st, AV_SAMPLE_FMT_FLT, rate, &dc->ch_layout, dc->sample_fmt, rate, 0, nullptr); r < 0) return geode::Err("Failed to set up swr context: " + getErrorString(r));
    Swr swr(raw);
    if (int r = swr_init(swr.get()); r < 0) return geode::Err("Failed to initialize swr context: " + getErrorString(r));

    std::vector<float> tmp;
    Frame fr(av_frame_alloc());
    Packet pkt(av_packet_alloc());
    if (!fr || !pkt) return geode::Err("Failed to allocate codec context");
    auto convert = [&](const AVFrame* f) -> geode::Result<> { // f == nullptr flushes the resampler
        const int inN = f ? f->nb_samples : 0;
        const int cap = swr_get_out_samples(swr.get(), inN) + 1024;
        tmp.resize(static_cast<size_t>(cap) * 2);
        uint8_t* op = reinterpret_cast<uint8_t*>(tmp.data());
        const int n = swr_convert(swr.get(), &op, cap, f ? const_cast<const uint8_t**>(f->extended_data) : nullptr, inN);
        if (n < 0) return geode::Err("Failed to convert audio frame: " + getErrorString(n));
        pcm.insert(pcm.end(), tmp.begin(), tmp.begin() + static_cast<size_t>(n) * 2);
        return geode::Ok();
    };
    auto receive = [&]() -> geode::Result<> {
        while (avcodec_receive_frame(dc.get(), fr.get()) == 0) {
            auto r = convert(fr.get());
            av_frame_unref(fr.get());
            if (r.isErr()) return r;
        }
        return geode::Ok();
    };
    while (av_read_frame(in.get(), pkt.get()) >= 0) {
        if (pkt->stream_index == aIdx && avcodec_send_packet(dc.get(), pkt.get()) >= 0)
            if (auto r = receive(); r.isErr()) return r;
        av_packet_unref(pkt.get());
    }
    avcodec_send_packet(dc.get(), nullptr);
    if (auto r = receive(); r.isErr()) return r;
    for (int guard = 0; guard < 64; ++guard) { // swr may hold more than one buffer of delay
        const size_t before = pcm.size();
        if (auto r = convert(nullptr); r.isErr()) return r;
        if (pcm.size() == before) break;
    }
    if (pcm.size() < 2) return geode::Err("The audio file has no samples");
    return geode::Ok();
}

// Stream copy of `src` into `dst` with the moov atom in front. Plain packet copy: no decoding, the sound cannot change.
bool remuxFaststart(const std::filesystem::path& src, const std::filesystem::path& dst, std::string& err) {
    InFmt in;
    if (auto r = openInput(in, src); r.isErr()) { err = r.unwrapErr(); return false; }
    const auto dstPath = ffmpeg::utils::pathToUtf8(dst);
    AVFormatContext* o = nullptr;
    if (int r = avformat_alloc_output_context2(&o, nullptr, "mp4", dstPath.c_str()); r < 0) { err = getErrorString(r); return false; }
    OutFmt out(o);
    std::vector<int> map(in->nb_streams, -1);
    for (unsigned i = 0; i < in->nb_streams; ++i) {
        const auto type = in->streams[i]->codecpar->codec_type;
        if (type != AVMEDIA_TYPE_VIDEO && type != AVMEDIA_TYPE_AUDIO) continue;
        AVStream* os = avformat_new_stream(o, nullptr);
        if (!os) { err = "no stream"; return false; }
        avcodec_parameters_copy(os->codecpar, in->streams[i]->codecpar);
        os->codecpar->codec_tag = 0;
        os->time_base = in->streams[i]->time_base;
        os->avg_frame_rate = in->streams[i]->avg_frame_rate;
        map[i] = os->index;
    }
    if (int r = avio_open(&o->pb, dstPath.c_str(), AVIO_FLAG_WRITE); r < 0) { err = "open: " + getErrorString(r); return false; }
    AVDictionary* opts = nullptr;
    av_dict_set(&opts, "movflags", "+faststart", 0);
    const int hr = avformat_write_header(o, &opts);
    av_dict_free(&opts);
    if (hr < 0) { err = "header: " + getErrorString(hr); return false; }
    Packet pkt(av_packet_alloc());
    if (!pkt) { err = "no packet"; return false; }
    int rr;
    while ((rr = av_read_frame(in.get(), pkt.get())) >= 0) {
        const int idx = map[pkt->stream_index];
        if (idx < 0) { av_packet_unref(pkt.get()); continue; }
        av_packet_rescale_ts(pkt.get(), in->streams[pkt->stream_index]->time_base, o->streams[idx]->time_base);
        pkt->stream_index = idx;
        pkt->pos = -1;
        if (int r = av_interleaved_write_frame(o, pkt.get()); r < 0) { err = "write: " + getErrorString(r); return false; }
    }
    if (rr != AVERROR_EOF) { err = "read: " + getErrorString(rr); return false; }
    if (int r = av_write_trailer(o); r < 0) { err = "trailer: " + getErrorString(r); return false; }
    avio_closep(&o->pb);
    return true;
}

// +faststart (moov in front), as an optional step AFTER the file with the sound is complete. It works on a copy that replaces the file only
// when it checks out, so a failure, or even a kill in the middle, leaves the finished file as it was. Never returns an error.
void fastStart(const std::filesystem::path& file) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(file, ec);
    if (ec) return;
    const auto space = std::filesystem::space(file.parent_path(), ec);
    if (const char* why = config::fastStartSkipReason(size, sysinfo::availMb(), ec ? ~0ull : static_cast<unsigned long long>(space.available))) {
        RenderLog::get().line(sfmt("fast start skipped (%s): the file is complete and plays with sound as it is", why));
        return;
    }
    auto tmp = file; tmp += ".faststart.tmp";
    std::filesystem::remove(tmp, ec);
    RenderLog::get().line(sfmt("fast start: rewriting a copy (%llu MB). The finished file stays untouched until the copy is checked", static_cast<unsigned long long>(size >> 20)));
    std::string err;
    const bool ok = remuxFaststart(file, tmp, err);
    const double a = videoSeconds(file), b = ok ? videoSeconds(tmp) : 0.0;
    if (ok && std::abs(a - b) < 0.05 && std::filesystem::file_size(tmp, ec) > 0) {
        std::filesystem::rename(tmp, file, ec);
        RenderLog::get().line(ec ? "fast start: could not replace the file (" + ec.message() + "), kept the original" : "fast start: done");
    } else {
        RenderLog::get().line("fast start failed (" + (ok ? sfmt("length %.3f s != %.3f s", b, a) : err) + "): kept the original, it is complete");
    }
    std::filesystem::remove(tmp, ec);
}

// What the caller of mux() decided about the speed, for the SYNC REPORT. fileSource: the audio is a file (a whole song is normal there,
// so audio longer than the video is no sign of trouble); false = a capture that should cover exactly the video.
struct Plan { bool fileSource; std::string how; };

// Core: `video`'s packets + `stereo` (interleaved float sampled at `fromRate`) -> `out`.
geode::Result<> mux(const std::filesystem::path& video, std::span<const float> stereo, int fromRate, const std::filesystem::path& out, const config::Values& cfg, const Plan& plan) {
    InFmt in;
    if (auto r = openInput(in, video); r.isErr()) return r;
    const int vIdx = av_find_best_stream(in.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (vIdx < 0) return geode::Err("Could not find a valid video stream.");
    AVStream* inV = in->streams[vIdx];

    std::vector<float> owned;
    std::span<const float> pcm;
    if (auto r = toOutputRate(stereo, fromRate, owned, pcm); r.isErr()) return r;

    // Refuse early when the disk cannot take the result: a half-written file is worse than a clear message.
    std::error_code fsErr;
    const auto videoBytes = std::filesystem::file_size(video, fsErr);
    const auto free = std::filesystem::space(out.parent_path(), fsErr);
    const uint64_t need = static_cast<uint64_t>(videoBytes) + static_cast<uint64_t>(pcm.size() / 2.0 / kRate * cfg.audioBitrateKbps * 125.0) + ffmpeg::utils::kMuxSpaceMargin;
    if (!fsErr && free.available < need)
        return geode::Err("Not enough free space: about " + std::to_string(need >> 20) + " MB are needed, only " + std::to_string(free.available >> 20) + " MB are free.");

    PartialOutput part{out, video};
    AVFormatContext* oc = nullptr;
    const auto outPath = ffmpeg::utils::pathToUtf8(out);
    if (int r = avformat_alloc_output_context2(&oc, nullptr, "mp4", outPath.c_str()); r < 0) return geode::Err("Could not create output context: " + getErrorString(r));
    OutFmt of(oc);

    AVStream* vs = avformat_new_stream(oc, nullptr);
    if (!vs) return geode::Err("Failed to create video stream.");
    avcodec_parameters_copy(vs->codecpar, inV->codecpar);
    vs->codecpar->codec_tag = 0; // let the mp4 muxer pick its own tag
    vs->time_base = inV->time_base;
    vs->avg_frame_rate = inV->avg_frame_rate;

    const AVCodec* enc = avcodec_find_encoder(AV_CODEC_ID_AAC);
    if (!enc) return geode::Err("AAC encoder not found");
    Codec ec(avcodec_alloc_context3(enc));
    ec->sample_rate = kRate;
    ec->sample_fmt = AV_SAMPLE_FMT_FLTP; // the only format the native AAC encoder takes
    ec->bit_rate = std::clamp(cfg.audioBitrateKbps, 32, 512) * 1000;
    ec->time_base = {1, kRate};
    av_channel_layout_default(&ec->ch_layout, 2);
    // v2.0.0 forgot this flag AND the parameters copy below: the mp4 got an AAC track with no AudioSpecificConfig, which
    // every Android player rejects ("Source Error"). The bug that started this whole fucking mod.
    if (oc->oformat->flags & AVFMT_GLOBALHEADER) ec->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (int r = avcodec_open2(ec.get(), enc, nullptr); r < 0) return geode::Err("Could not open encoder: " + getErrorString(r));

    AVStream* as = avformat_new_stream(oc, nullptr);
    if (!as) return geode::Err("Failed to create audio stream.");
    if (int r = avcodec_parameters_from_context(as->codecpar, ec.get()); r < 0) return geode::Err("Could not copy encoder parameters: " + getErrorString(r));
    as->time_base = ec->time_base;

    if (!(oc->oformat->flags & AVFMT_NOFILE)) {
        if (int r = avio_open(&oc->pb, outPath.c_str(), AVIO_FLAG_WRITE); r < 0) return geode::Err("Could not open output file: " + getErrorString(r));
        part.armed = true;
    }
    if (int r = avformat_write_header(oc, nullptr); r < 0) return geode::Err("Could not write header to output file: " + getErrorString(r));

    // apkt: drainPackets unrefs the packet it is given, so the audio encoder cannot share `pkt` while a video packet is in flight.
    Packet pkt(av_packet_alloc()), apkt(av_packet_alloc());
    Frame fr(av_frame_alloc());
    if (!pkt || !apkt || !fr) return geode::Err("Failed to allocate audio packet.");

    // Other apps (or a cache that grows) can eat the free space while this runs: stop with a clear message, keep the video.
    auto spaceLeft = [&]() -> geode::Result<> {
        const auto f = ffmpeg::utils::freeBytes(out);
        if (f && *f < ffmpeg::utils::kMuxSpaceMargin)
            return geode::Err("The storage became full while the sound was being added (" + std::to_string(*f >> 20) + " MB free). The video stays without sound.");
        return geode::Ok();
    };
    fr->format = AV_SAMPLE_FMT_FLTP;
    fr->sample_rate = kRate;
    av_channel_layout_copy(&fr->ch_layout, &ec->ch_layout);
    fr->nb_samples = kFrame;
    if (int r = av_frame_get_buffer(fr.get(), 0); r < 0) return geode::Err("Could not allocate audio buffer: " + getErrorString(r));

    // Length of the audio in the file. Where the video ends the audio ends too: longer audio is cut (like ffmpeg's -shortest: a whole song
    // on a short render would play on after the picture is gone), shorter audio is padded with silence. Speed was settled by the caller
    // and is bounded (config.hpp), so what is left over here is a plain tail, never a drift.
    const size_t srcTotal = pcm.size() / 2;
    size_t outTotal = srcTotal;
    const double vSec = seconds(in.get()), aSec = static_cast<double>(srcTotal) / kRate;
    if (cfg.audioTrim && vSec > 0) {
        const size_t vSamples = static_cast<size_t>(vSec * kRate);
        if (srcTotal > vSamples + kTrimSlack) outTotal = vSamples + kTrimSlack;
        else if (srcTotal < vSamples) outTotal = vSamples;
    }
    const double bound = config::maxFitSeconds(cfg, vSec), diff = aSec - vSec;
    const bool mismatch = vSec > 0 && (plan.fileSource ? diff < -bound : std::abs(diff) > bound);
    config::setLastSync({vSec, aSec, mismatch});
    RenderLog::get().line(sfmt("SYNC REPORT: video %.3f s | audio %.3f s | difference %+.0f ms | %s | %s", vSec, aSec, diff * 1000.0, plan.how.c_str(),
                               mismatch ? "MISMATCH: the audio was NOT stretched to hide it; the recorder probably skipped frames or captured audio out of step (heavy level?)"
                                        : (std::abs(diff) <= bound ? "OK" : "audio longer than the video, cut at its end")));
    if (outTotal < srcTotal) RenderLog::get().line(sfmt("audio is %.3f s longer than the video: cut at the end of the video", (srcTotal - outTotal) / static_cast<double>(kRate)));
    if (outTotal > srcTotal) RenderLog::get().line(sfmt("audio is %.3f s shorter than the video: silence added at the end", (outTotal - srcTotal) / static_cast<double>(kRate)));
    RenderLog::get().line(soundMap(pcm.subspan(0, srcTotal * 2), kRate));
    // Sync offset: the output keeps its length; delaying pads the start with silence, advancing drops the start.
    const int64_t shift = static_cast<int64_t>(cfg.audioOffsetMs) * kRate / 1000;
    if (shift != 0) RenderLog::get().line(sfmt("audio offset %+d ms: the audio is moved %s", cfg.audioOffsetMs, shift > 0 ? "later (silence added at the start)" : "earlier (the start of the audio is dropped)"));
    auto at = [&](int64_t i, int ch) { const int64_t src = i - shift; return src < 0 || src >= static_cast<int64_t>(srcTotal) ? 0.f : pcm[static_cast<size_t>(src) * 2 + ch]; };
    auto push = [&](AVFrame* f) -> geode::Result<> { // one frame (nullptr = flush) into the encoder, then whatever it produced into the file
        if (int r = avcodec_send_frame(ec.get(), f); r < 0) return geode::Err("Could not send audio frame to encoder: " + getErrorString(r));
        return ffmpeg::utils::drainPackets(ec.get(), as, oc, apkt.get());
    };
    // Audio and video go into the file TOGETHER, in time order. Writing all video first and the audio after it (v2.0 - v2.4.0) put every audio
    // packet at the very end of the mp4, hundreds of MB away from the video it belongs to. ffmpeg's own CLI interleaves, and so must this:
    // Android players (MIUI, One UI, MediaPlayer on FUSE storage) give up on a track that sits that far from the picture and play it silent.
    int64_t pts = 0;
    unsigned frames = 0;
    size_t pos = 0;
    auto pumpAudio = [&](size_t until) -> geode::Result<> { // encodes the audio up to sample `until`; SIZE_MAX = all of it
        for (const size_t end = std::min(outTotal, until); pos < end;) {
            if ((frames++ & 63) == 0)
                if (auto r = spaceLeft(); r.isErr()) return r;
            const int n = static_cast<int>(std::min<size_t>(kFrame, outTotal - pos));
            if (int r = av_frame_make_writable(fr.get()); r < 0) return geode::Err("Could not allocate audio buffer: " + getErrorString(r));
            fr->nb_samples = n;
            fr->pts = pts;
            auto* l = reinterpret_cast<float*>(fr->data[0]);
            auto* rr = reinterpret_cast<float*>(fr->data[1]);
            for (int i = 0; i < n; ++i) { // clamp: samples past full scale clip hard inside the encoder; NaN becomes silence
                const float a = at(static_cast<int64_t>(pos) + i, 0), b = at(static_cast<int64_t>(pos) + i, 1);
                l[i] = std::isfinite(a) ? std::clamp(a, -1.f, 1.f) : 0.f;
                rr[i] = std::isfinite(b) ? std::clamp(b, -1.f, 1.f) : 0.f;
            }
            if (auto r = push(fr.get()); r.isErr()) return r;
            pos += n; pts += n;
        }
        return geode::Ok();
    };
    unsigned copied = 0;
    while (av_read_frame(in.get(), pkt.get()) >= 0) { // video: copied as is, with the audio that belongs before it written first
        if (pkt->stream_index == vIdx) {
            if ((copied++ & 255) == 0)
                if (auto r = spaceLeft(); r.isErr()) return r;
            const int64_t t = pkt->dts != AV_NOPTS_VALUE ? pkt->dts : pkt->pts;
            if (t > 0)
                if (auto r = pumpAudio(static_cast<size_t>(av_rescale_q(t, inV->time_base, AVRational{1, kRate}))); r.isErr()) return r;
            av_packet_rescale_ts(pkt.get(), inV->time_base, vs->time_base);
            pkt->stream_index = vs->index;
            if (int r = av_interleaved_write_frame(oc, pkt.get()); r < 0) return geode::Err("Could not write video packet: " + getErrorString(r));
        }
        av_packet_unref(pkt.get());
    }
    if (auto r = pumpAudio(SIZE_MAX); r.isErr()) return r; // what is left after the last video packet
    if (auto r = push(nullptr); r.isErr()) return r; // v2.0.0 never flushed the encoder: the last frames of every render were lost

    if (int r = av_write_trailer(oc); r < 0) return geode::Err("Could not finalize output file: " + getErrorString(r));
    if (!(oc->oformat->flags & AVFMT_NOFILE)) avio_closep(&oc->pb);
    part.armed = false; // finished: the file is the result
    if (cfg.faststart) fastStart(out);
    return geode::Ok();
}
} // namespace

geode::Result<> AudioMixer::mixVideoRaw(const std::filesystem::path& videoFile, std::span<float> raw, const std::filesystem::path& outputMp4File) {
    return ffmpeg::utils::guarded("mixing audio", [&]() -> geode::Result<> {
        if (raw.size() < 2) return geode::Err("No audio samples to mix");
        const auto cfg = config::get();
        // The sample rate is not part of this call, so it is derived from the buffer length like in v2.0.0 (Echo and others depend on
        // that). Since v2.3.0 the derivation is bounded: see config::pickCaptureRate. Without it a capture that was longer than the
        // video was played faster and a heavy level drifted in the middle.
        const double videoSec = videoSeconds(videoFile);
        int rate = kRate;
        std::string how = "speed never changed (setting)";
        if (cfg.syncFit && videoSec > 0) {
            const auto pick = config::pickCaptureRate(static_cast<double>(raw.size()) * 0.5 / videoSec, videoSec, config::maxFitSeconds(cfg, videoSec), config::learnedRate());
            if (pick.rate > kMinRate && pick.rate < kMaxRate) { rate = pick.rate; how = pick.how; if (pick.learn) config::learnedRate() = pick.learn; }
            else how = "capture rate out of range, 44100 assumed";
        }
        RenderLog::get().line(sfmt("mixVideoRaw: %zu stereo frames = %.3f s at 44100 Hz; video %.3f s -> sample rate taken as %d Hz (%s), sync offset %d ms, %d kbps",
                                   raw.size() / 2, raw.size() / 2.0 / kRate, videoSec, rate, how.c_str(), cfg.audioOffsetMs, cfg.audioBitrateKbps));
        return mux(videoFile, raw, rate, outputMp4File, cfg, {false, how});
    });
}

geode::Result<> AudioMixer::mixVideoAudio(const std::filesystem::path& videoFile, const std::filesystem::path& audioFile, const std::filesystem::path& outputMp4File) {
    return ffmpeg::utils::guarded("mixing audio", [&]() -> geode::Result<> {
        const auto cfg = config::get();
        std::vector<float> pcm;
        int fileRate = kRate;
        if (auto r = decodeFile(audioFile, pcm, fileRate); r.isErr()) return r;

        // The file's real rate is known here, so nothing has to be guessed: the audio is only fitted when it is within the bounded
        // difference of the video (config.hpp). A whole song that is a few percent longer than the level is cut, never squeezed.
        const double videoSec = videoSeconds(videoFile), audioSec = static_cast<double>(pcm.size() / 2) / fileRate;
        const bool fit = cfg.syncFit && videoSec > 0 && std::abs(audioSec - videoSec) <= config::maxFitSeconds(cfg, videoSec);
        const int rate = fit ? static_cast<int>(static_cast<double>(pcm.size() / 2) / videoSec + 0.5) : fileRate;
        const char* how = fit ? "fitted to the video" : (cfg.syncFit ? "not stretched (more than the bounded difference)" : "not stretched (setting)");
        RenderLog::get().line(sfmt("mixVideoAudio: audio %.3f s (%d Hz) vs video %.3f s (%+.2f%%) -> %s, sync offset %d ms, %d kbps", audioSec, fileRate, videoSec,
                                   videoSec > 0 ? (audioSec / videoSec - 1.0) * 100.0 : 0.0, how, cfg.audioOffsetMs, cfg.audioBitrateKbps));
        return mux(videoFile, pcm, rate, outputMp4File, cfg, {true, how});
    });
}

END_FFMPEG_NAMESPACE_V
