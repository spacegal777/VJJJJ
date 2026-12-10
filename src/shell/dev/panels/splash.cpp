// The owner's logo: loading screen at start-up, menu bar button and About box.
// The logo PNG is embedded in the executable (vjjjj.rc, resource "LOGO") and decoded with WIC
// (part of Windows) on the main thread; the GUI copies it to a GPU texture on its first frame.
#include "../gui_common.hpp"

#include <wincodec.h>

#ifndef VJJJJ_VERSION
#define VJJJJ_VERSION "dev"
#endif

namespace vjjjj::shell {

namespace {
constexpr double kSplashMin = 1.2;  // seconds the loading screen stays at least
constexpr double kSplashMax = 15.0; // never longer, even if shaders are still building
constexpr double kSplashFade = 0.45;
} // namespace

void Gui::load_embedded(const wchar_t* name, EmbeddedImage& img) {
    HRSRC res = FindResourceW(nullptr, name, RT_RCDATA);
    HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
    const void* data = mem ? LockResource(mem) : nullptr;
    const DWORD size = res ? SizeofResource(nullptr, res) : 0;
    if (!data || size == 0) {
        VJ_LOG_WARN("image resource missing");
        return;
    }
    rhi::ComPtr<IWICImagingFactory> wic;
    rhi::ComPtr<IWICStream> stream;
    rhi::ComPtr<IWICBitmapDecoder> decoder;
    rhi::ComPtr<IWICBitmapFrameDecode> frame;
    rhi::ComPtr<IWICFormatConverter> conv;
    UINT w = 0, h = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(static_cast<BYTE*>(const_cast<void*>(data)), size)) ||
        FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(wic->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                WICBitmapPaletteTypeCustom)) ||
        FAILED(conv->GetSize(&w, &h)) || w == 0 || h == 0) {
        VJ_LOG_WARN("image resource could not be decoded");
        return;
    }
    img.rgba.resize(static_cast<std::size_t>(w) * h * 4);
    if (FAILED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(img.rgba.size()), img.rgba.data()))) {
        img.rgba.clear();
        return;
    }
    img.w = w;
    img.h = h;
}

void Gui::create_embedded(app::App& app, ImGui_ImplDX12_InitInfo* info, EmbeddedImage& img, const wchar_t* debug_name) {
    if (img.w == 0) return;
    img.tex = app.gpu().create_sampled(img.w, img.h, DXGI_FORMAT_R8G8B8A8_UNORM, debug_name);
    srv_alloc(info, &img.cpu, &img.gpu);
    if (img.tex.valid() && img.cpu.ptr)
        device_->d3d()->CopyDescriptorsSimple(1, img.cpu, app.gpu().srv(img.tex), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    else
        img.tex = {};
}

void Gui::upload_embedded(app::App& app, realtime::FrameContext& ctx, EmbeddedImage& img) {
    if (img.ready || img.rgba.empty() || !img.tex.valid()) return;
    const std::uint32_t pitch = (img.w * 4 + 255) & ~255u;
    D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = static_cast<UINT64>(pitch) * img.h;
    bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    rhi::ComPtr<ID3D12Resource> upload;
    if (FAILED(device_->d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                       IID_PPV_ARGS(&upload)))) {
        img.rgba.clear();
        return;
    }
    void* p = nullptr;
    upload->Map(0, nullptr, &p);
    for (std::uint32_t y = 0; y < img.h; ++y)
        std::memcpy(static_cast<std::uint8_t*>(p) + y * pitch, img.rgba.data() + static_cast<std::size_t>(y) * img.w * 4, img.w * 4);
    upload->Unmap(0, nullptr);
    app.gpu().transition(ctx.cmd, img.tex, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION dst{.pResource = img.tex.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    dst.SubresourceIndex = 0;
    D3D12_TEXTURE_COPY_LOCATION src{.pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    src.PlacedFootprint.Offset = 0;
    src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, img.w, img.h, 1, pitch};
    ctx.cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    app.gpu().transition(ctx.cmd, img.tex, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    device_->defer_release(upload);
    img.rgba.clear();
    img.rgba.shrink_to_fit();
    img.ready = true;
}

void Gui::splash(app::App& app) {
    if (splash_done_) return;
    const double now = ImGui::GetTime();
    if (splash_start_ < 0.0) splash_start_ = now;
    const double age = now - splash_start_;
    // Ready when every shader the project asked for has been built (or the time cap passed).
    int total = 0, waiting = 0;
    for (const auto& [key, e] : app.shaders().entries()) {
        (void)key;
        ++total;
        waiting += e.pending ? 1 : 0;
    }
    const bool ready = (age >= kSplashMin && waiting == 0) || age >= kSplashMax;
    const bool skip = age > 0.2 && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsKeyPressed(ImGuiKey_Escape));
    if (splash_fade_ < 0.0 && (ready || skip)) splash_fade_ = now;
    float alpha = 1.0f;
    if (splash_fade_ >= 0.0) {
        alpha = 1.0f - static_cast<float>((now - splash_fade_) / kSplashFade);
        if (alpha <= 0.0f) {
            splash_done_ = true;
            return;
        }
    }
    const float in = std::min(1.0f, static_cast<float>(age / 0.35)); // logo fades in
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 p0 = vp->Pos, p1 = ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);
    const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    dl->AddRectFilled(p0, p1, ImGui::GetColorU32(ImVec4(bg.x * 0.5f, bg.y * 0.5f, bg.z * 0.5f, alpha)));
    const ImVec2 c(p0.x + vp->Size.x * 0.5f, p0.y + vp->Size.y * 0.46f);
    const float side = std::min(vp->Size.x, vp->Size.y) * 0.36f;
    const float a = alpha * in;
    if (logo_.ready) {
        const float grow = 0.94f + 0.06f * in; // a small settle as it appears
        const float s = side * grow;
        dl->AddImage(static_cast<ImTextureID>(logo_.gpu.ptr), ImVec2(c.x - s * 0.5f, c.y - s * 0.5f), ImVec2(c.x + s * 0.5f, c.y + s * 0.5f),
                     ImVec2(0, 0), ImVec2(1, 1), ImGui::GetColorU32(ImVec4(1, 1, 1, a)));
    }
    ImFont* font = ImGui::GetFont();
    const float title_size = ImGui::GetFontSize() * 2.4f;
    const char* title = "VJJJJ";
    const ImVec2 ts = font->CalcTextSizeA(title_size, FLT_MAX, 0.0f, title);
    float y = c.y + side * 0.5f + 18.0f;
    dl->AddText(font, title_size, ImVec2(c.x - ts.x * 0.5f, y), ImGui::GetColorU32(ImVec4(1, 1, 1, a)), title);
    y += ts.y + 14.0f;
    const std::string status = waiting > 0 ? std::format("Preparing shaders  {} / {}", total - waiting, total)
                                            : std::string("Ready");
    const ImVec2 ss = ImGui::CalcTextSize(status.c_str());
    dl->AddText(ImVec2(c.x - ss.x * 0.5f, y), ImGui::GetColorU32(ImVec4(0.8f, 0.8f, 0.85f, a)), status.c_str());
    y += ss.y + 8.0f;
    const float bw = std::min(320.0f, vp->Size.x * 0.4f), bh = 3.0f;
    const float frac = total > 0 ? static_cast<float>(total - waiting) / static_cast<float>(total) : 0.0f;
    dl->AddRectFilled(ImVec2(c.x - bw * 0.5f, y), ImVec2(c.x + bw * 0.5f, y + bh), ImGui::GetColorU32(ImVec4(1, 1, 1, 0.15f * a)));
    dl->AddRectFilled(ImVec2(c.x - bw * 0.5f, y), ImVec2(c.x - bw * 0.5f + bw * frac, y + bh), ImGui::ColorConvertFloat4ToU32(
                          ImVec4(theme::c().accent_text.x, theme::c().accent_text.y, theme::c().accent_text.z, a)));
    const char* ver = "v" VJJJJ_VERSION;
    const ImVec2 vs = ImGui::CalcTextSize(ver);
    dl->AddText(ImVec2(p1.x - vs.x - 12.0f, p1.y - vs.y - 10.0f), ImGui::GetColorU32(ImVec4(0.6f, 0.6f, 0.65f, a)), ver);
}

bool Gui::logo_button(float size) {
    if (!logo_.ready) return false;
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2, 0));
    const bool clicked = ImGui::ImageButton("##logo", static_cast<ImTextureID>(logo_.gpu.ptr), ImVec2(size, size));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("About VJJJJ"));
    return clicked;
}

void Gui::about_popup() {
    if (open_about_) {
        open_about_ = false;
        ImGui::OpenPopup(tr("About VJJJJ"));
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(tr("About VJJJJ"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float side = 220.0f;
    if (logo_.ready) {
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - side) * 0.5f);
        ImGui::Image(static_cast<ImTextureID>(logo_.gpu.ptr), ImVec2(side, side));
    }
    const char* title = "VJJJJ  " VJJJJ_VERSION;
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(title).x) * 0.5f);
    ImGui::TextUnformatted(title);
    const char* line = "Real-time audiovisual creation and performance";
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(line).x) * 0.5f);
    ImGui::TextDisabled(tr("%s"), line);
    ImGui::Separator();
    ImGui::TextDisabled(tr("Third-party licences: see THIRD_PARTY_NOTICES.txt and licenses/"));
    if (ImGui::Button(tr("Close"), ImVec2(-FLT_MIN, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

} // namespace vjjjj::shell
