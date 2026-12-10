// TextRasterizer drawing on Windows: DirectWrite layout, Direct2D into a WIC bitmap.
#include "text_draw.hpp"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>

namespace vjjjj::media::detail {

using Microsoft::WRL::ComPtr;

namespace {
std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
} // namespace

struct TextDrawer::Impl {
    std::uint32_t width = 0, height = 0;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    bool com = false;
};

TextDrawer::TextDrawer(std::uint32_t width, std::uint32_t height) : impl_(std::make_unique<Impl>()) {
    Impl& m = *impl_;
    m.width = width;
    m.height = height;
    m.com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m.d2d.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(m.dwrite.GetAddressOf()))) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m.wic))) ||
        FAILED(m.wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &m.bitmap))) {
        init_error_ = "Direct2D/DirectWrite initialisation failed";
        return;
    }
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(m.d2d->CreateWicBitmapRenderTarget(m.bitmap.Get(), props, &m.target)) ||
        FAILED(m.target->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &m.brush))) {
        init_error_ = "cannot create text render target";
        m.target.Reset();
    }
}

TextDrawer::~TextDrawer() {
    const bool com = impl_->com;
    impl_.reset(); // every COM object is released before CoUninitialize
    if (com) CoUninitialize();
}

bool TextDrawer::ok() const {
    return impl_->target != nullptr;
}

const std::string& TextDrawer::init_error() const {
    return init_error_;
}

std::string TextDrawer::draw(const TextStyle& style, std::uint8_t* dst, std::uint32_t pitch) {
    Impl& m = *impl_;
    const std::wstring text = widen(style.text);
    const std::wstring font = widen(style.font.empty() ? std::string("Segoe UI") : style.font);
    ComPtr<IDWriteTextFormat> format;
    ComPtr<IDWriteTextLayout> layout;
    const float layout_w = static_cast<float>(m.width) * std::clamp(style.wrap, 0.05f, 1.0f);
    HRESULT hr = m.dwrite->CreateTextFormat(font.c_str(), nullptr, style.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                            style.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                            std::clamp(style.size, 1.0f, 2000.0f), L"", &format);
    if (SUCCEEDED(hr)) {
        format->SetTextAlignment(style.align == 0 ? DWRITE_TEXT_ALIGNMENT_LEADING
                                 : style.align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                                    : DWRITE_TEXT_ALIGNMENT_CENTER);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        hr = m.dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.Get(), layout_w,
                                        static_cast<float>(m.height), &layout);
    }
    m.target->BeginDraw();
    m.target->Clear(D2D1::ColorF(0, 0, 0, 0));
    if (SUCCEEDED(hr)) {
        m.target->DrawTextLayout(D2D1::Point2F((static_cast<float>(m.width) - layout_w) * 0.5f, 0.0f), layout.Get(), m.brush.Get(),
                                 D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }
    const HRESULT end_hr = m.target->EndDraw();

    WICRect rect{0, 0, static_cast<INT>(m.width), static_cast<INT>(m.height)};
    ComPtr<IWICBitmapLock> lock;
    if (SUCCEEDED(m.bitmap->Lock(&rect, WICBitmapLockRead, &lock))) {
        UINT stride = 0, size = 0;
        BYTE* src = nullptr;
        lock->GetStride(&stride);
        lock->GetDataPointer(&size, &src);
        for (std::uint32_t y = 0; y < m.height; ++y) {
            std::memcpy(dst + static_cast<std::size_t>(y) * pitch, src + static_cast<std::size_t>(y) * stride,
                        static_cast<std::size_t>(m.width) * 4);
        }
    }
    if (FAILED(hr)) return "cannot create text layout (font '" + style.font + "')";
    if (FAILED(end_hr)) return "text drawing failed";
    return {};
}

} // namespace vjjjj::media::detail
