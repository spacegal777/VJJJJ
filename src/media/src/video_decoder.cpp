#include "vjjjj/media/video_decoder.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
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

void nap() {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

} // namespace

VideoDecoder::VideoDecoder(std::string path_utf8) : path_(std::move(path_utf8)) {
    for (auto& s : slot_state_) s.store(Free);
    for (auto& f : slot_fence_) f.store(0);
    thread_ = std::thread([this] { thread_main(); });
}

VideoDecoder::~VideoDecoder() {
    request_stop();
    if (thread_.joinable()) thread_.join();
}

void VideoDecoder::attach_buffers(const std::array<FrameSlot, kSlots>& slots, std::function<std::uint64_t()> gpu_completed) {
    slots_ = slots;
    gpu_completed_ = std::move(gpu_completed);
    attached_.store(true, std::memory_order_release);
}

std::optional<int> VideoDecoder::pick(double t) {
    int best = -1;
    double best_pts = 0.0;
    int earliest = -1;
    double earliest_pts = 0.0;
    for (int i = 0; i < kSlots; ++i) {
        if (slot_state_[i].load(std::memory_order_acquire) != Ready) continue;
        const double pts = slot_pts_[i];
        if (earliest < 0 || pts < earliest_pts) {
            earliest = i;
            earliest_pts = pts;
        }
        if (pts <= t && (best < 0 || pts > best_pts)) {
            best = i;
            best_pts = pts;
        }
    }
    if (best < 0 && !shown_any_ && earliest >= 0) {
        best = earliest; // show the first frame immediately instead of black
        best_pts = earliest_pts;
    }
    if (best < 0) return std::nullopt;
    // Ready frames older than the chosen one will never be shown: hand them back.
    for (int i = 0; i < kSlots; ++i) {
        if (i != best && slot_state_[i].load(std::memory_order_acquire) == Ready && slot_pts_[i] < best_pts) {
            slot_state_[i].store(Free, std::memory_order_release);
        }
    }
    shown_any_ = true;
    last_shown_pts_ = best_pts;
    return best;
}

void VideoDecoder::release_after(int slot, std::uint64_t fence_value) {
    slot_fence_[slot].store(fence_value, std::memory_order_relaxed);
    slot_state_[slot].store(InUse, std::memory_order_release);
}

void VideoDecoder::thread_main() {
    core::platform::set_thread_name("vjjjj.decode");
    AVFormatContext* fmt = nullptr;
    AVCodecContext* ctx = nullptr;
    SwsContext* sws = nullptr;
    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();

    auto fail = [&](std::string msg) {
        error_ = std::move(msg);
        VJ_LOG_WARN("video '{}': {}", path_, error_);
        state_.store(State::Failed, std::memory_order_release);
    };

    [&] {
        int err = avformat_open_input(&fmt, path_.c_str(), nullptr, nullptr);
        if (err < 0) return fail("cannot open: " + av_error(err));
        if ((err = avformat_find_stream_info(fmt, nullptr)) < 0) return fail("no stream info: " + av_error(err));
        const AVCodec* codec = nullptr;
        const int stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
        if (stream < 0 || !codec) return fail("no decodable video stream");
        AVStream* st = fmt->streams[stream];
        ctx = avcodec_alloc_context3(codec);
        avcodec_parameters_to_context(ctx, st->codecpar);
        ctx->thread_count = 0; // auto
        ctx->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
        if ((err = avcodec_open2(ctx, codec, nullptr)) < 0) return fail("cannot open decoder: " + av_error(err));

        info_.width = ctx->width;
        info_.height = ctx->height;
        info_.codec = codec->name;
        const AVRational fr = av_guess_frame_rate(fmt, st, nullptr);
        info_.fps = fr.num > 0 && fr.den > 0 ? av_q2d(fr) : 0.0;
        if (st->duration != AV_NOPTS_VALUE) info_.duration = st->duration * av_q2d(st->time_base);
        else if (fmt->duration != AV_NOPTS_VALUE) info_.duration = fmt->duration / static_cast<double>(AV_TIME_BASE);
        if (info_.width <= 0 || info_.height <= 0) return fail("invalid frame size");
        VJ_LOG_INFO("video '{}': {}x{} {} {:.3f} fps {:.2f} s", path_, info_.width, info_.height, info_.codec, info_.fps, info_.duration);
        state_.store(State::WaitingForBuffers, std::memory_order_release);

        while (!attached_.load(std::memory_order_acquire)) {
            if (stop_.load(std::memory_order_acquire)) return;
            nap();
        }
        state_.store(State::Running, std::memory_order_release);

        const double tb = av_q2d(st->time_base);
        const double frame_dur = info_.fps > 0 ? 1.0 / info_.fps : 1.0 / 30.0;
        double pts_offset = 0.0;
        double last_pts = 0.0;
        std::uint64_t decoded_this_loop = 0;
        bool draining = false;

        auto acquire_slot = [&]() -> int {
            for (;;) {
                if (stop_.load(std::memory_order_acquire)) return -1;
                const std::uint64_t done = gpu_completed_();
                for (int i = 0; i < kSlots; ++i) {
                    int s = slot_state_[i].load(std::memory_order_acquire);
                    if (s == InUse && slot_fence_[i].load(std::memory_order_relaxed) <= done) {
                        slot_state_[i].store(Free, std::memory_order_release);
                        s = Free;
                    }
                    if (s == Free) {
                        slot_state_[i].store(Writing, std::memory_order_relaxed);
                        return i;
                    }
                }
                nap(); // consumer is behind or GPU still copying
            }
        };

        while (!stop_.load(std::memory_order_acquire)) {
            err = avcodec_receive_frame(ctx, frame);
            if (err == AVERROR(EAGAIN)) {
                if (draining) continue;
                err = av_read_frame(fmt, pkt);
                if (err == AVERROR_EOF) {
                    avcodec_send_packet(ctx, nullptr); // flush delayed frames
                    draining = true;
                } else if (err < 0) {
                    return fail("read error: " + av_error(err));
                } else {
                    if (pkt->stream_index == stream) avcodec_send_packet(ctx, pkt);
                    av_packet_unref(pkt);
                }
                continue;
            }
            if (err == AVERROR_EOF) {
                const bool single_image = decoded_this_loop <= 1 && frames_decoded_.load() <= 1;
                if (loop_.load(std::memory_order_relaxed) && !single_image) {
                    pts_offset = last_pts + frame_dur;
                    decoded_this_loop = 0;
                    av_seek_frame(fmt, stream, st->start_time != AV_NOPTS_VALUE ? st->start_time : 0, AVSEEK_FLAG_BACKWARD);
                    avcodec_flush_buffers(ctx);
                    draining = false;
                    continue;
                }
                state_.store(State::Ended, std::memory_order_release);
                while (!stop_.load(std::memory_order_acquire)) {
                    // Keep reclaiming slots so the consumer's last frame stays valid; nothing else to do.
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                return;
            }
            if (err < 0) return fail("decode error: " + av_error(err));

            const std::int64_t raw = frame->best_effort_timestamp != AV_NOPTS_VALUE ? frame->best_effort_timestamp : frame->pts;
            double pts = (raw != AV_NOPTS_VALUE ? raw * tb : decoded_this_loop * frame_dur);
            if (st->start_time != AV_NOPTS_VALUE) pts -= st->start_time * tb;
            pts += pts_offset;
            last_pts = pts;
            ++decoded_this_loop;
            frames_decoded_.fetch_add(1, std::memory_order_relaxed);

            // Behind playback by more than two frames: skip the colour conversion and upload.
            if (frames_decoded_.load() > 1 && pts + 2.0 * frame_dur < consumer_time_.load(std::memory_order_relaxed)) {
                frames_skipped_.fetch_add(1, std::memory_order_relaxed);
                av_frame_unref(frame);
                continue;
            }

            const int slot = acquire_slot();
            if (slot < 0) break;
            sws = sws_getCachedContext(sws, frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
                                       info_.width, info_.height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
            if (!sws) return fail("unsupported pixel format");
            std::uint8_t* dst[4] = {slots_[slot].data, nullptr, nullptr, nullptr};
            int dst_pitch[4] = {static_cast<int>(slots_[slot].pitch), 0, 0, 0};
            sws_scale(sws, frame->data, frame->linesize, 0, frame->height, dst, dst_pitch);
            av_frame_unref(frame);
            slot_pts_[slot] = pts;
            slot_state_[slot].store(Ready, std::memory_order_release);
        }
    }();

    sws_freeContext(sws);
    av_frame_free(&frame);
    av_packet_free(&pkt);
    avcodec_free_context(&ctx);
    avformat_close_input(&fmt);
    finished_.store(true, std::memory_order_release);
}

} // namespace vjjjj::media
