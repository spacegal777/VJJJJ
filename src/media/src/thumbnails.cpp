#include "vjjjj/media/thumbnails.hpp"

#include "vjjjj/core/platform.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}


#include <algorithm>

namespace vjjjj::media {
namespace {
std::string av_error(int err) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(err, buf, sizeof(buf));
    return buf;
}
} // namespace

ThumbnailCache::ThumbnailCache() {
    thread_ = std::thread([this] { worker(); });
}

ThumbnailCache::~ThumbnailCache() {
    {
        std::scoped_lock lock(mutex_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void ThumbnailCache::request(const std::string& path) {
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock() || path.empty()) return;
    if (std::find(requested_.begin(), requested_.end(), path) != requested_.end()) return;
    requested_.push_back(path);
    queue_.push_back(path);
    lock.unlock();
    cv_.notify_one();
}

void ThumbnailCache::poll(std::vector<Result>& out) {
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock() || done_.empty()) return;
    for (Result& r : done_) out.push_back(std::move(r));
    done_.clear();
}

void ThumbnailCache::worker() {
    core::platform::set_thread_name("vjjjj.thumbnails");
    for (;;) {
        std::string path;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [&] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            path = std::move(queue_.front());
            queue_.pop_front();
        }
        Result r = make(path);
        std::scoped_lock lock(mutex_);
        done_.push_back(std::move(r));
    }
}

ThumbnailCache::Result ThumbnailCache::make(const std::string& path) {
    Result r;
    r.path = path;
    AVFormatContext* fmt = nullptr;
    int err = avformat_open_input(&fmt, path.c_str(), nullptr, nullptr);
    if (err < 0) {
        r.error = "cannot open: " + av_error(err);
        return r;
    }
    AVCodecContext* ctx = nullptr;
    AVFrame* frame = av_frame_alloc();
    AVPacket* pkt = av_packet_alloc();
    SwsContext* sws = nullptr;
    do {
        if ((err = avformat_find_stream_info(fmt, nullptr)) < 0) {
            r.error = "no stream info: " + av_error(err);
            break;
        }
        const int stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
        if (stream < 0) {
            r.error = "no video stream";
            break;
        }
        AVStream* st = fmt->streams[stream];
        const AVCodec* codec = avcodec_find_decoder(st->codecpar->codec_id);
        if (!codec) {
            r.error = "unsupported codec";
            break;
        }
        ctx = avcodec_alloc_context3(codec);
        avcodec_parameters_to_context(ctx, st->codecpar);
        ctx->thread_count = 2;
        if ((err = avcodec_open2(ctx, codec, nullptr)) < 0) {
            r.error = "cannot open decoder: " + av_error(err);
            break;
        }
        if (fmt->duration > 0) {
            r.duration = static_cast<double>(fmt->duration) / AV_TIME_BASE;
            // a frame from 10% in is more representative than the (often black) first frame
            const std::int64_t target = av_rescale_q(fmt->duration / 10, AVRational{1, AV_TIME_BASE}, st->time_base);
            av_seek_frame(fmt, stream, (st->start_time != AV_NOPTS_VALUE ? st->start_time : 0) + target, AVSEEK_FLAG_BACKWARD);
        }
        bool got = false;
        for (int packets = 0; !got && packets < 2000; ++packets) {
            if (av_read_frame(fmt, pkt) < 0) {
                avcodec_send_packet(ctx, nullptr); // flush: images and short files
            } else if (pkt->stream_index != stream) {
                av_packet_unref(pkt);
                continue;
            } else {
                avcodec_send_packet(ctx, pkt);
                av_packet_unref(pkt);
            }
            if (avcodec_receive_frame(ctx, frame) == 0) got = true;
            else if (packets > 0 && fmt->pb && avio_feof(fmt->pb) && avcodec_receive_frame(ctx, frame) != 0) break;
        }
        if (!got) {
            r.error = "no frame decoded";
            break;
        }
        // scale so the frame covers kWidth x kHeight, then crop the centre (fill)
        const double src_aspect = static_cast<double>(frame->width) / std::max(1, frame->height);
        const double dst_aspect = static_cast<double>(kWidth) / kHeight;
        const int sw = src_aspect > dst_aspect ? std::max(kWidth, static_cast<int>(kHeight * src_aspect + 0.5)) : kWidth;
        const int sh = src_aspect > dst_aspect ? kHeight : std::max(kHeight, static_cast<int>(kWidth / src_aspect + 0.5));
        sws = sws_getContext(frame->width, frame->height, static_cast<AVPixelFormat>(frame->format), sw, sh, AV_PIX_FMT_RGBA, SWS_AREA,
                             nullptr, nullptr, nullptr);
        if (!sws) {
            r.error = "cannot convert pixel format";
            break;
        }
        std::vector<std::uint8_t> scaled(static_cast<std::size_t>(sw) * sh * 4);
        std::uint8_t* dst[4] = {scaled.data()};
        const int dst_pitch[4] = {sw * 4};
        sws_scale(sws, frame->data, frame->linesize, 0, frame->height, dst, dst_pitch);
        r.rgba.resize(static_cast<std::size_t>(kWidth) * kHeight * 4);
        const int ox = (sw - kWidth) / 2, oy = (sh - kHeight) / 2;
        for (int y = 0; y < kHeight; ++y) {
            std::copy_n(scaled.data() + (static_cast<std::size_t>(y + oy) * sw + ox) * 4, kWidth * 4,
                        r.rgba.data() + static_cast<std::size_t>(y) * kWidth * 4);
        }
        for (std::size_t i = 3; i < r.rgba.size(); i += 4) r.rgba[i] = 255;
        r.ok = true;
    } while (false);
    sws_freeContext(sws);
    av_packet_free(&pkt);
    av_frame_free(&frame);
    avcodec_free_context(&ctx);
    avformat_close_input(&fmt);
    return r;
}

} // namespace vjjjj::media
