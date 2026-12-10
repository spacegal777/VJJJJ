#include "vjjjj/media/audio_file.hpp"

#include "vjjjj/core/log.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>

namespace vjjjj::media {
namespace {

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

std::string av_error(int err) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(err, buf, sizeof(buf));
    return buf;
}

fs::path utf8_path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

std::string tag(AVDictionary* a, AVDictionary* b, const char* key) {
    for (AVDictionary* d : {a, b}) {
        if (const AVDictionaryEntry* e = d ? av_dict_get(d, key, nullptr, 0) : nullptr; e && e->value && *e->value) return e->value;
    }
    return {};
}

// Decodes an image (bytes in memory or a file) with WIC into a size x size RGBA8 centre crop.
std::vector<std::uint8_t> decode_cover(const std::uint8_t* bytes, std::size_t n, const fs::path* file, int size) {
    std::vector<std::uint8_t> out;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    [&] {
        ComPtr<IWICImagingFactory> wic;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return;
        ComPtr<IWICBitmapDecoder> dec;
        if (file) {
            if (FAILED(wic->CreateDecoderFromFilename(file->c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) return;
        } else {
            ComPtr<IWICStream> stream;
            if (FAILED(wic->CreateStream(&stream)) ||
                FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes), static_cast<DWORD>(n))) ||
                FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec))) return;
        }
        ComPtr<IWICBitmapFrameDecode> frame;
        UINT w = 0, h = 0;
        if (FAILED(dec->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0) return;
        const UINT side = std::min(w, h);
        const WICRect crop{static_cast<INT>((w - side) / 2), static_cast<INT>((h - side) / 2), static_cast<INT>(side), static_cast<INT>(side)};
        ComPtr<IWICBitmapClipper> clip;
        ComPtr<IWICBitmapScaler> scale;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic->CreateBitmapClipper(&clip)) || FAILED(clip->Initialize(frame.Get(), &crop)) ||
            FAILED(wic->CreateBitmapScaler(&scale)) ||
            FAILED(scale->Initialize(clip.Get(), static_cast<UINT>(size), static_cast<UINT>(size), WICBitmapInterpolationModeHighQualityCubic)) ||
            FAILED(wic->CreateFormatConverter(&conv)) ||
            FAILED(conv->Initialize(scale.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return;
        std::vector<std::uint8_t> px(static_cast<std::size_t>(size) * size * 4);
        if (FAILED(conv->CopyPixels(nullptr, static_cast<UINT>(size) * 4, static_cast<UINT>(px.size()), px.data()))) return;
        out = std::move(px);
    }();
    if (SUCCEEDED(co)) CoUninitialize();
    return out;
}

std::vector<std::uint8_t> folder_cover(const fs::path& track, int size) {
    std::error_code ec;
    for (const wchar_t* name : {L"cover.jpg", L"cover.png", L"folder.jpg", L"folder.png", L"front.jpg", L"front.png"}) {
        const fs::path p = track.parent_path() / name;
        if (fs::is_regular_file(p, ec)) {
            auto px = decode_cover(nullptr, 0, &p, size);
            if (!px.empty()) return px;
        }
    }
    return {};
}

} // namespace

struct AudioFile::Impl {
    AVFormatContext* fmt = nullptr;
    AVCodecContext* codec = nullptr;
    AVPacket* packet = nullptr;
    AVFrame* frame = nullptr;
    int stream = -1;
    AudioFileInfo info;
    std::vector<float> pending; // decoded stereo frames not handed out yet
    std::size_t pending_at = 0;
    double skip_until = -1.0;   // after a seek: drop samples before this time
    std::uint64_t delivered = 0;
    double base = 0.0;          // position of the first delivered frame
    bool eof = false;

    ~Impl() {
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&codec);
        if (fmt) avformat_close_input(&fmt);
    }

    // Appends the decoded frame as stereo float. False for a sample format we cannot read.
    bool convert(const AVFrame* f) {
        const int ch = f->ch_layout.nb_channels;
        const int n = f->nb_samples;
        if (ch <= 0 || n <= 0) return true;
        const auto fmt_id = static_cast<AVSampleFormat>(f->format);
        const bool planar = av_sample_fmt_is_planar(fmt_id) != 0;
        auto at = [&](int c, int i) -> float {
            const int plane = planar ? c : 0;
            const int idx = planar ? i : i * ch + c;
            const std::uint8_t* p = f->extended_data[plane];
            switch (av_get_packed_sample_fmt(fmt_id)) {
            case AV_SAMPLE_FMT_FLT: return reinterpret_cast<const float*>(p)[idx];
            case AV_SAMPLE_FMT_DBL: return static_cast<float>(reinterpret_cast<const double*>(p)[idx]);
            case AV_SAMPLE_FMT_S16: return reinterpret_cast<const std::int16_t*>(p)[idx] / 32768.0f;
            case AV_SAMPLE_FMT_S32: return static_cast<float>(reinterpret_cast<const std::int32_t*>(p)[idx] / 2147483648.0);
            case AV_SAMPLE_FMT_U8: return (p[idx] - 128) / 128.0f;
            default: return 0.0f;
            }
        };
        switch (av_get_packed_sample_fmt(fmt_id)) {
        case AV_SAMPLE_FMT_FLT: case AV_SAMPLE_FMT_DBL: case AV_SAMPLE_FMT_S16: case AV_SAMPLE_FMT_S32: case AV_SAMPLE_FMT_U8: break;
        default: return false;
        }
        int first = 0;
        if (skip_until >= 0.0) {
            const std::int64_t ts = f->best_effort_timestamp;
            if (ts != AV_NOPTS_VALUE) {
                const double t = ts * av_q2d(fmt->streams[stream]->time_base);
                const double rate = static_cast<double>(info.sample_rate);
                if (t + n / rate <= skip_until) return true; // whole frame before the target
                first = std::clamp(static_cast<int>((skip_until - t) * rate), 0, n);
                base = t + first / rate;
            } else {
                base = skip_until;
            }
            skip_until = -1.0;
        }
        for (int i = first; i < n; ++i) {
            float l = at(0, i), r = ch > 1 ? at(1, i) : l;
            if (ch > 2) { // fold the centre channel of surround files into both sides
                const float c = at(2, i) * 0.7071f;
                l = (l + c) * 0.7f;
                r = (r + c) * 0.7f;
            }
            pending.push_back(l);
            pending.push_back(r);
        }
        return true;
    }

    // Decodes until something is pending or the file ends.
    void decode_more() {
        while (pending_at >= pending.size() && !eof) {
            pending.clear();
            pending_at = 0;
            int r = avcodec_receive_frame(codec, frame);
            if (r == 0) {
                if (!convert(frame)) {
                    VJ_LOG_WARN("music: unsupported sample format {}", av_get_sample_fmt_name(static_cast<AVSampleFormat>(frame->format)));
                    eof = true;
                }
                av_frame_unref(frame);
                continue;
            }
            if (r == AVERROR_EOF) {
                eof = true;
                break;
            }
            if (r != AVERROR(EAGAIN)) {
                VJ_LOG_WARN("music: decode error: {}", av_error(r));
                eof = true;
                break;
            }
            r = av_read_frame(fmt, packet);
            if (r < 0) {
                avcodec_send_packet(codec, nullptr); // drain
                continue;
            }
            if (packet->stream_index == stream) {
                const int s = avcodec_send_packet(codec, packet);
                if (s < 0 && s != AVERROR(EAGAIN)) VJ_LOG_WARN("music: bad packet: {}", av_error(s));
            }
            av_packet_unref(packet);
        }
    }
};

AudioFile::AudioFile(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
AudioFile::~AudioFile() = default;

std::expected<std::unique_ptr<AudioFile>, std::string> AudioFile::open(const std::string& path, int cover_size) {
    auto m = std::make_unique<Impl>();
    if (const int r = avformat_open_input(&m->fmt, path.c_str(), nullptr, nullptr); r < 0) {
        return std::unexpected("cannot open " + path + ": " + av_error(r));
    }
    if (const int r = avformat_find_stream_info(m->fmt, nullptr); r < 0) {
        return std::unexpected("cannot read " + path + ": " + av_error(r));
    }
    const AVCodec* dec = nullptr;
    m->stream = av_find_best_stream(m->fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &dec, 0);
    if (m->stream < 0 || !dec) return std::unexpected("no audio in " + path);
    AVStream* st = m->fmt->streams[m->stream];
    m->codec = avcodec_alloc_context3(dec);
    m->packet = av_packet_alloc();
    m->frame = av_frame_alloc();
    if (!m->codec || !m->packet || !m->frame) return std::unexpected("out of memory");
    avcodec_parameters_to_context(m->codec, st->codecpar);
    if (const int r = avcodec_open2(m->codec, dec, nullptr); r < 0) {
        return std::unexpected("cannot decode " + path + ": " + av_error(r));
    }
    AudioFileInfo& in = m->info;
    in.sample_rate = m->codec->sample_rate;
    in.channels = m->codec->ch_layout.nb_channels;
    in.codec = dec->name;
    if (in.sample_rate <= 0 || in.channels <= 0) return std::unexpected("no sample rate in " + path);
    if (m->fmt->duration > 0) in.duration = static_cast<double>(m->fmt->duration) / AV_TIME_BASE;
    else if (st->duration > 0) in.duration = st->duration * av_q2d(st->time_base);
    in.title = tag(m->fmt->metadata, st->metadata, "title");
    in.artist = tag(m->fmt->metadata, st->metadata, "artist");
    in.album = tag(m->fmt->metadata, st->metadata, "album");
    if (cover_size > 0) {
        for (unsigned i = 0; i < m->fmt->nb_streams && in.cover_rgba.empty(); ++i) {
            const AVStream* s = m->fmt->streams[i];
            if ((s->disposition & AV_DISPOSITION_ATTACHED_PIC) && s->attached_pic.size > 0) {
                in.cover_rgba = decode_cover(s->attached_pic.data, static_cast<std::size_t>(s->attached_pic.size), nullptr, cover_size);
            }
        }
        if (in.cover_rgba.empty()) in.cover_rgba = folder_cover(utf8_path(path), cover_size);
        if (!in.cover_rgba.empty()) in.cover_size = cover_size;
    }
    // Only the audio stream is read; skipping the others keeps cover-art streams out of the way.
    for (unsigned i = 0; i < m->fmt->nb_streams; ++i) {
        if (static_cast<int>(i) != m->stream) m->fmt->streams[i]->discard = AVDISCARD_ALL;
    }
    m->pending.reserve(16384);
    return std::unique_ptr<AudioFile>(new AudioFile(std::move(m)));
}

const AudioFileInfo& AudioFile::info() const { return impl_->info; }

std::size_t AudioFile::read(std::vector<float>& out, std::size_t max_frames) {
    Impl& m = *impl_;
    std::size_t got = 0;
    while (got < max_frames) {
        m.decode_more();
        const std::size_t avail = (m.pending.size() - m.pending_at) / 2;
        if (avail == 0) break;
        const std::size_t take = std::min(avail, max_frames - got);
        out.insert(out.end(), m.pending.begin() + static_cast<std::ptrdiff_t>(m.pending_at),
                   m.pending.begin() + static_cast<std::ptrdiff_t>(m.pending_at + take * 2));
        m.pending_at += take * 2;
        got += take;
    }
    m.delivered += got;
    return got;
}

bool AudioFile::seek(double seconds) {
    Impl& m = *impl_;
    seconds = std::max(0.0, m.info.duration > 0 ? std::min(seconds, m.info.duration) : seconds);
    const AVStream* st = m.fmt->streams[m.stream];
    const auto ts = static_cast<std::int64_t>(seconds / av_q2d(st->time_base));
    if (const int r = av_seek_frame(m.fmt, m.stream, ts, AVSEEK_FLAG_BACKWARD); r < 0) {
        VJ_LOG_WARN("music: seek failed: {}", av_error(r));
        return false;
    }
    avcodec_flush_buffers(m.codec);
    m.pending.clear();
    m.pending_at = 0;
    m.eof = false;
    m.skip_until = seconds;
    m.base = seconds;
    m.delivered = 0;
    return true;
}

double AudioFile::position() const {
    const Impl& m = *impl_;
    return m.base + static_cast<double>(m.delivered) / m.info.sample_rate;
}

bool is_audio_file(const std::string& path) {
    std::wstring ext = utf8_path(path).extension().wstring();
    for (wchar_t& c : ext) c = static_cast<wchar_t>(std::towlower(c));
    for (const wchar_t* e : {L".mp3", L".wav", L".flac", L".ogg", L".opus", L".m4a", L".aac", L".wma", L".aif", L".aiff"})
        if (ext == e) return true;
    return false;
}

} // namespace vjjjj::media
