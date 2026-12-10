#include "vjjjj/media/text_rasterizer.hpp"

#include "vjjjj/core/log.hpp"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cstring>

namespace vjjjj::media {

using Microsoft::WRL::ComPtr;

namespace {
std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
} // namespace

TextRasterizer::TextRasterizer(std::uint32_t width, std::uint32_t height, const std::array<Slot, kSlots>& slots,
                               std::function<std::uint64_t()> gpu_completed)
    : width_(width), height_(height), slots_(slots), gpu_completed_(std::move(gpu_completed)) {
    for (auto& s : state_) s.store(Free);
    for (auto& f : fence_) f.store(0);
    thread_ = std::thread([this] { thread_main(); });
}

TextRasterizer::~TextRasterizer() {
    request_stop();
    if (thread_.joinable()) thread_.join();
}

void TextRasterizer::request_stop() {
    stop_.store(true, std::memory_order_release);
    cv_.notify_all();
}

bool TextRasterizer::request(const TextStyle& style) {
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    pending_ = style;
    has_pending_ = true;
    lock.unlock();
    cv_.notify_one();
    return true;
}

std::optional<int> TextRasterizer::take() {
    int best = -1;
    for (int i = 0; i < kSlots; ++i) {
        if (state_[i].load(std::memory_order_acquire) == Ready && (best < 0 || serial_[i] > serial_[best])) best = i;
    }
    if (best < 0 || serial_[best] <= last_taken_) return std::nullopt;
    for (int i = 0; i < kSlots; ++i) {
        if (i != best && state_[i].load(std::memory_order_acquire) == Ready) state_[i].store(Free, std::memory_order_release);
    }
    last_taken_ = serial_[best];
    return best;
}

void TextRasterizer::release_after(int slot, std::uint64_t fence_value) {
    fence_[slot].store(fence_value, std::memory_order_relaxed);
    state_[slot].store(InUse, std::memory_order_release);
}

std::string TextRasterizer::error() const {
    std::scoped_lock lock(error_mutex_);
    return error_;
}

void TextRasterizer::thread_main() {
    SetThreadDescription(GetCurrentThread(), L"vjjjj.text");
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    auto set_error = [this](std::string e) {
        std::scoped_lock lock(error_mutex_);
        error_ = std::move(e);
    };
    run_worker(set_error); // all COM objects live (and die) inside, before CoUninitialize
    if (SUCCEEDED(co)) CoUninitialize();
    finished_.store(true, std::memory_order_release);
}

void TextRasterizer::run_worker(const std::function<void(std::string)>& set_error) {
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()))) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateBitmap(width_, height_, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap))) {
        set_error("Direct2D/DirectWrite initialisation failed");
    } else {
        const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(d2d->CreateWicBitmapRenderTarget(bitmap.Get(), props, &target)) ||
            FAILED(target->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush))) {
            set_error("cannot create text render target");
            target.Reset();
        }
    }

    while (!stop_.load(std::memory_order_acquire) && target) {
        TextStyle style;
        {
            std::unique_lock lock(mutex_);
            cv_.wait_for(lock, std::chrono::milliseconds(100), [this] { return has_pending_ || stop_.load(); });
            if (!has_pending_) continue;
            style = pending_;
            has_pending_ = false;
        }
        // Find a slot: free, or in use by the GPU but already completed.
        int slot = -1;
        while (slot < 0 && !stop_.load(std::memory_order_acquire)) {
            const std::uint64_t done = gpu_completed_();
            for (int i = 0; i < kSlots && slot < 0; ++i) {
                int s = state_[i].load(std::memory_order_acquire);
                if (s == InUse && fence_[i].load(std::memory_order_relaxed) <= done) s = Free;
                if (s == Free) slot = i;
            }
            if (slot < 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (slot < 0) break;
        state_[slot].store(Writing, std::memory_order_release);

        const std::wstring text = widen(style.text);
        const std::wstring font = widen(style.font.empty() ? std::string("Segoe UI") : style.font);
        ComPtr<IDWriteTextFormat> format;
        ComPtr<IDWriteTextLayout> layout;
        const float layout_w = static_cast<float>(width_) * std::clamp(style.wrap, 0.05f, 1.0f);
        HRESULT hr = dwrite->CreateTextFormat(font.c_str(), nullptr, style.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                              style.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                              std::clamp(style.size, 1.0f, 2000.0f), L"", &format);
        if (SUCCEEDED(hr)) {
            format->SetTextAlignment(style.align == 0 ? DWRITE_TEXT_ALIGNMENT_LEADING
                                     : style.align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                                        : DWRITE_TEXT_ALIGNMENT_CENTER);
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            hr = dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.Get(), layout_w,
                                          static_cast<float>(height_), &layout);
        }
        target->BeginDraw();
        target->Clear(D2D1::ColorF(0, 0, 0, 0));
        if (SUCCEEDED(hr)) {
            target->DrawTextLayout(D2D1::Point2F((static_cast<float>(width_) - layout_w) * 0.5f, 0.0f), layout.Get(), brush.Get(),
                                   D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        }
        const HRESULT end_hr = target->EndDraw();
        set_error(FAILED(hr) ? "cannot create text layout (font '" + style.font + "')" : FAILED(end_hr) ? "text drawing failed" : "");

        WICRect rect{0, 0, static_cast<INT>(width_), static_cast<INT>(height_)};
        ComPtr<IWICBitmapLock> lock;
        if (SUCCEEDED(bitmap->Lock(&rect, WICBitmapLockRead, &lock))) {
            UINT stride = 0, size = 0;
            BYTE* src = nullptr;
            lock->GetStride(&stride);
            lock->GetDataPointer(&size, &src);
            for (std::uint32_t y = 0; y < height_; ++y) {
                std::memcpy(slots_[slot].data + static_cast<std::size_t>(y) * slots_[slot].pitch, src + static_cast<std::size_t>(y) * stride,
                            static_cast<std::size_t>(width_) * 4);
            }
        }
        serial_[slot] = ++serial_counter_;
        state_[slot].store(Ready, std::memory_order_release);
    }
}

} // namespace vjjjj::media
