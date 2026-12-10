// Windows parts of the GUI: fonts folder, Japanese fonts, PNG resources (vjjjj.rc) decoded with WIC.
#include "shell_platform.hpp"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace vjjjj::shell {

const char* const kQuitShortcut = "Alt+F4";
const char* const kSystemFontsLabel = "Windows fonts";

std::filesystem::path system_fonts_dir() {
    wchar_t dir[MAX_PATH] = {};
    const UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
    return n ? std::filesystem::path(dir) / L"Fonts" : std::filesystem::path(L"C:\\Windows\\Fonts");
}

std::vector<std::filesystem::path> japanese_font_files() {
    const std::filesystem::path win = system_fonts_dir();
    return {win / L"YuGothM.ttc", win / L"meiryo.ttc", win / L"msgothic.ttc"};
}

bool load_embedded_png(const char* name, std::vector<std::uint8_t>& rgba, std::uint32_t& w, std::uint32_t& h) {
    using Microsoft::WRL::ComPtr;
    HRSRC res = FindResourceA(nullptr, name, MAKEINTRESOURCEA(10) /* RT_RCDATA */);
    HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
    const void* data = mem ? LockResource(mem) : nullptr;
    const DWORD size = res ? SizeofResource(nullptr, res) : 0;
    if (!data || size == 0) return false;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> conv;
    UINT iw = 0, ih = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(static_cast<BYTE*>(const_cast<void*>(data)), size)) ||
        FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(wic->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                WICBitmapPaletteTypeCustom)) ||
        FAILED(conv->GetSize(&iw, &ih)) || iw == 0 || ih == 0)
        return false;
    rgba.resize(static_cast<std::size_t>(iw) * ih * 4);
    if (FAILED(conv->CopyPixels(nullptr, iw * 4, static_cast<UINT>(rgba.size()), rgba.data()))) return false;
    w = iw;
    h = ih;
    return true;
}

} // namespace vjjjj::shell
