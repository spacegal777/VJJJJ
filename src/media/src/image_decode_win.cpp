// Cover art decoding on Windows: WIC.
#include "image_decode.hpp"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>

namespace vjjjj::media::detail {

using Microsoft::WRL::ComPtr;

// Decodes an image (bytes in memory or a file) with WIC into a size x size RGBA8 centre crop.
std::vector<std::uint8_t> decode_cover(const std::uint8_t* bytes, std::size_t n, const std::filesystem::path* file, int size) {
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

} // namespace vjjjj::media::detail
