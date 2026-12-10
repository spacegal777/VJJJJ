#include "vjjjj/media/video_encoder.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}


#include <chrono>

namespace vjjjj::media {
namespace {
std::string av_error(int err) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(err, buf, sizeof(buf));
    return buf;
}
} // namespace

VideoEncoder::VideoEncoder(EncoderConfig cfg) : cfg_(std::move(cfg)) {
    for (auto& b : slot_busy_) b.store(false);
    thread_ = std::thread([this] { thread_main(); });
}

VideoEncoder::~VideoEncoder() {
    request_stop();
    if (thread_.joinable()) thread_.join();
}

void VideoEncoder::attach_buffers(const std::array<const std::uint8_t*, kSlots>& slots, std::uint32_t pitch,
                                  std::function<std::uint64_t()> gpu_completed) {
    slots_ = slots;
    pitch_ = pitch;
    gpu_completed_ = std::move(gpu_completed);
    attached_.store(true, std::memory_order_release);
}

int VideoEncoder::acquire_slot() {
    if (state() != State::Running || !attached_.load(std::memory_order_acquire)) return -1;
    for (int i = 0; i < kSlots; ++i) {
        bool expected = false;
        if (slot_busy_[i].compare_exchange_strong(expected, true, std::memory_order_acq_rel)) return i;
    }
    dropped_.fetch_add(1, std::memory_order_relaxed);
    return -1;
}

void VideoEncoder::submit(int slot, std::int64_t frame_index, std::uint64_t fence_value) {
    if (!jobs_.try_push({slot, frame_index, fence_value})) {
        slot_busy_[slot].store(false, std::memory_order_release);
        dropped_.fetch_add(1, std::memory_order_relaxed);
    }
}

void VideoEncoder::thread_main() {
    core::platform::set_thread_name("vjjjj.encode");
    AVFormatContext* fmt = nullptr;
    AVCodecContext* ctx = nullptr;
    AVStream* stream = nullptr;
    SwsContext* sws = nullptr;
    AVFrame* frame = av_frame_alloc();
    AVPacket* pkt = av_packet_alloc();
    bool header_written = false;

    auto fail = [&](std::string msg) {
        error_ = std::move(msg);
        VJ_LOG_ERROR("recorder: {}", error_);
        state_.store(State::Failed, std::memory_order_release);
    };

    auto drain_packets = [&]() -> bool {
        for (;;) {
            const int err = avcodec_receive_packet(ctx, pkt);
            if (err == AVERROR(EAGAIN) || err == AVERROR_EOF) return true;
            if (err < 0) {
                fail("encode error: " + av_error(err));
                return false;
            }
            av_packet_rescale_ts(pkt, ctx->time_base, stream->time_base);
            pkt->stream_index = stream->index;
            av_interleaved_write_frame(fmt, pkt);
        }
    };

    [&] {
        int err = avformat_alloc_output_context2(&fmt, nullptr, nullptr, cfg_.path.c_str());
        if (err < 0 || !fmt) return fail("unknown container for '" + cfg_.path + "'");

        // Hardware encoders first (LGPL build has no libx264, see ADR-006).
        struct Candidate {
            const char* name;
            AVPixelFormat pix;
        };
        const Candidate candidates[] = {{"h264_nvenc", AV_PIX_FMT_NV12},
                                        {"hevc_nvenc", AV_PIX_FMT_NV12},
                                        {"h264_amf", AV_PIX_FMT_NV12},
                                        {"h264_qsv", AV_PIX_FMT_NV12},
                                        {"h264_videotoolbox", AV_PIX_FMT_NV12}, // macOS
                                        {"mpeg4", AV_PIX_FMT_YUV420P}};
        std::string tried;
        for (const Candidate& c : candidates) {
            const AVCodec* codec = avcodec_find_encoder_by_name(c.name);
            if (!codec) continue;
            ctx = avcodec_alloc_context3(codec);
            ctx->width = cfg_.width & ~1;
            ctx->height = cfg_.height & ~1;
            ctx->time_base = AVRational{1, cfg_.fps};
            ctx->framerate = AVRational{cfg_.fps, 1};
            ctx->pix_fmt = c.pix;
            ctx->bit_rate = static_cast<std::int64_t>(cfg_.bitrate_kbps) * 1000;
            ctx->gop_size = cfg_.fps;
            ctx->max_b_frames = 0;
            if (fmt->oformat->flags & AVFMT_GLOBALHEADER) ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
            if (std::string_view(c.name).ends_with("nvenc")) {
                av_opt_set(ctx->priv_data, "preset", "p4", 0);
                av_opt_set(ctx->priv_data, "rc", "vbr", 0);
            }
            if ((err = avcodec_open2(ctx, codec, nullptr)) == 0) {
                codec_ = c.name;
                break;
            }
            tried += std::string(c.name) + " (" + av_error(err) + ") ";
            avcodec_free_context(&ctx);
        }
        if (!ctx) return fail("no usable video encoder: " + tried);

        stream = avformat_new_stream(fmt, nullptr);
        avcodec_parameters_from_context(stream->codecpar, ctx);
        stream->time_base = ctx->time_base;
        if (!(fmt->oformat->flags & AVFMT_NOFILE)) {
            if ((err = avio_open(&fmt->pb, cfg_.path.c_str(), AVIO_FLAG_WRITE)) < 0) {
                return fail("cannot create '" + cfg_.path + "': " + av_error(err));
            }
        }
        if ((err = avformat_write_header(fmt, nullptr)) < 0) return fail("cannot write header: " + av_error(err));
        header_written = true;

        frame->format = ctx->pix_fmt;
        frame->width = ctx->width;
        frame->height = ctx->height;
        if ((err = av_frame_get_buffer(frame, 0)) < 0) return fail("frame alloc failed");
        sws = sws_getContext(cfg_.width, cfg_.height, AV_PIX_FMT_RGBA, ctx->width, ctx->height, ctx->pix_fmt,
                             SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!sws) return fail("cannot create colour converter");

        VJ_LOG_INFO("recorder: {} -> '{}' {}x{} @ {} fps", codec_, cfg_.path, ctx->width, ctx->height, cfg_.fps);
        state_.store(State::Running, std::memory_order_release);

        std::int64_t last_index = -1;
        for (;;) {
            auto job = jobs_.try_pop();
            if (!job) {
                if (stop_.load(std::memory_order_acquire)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            while (gpu_completed_() < job->fence) {
                std::this_thread::sleep_for(std::chrono::microseconds(500));
            }
            if (job->index > last_index) {
                av_frame_make_writable(frame);
                const std::uint8_t* src[4] = {slots_[job->slot], nullptr, nullptr, nullptr};
                const int src_pitch[4] = {static_cast<int>(pitch_), 0, 0, 0};
                sws_scale(sws, src, src_pitch, 0, cfg_.height, frame->data, frame->linesize);
                frame->pts = job->index;
                last_index = job->index;
                if ((err = avcodec_send_frame(ctx, frame)) < 0) {
                    slot_busy_[job->slot].store(false, std::memory_order_release);
                    return fail("send frame failed: " + av_error(err));
                }
                written_.fetch_add(1, std::memory_order_relaxed);
                if (!drain_packets()) return;
            }
            slot_busy_[job->slot].store(false, std::memory_order_release);
        }
        avcodec_send_frame(ctx, nullptr);
        drain_packets();
    }();

    if (header_written) av_write_trailer(fmt);
    if (fmt && !(fmt->oformat->flags & AVFMT_NOFILE) && fmt->pb) avio_closep(&fmt->pb);
    sws_freeContext(sws);
    av_packet_free(&pkt);
    av_frame_free(&frame);
    avcodec_free_context(&ctx);
    avformat_free_context(fmt);
    if (state_.load() != State::Failed) {
        state_.store(State::Finished, std::memory_order_release);
        VJ_LOG_INFO("recorder: finished '{}' ({} frames, {} dropped)", cfg_.path, written_.load(), dropped_.load());
    }
    finished_.store(true, std::memory_order_release);
}

} // namespace vjjjj::media
