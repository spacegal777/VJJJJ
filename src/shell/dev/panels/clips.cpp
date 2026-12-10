// Media Bin and Layers panels (VDMX-style clip browser, layer strips), clip thumbnails.
#include "../gui_common.hpp"

namespace vjjjj::shell {

void Gui::update_thumbnails(app::App& app, realtime::FrameContext& ctx) {
    thumb_results_.clear();
    app.thumbnails().poll(thumb_results_);
    if (thumb_results_.empty() || !thumb_atlas_.valid()) return;
    constexpr int tw = media::ThumbnailCache::kWidth, th = media::ThumbnailCache::kHeight;
    constexpr std::uint32_t pitch = (tw * 4 + 255) & ~255u;
    bool copied = false;
    for (media::ThumbnailCache::Result& r : thumb_results_) {
        Thumb& t = thumbs_[r.path];
        t.duration = r.duration;
        if (!r.ok || thumb_next_ >= kThumbCols * kThumbRows) {
            t.cell = -2;
            t.error = r.ok ? "thumbnail atlas full" : r.error;
            continue;
        }
        // Thumbnails arrive rarely (when clips are added), so a small upload buffer per thumbnail
        // is fine; it is released once the GPU has used it.
        D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = static_cast<UINT64>(pitch) * th;
        bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
        bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        rhi::ComPtr<ID3D12Resource> upload;
        if (FAILED(device_->d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                           IID_PPV_ARGS(&upload)))) {
            t.cell = -2;
            t.error = "out of memory";
            continue;
        }
        void* p = nullptr;
        upload->Map(0, nullptr, &p);
        for (int y = 0; y < th; ++y) std::memcpy(static_cast<std::uint8_t*>(p) + y * pitch, r.rgba.data() + y * tw * 4, tw * 4);
        upload->Unmap(0, nullptr);
        const int cell = thumb_next_++;
        app.gpu().transition(ctx.cmd, thumb_atlas_, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{.pResource = thumb_atlas_.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        dst.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION src{.pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        src.PlacedFootprint.Offset = 0;
        src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, static_cast<UINT>(tw), static_cast<UINT>(th), 1, pitch};
        ctx.cmd->CopyTextureRegion(&dst, static_cast<UINT>((cell % kThumbCols) * tw), static_cast<UINT>((cell / kThumbCols) * th), 0, &src,
                                   nullptr);
        device_->defer_release(upload);
        t.cell = cell;
        copied = true;
    }
    if (copied) app.gpu().transition(ctx.cmd, thumb_atlas_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

// Arena-style composition: every Clip Deck is a layer row of clip thumbnails; clicking one
// triggers it. Layer opacity / blend / A-B side live on the Layer Mix node the deck feeds.
doc::ObjectId Gui::add_layer(app::App& app, const std::vector<std::string>& clips) {
    const doc::Document& d = app.doc();
    const doc::Node* mixer = nullptr;
    const doc::Node* output = nullptr;
    for (const doc::Node& n : d.nodes) {
        if (!mixer && n.type == "vjjjj.mix.layers") mixer = &n;
        if (!output && n.type == graph::kOutputType) output = &n;
    }
    std::vector<doc::CommandPtr> cmds;
    doc::ObjectId mixer_id = mixer ? mixer->id : doc::ObjectId::generate();
    std::vector<std::string> used;
    float mx = 600, my = 0;
    if (mixer) {
        mx = mixer->x;
        my = mixer->y;
        for (const doc::Link& l : d.links)
            if (l.to == mixer->id) used.push_back(l.to_input);
    } else {
        if (output) {
            mx = output->x - 260;
            my = output->y;
        }
        cmds.push_back(doc::add_node(mixer_id, "vjjjj.mix.layers", mx, my));
        if (output) {
            // whatever fed the output becomes the bottom layer
            if (const doc::Link* l = d.find_input_link(output->id, "src")) {
                cmds.push_back(doc::connect(l->from, mixer_id, "layer1"));
                used.push_back("layer1");
            }
            cmds.push_back(doc::connect(mixer_id, output->id, "src"));
        }
    }
    std::string input;
    for (int i = 1; i <= 6 && input.empty(); ++i) {
        const std::string in = "layer" + std::to_string(i);
        if (std::find(used.begin(), used.end(), in) == used.end()) input = in;
    }
    if (input.empty()) {
        VJ_LOG_WARN("Layer Mix has 6 layers already; the new deck is not connected");
    }
    const doc::ObjectId deck = doc::ObjectId::generate();
    const int layer_index = input.empty() ? 7 : input.back() - '0';
    cmds.push_back(doc::add_node(deck, graph::kDeckType, mx - 280, my + static_cast<float>(layer_index - 1) * 110.0f - 200.0f));
    cmds.push_back(doc::set_label(deck, "Layer " + std::to_string(layer_index)));
    if (!clips.empty()) cmds.push_back(doc::set_deck_clips(deck, clips));
    if (!input.empty()) cmds.push_back(doc::connect(deck, mixer_id, input));
    const std::uint64_t group = doc::ObjectId::generate().value; // one undo step for the whole operation
    for (auto& c : cmds) {
        c->merge_key = group;
        c->label = "Add layer";
        app.session().submit(std::move(c));
    }
    show_layers_ = true;
    return deck;
}

// --- Media bin and layers (VDMX-style) ---------------------------------------------------------
// The media bin is a paged grid of clip slots that is independent of the layers: clicking a slot
// (or its key while the bin has focus, or its MIDI/OSC trigger) loads the file into the bin's
// target layer. Layers are Clip Decks feeding the Layer Mix; the Layers window shows each one live.

namespace {
// Keyboard layout for slot hotkeys: four rows of ten keys map onto the top-left 10x4 cells.
constexpr char kSlotKeys[] = "1234567890QWERTYUIOPASDFGHJKL;ZXCVBNM,./";
constexpr int kSlotKeyCount = 40;

ImGuiKey slot_key(char c) {
    if (c >= '0' && c <= '9') return static_cast<ImGuiKey>(ImGuiKey_0 + (c - '0'));
    if (c >= 'A' && c <= 'Z') return static_cast<ImGuiKey>(ImGuiKey_A + (c - 'A'));
    switch (c) {
    case ';': return ImGuiKey_Semicolon;
    case ',': return ImGuiKey_Comma;
    case '.': return ImGuiKey_Period;
    case '/': return ImGuiKey_Slash;
    default: return ImGuiKey_None;
    }
}

// Cell index -> key label (0 if the cell has no key).
char key_for_cell(int cell, int columns) {
    const int row = cell / columns, col = cell % columns;
    if (row >= 4 || col >= 10) return 0;
    return kSlotKeys[row * 10 + col];
}

struct SlotPayload {
    std::uint64_t bin;
    int index;
};

bool inside(ImVec2 p, ImVec2 a, ImVec2 b) { return p.x >= a.x && p.x <= b.x && p.y >= a.y && p.y <= b.y; }
} // namespace

std::vector<Gui::LayerInfo> Gui::layer_infos(const doc::Document& d) const {
    const doc::Node* mixer = nullptr;
    for (const doc::Node& n : d.nodes)
        if (n.type == "vjjjj.mix.layers") {
            mixer = &n;
            break;
        }
    std::vector<LayerInfo> rows;
    for (const doc::Node& n : d.nodes) {
        if (n.type != graph::kDeckType) continue;
        int layer = 0;
        // Follow the deck's single-consumer path (its FX chain) to a Layer Mix input.
        doc::ObjectId cur = n.id;
        for (int hop = 0; mixer && hop < 64; ++hop) {
            const doc::Link* only = nullptr;
            int count = 0;
            for (const doc::Link& l : d.links)
                if (l.from == cur) {
                    only = &l;
                    ++count;
                }
            if (count != 1) break;
            if (only->to == mixer->id) {
                if (only->to_input.rfind("layer", 0) == 0) layer = only->to_input.back() - '0';
                break;
            }
            cur = only->to;
        }
        rows.push_back({&n, mixer, layer});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const LayerInfo& a, const LayerInfo& b) { return a.layer > b.layer; });
    return rows;
}

std::string Gui::layer_name(const LayerInfo& l) {
    if (!l.deck->label.empty()) return l.deck->label;
    return l.layer > 0 ? "Layer " + std::to_string(l.layer) : "Deck";
}

const Gui::Thumb& Gui::thumb_for(app::App& app, const std::string& resolved) {
    auto it = thumbs_.find(resolved);
    if (it == thumbs_.end()) {
        app.thumbnails().request(resolved);
        it = thumbs_.emplace(resolved, Thumb{}).first;
    }
    return it->second;
}

void Gui::draw_thumb(const Thumb& t, ImVec2 p0, ImVec2 p1) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (t.cell >= 0) {
        const float u0 = static_cast<float>((t.cell % kThumbCols) * media::ThumbnailCache::kWidth) / kAtlasSize;
        const float v0 = static_cast<float>((t.cell / kThumbCols) * media::ThumbnailCache::kHeight) / kAtlasSize;
        const float u1 = u0 + static_cast<float>(media::ThumbnailCache::kWidth) / kAtlasSize;
        const float v1 = v0 + static_cast<float>(media::ThumbnailCache::kHeight) / kAtlasSize;
        dl->AddImage(static_cast<ImTextureID>(thumb_gpu_.ptr), p0, p1, ImVec2(u0, v0), ImVec2(u1, v1));
    } else {
        dl->AddRectFilled(p0, p1, theme::c().thumb_placeholder);
        const char* msg = t.cell == -2 ? "no preview" : "...";
        const ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(ImVec2((p0.x + p1.x - ts.x) * 0.5f, (p0.y + p1.y - ts.y) * 0.5f), theme::c().cell_text_dim, msg);
    }
}

doc::ObjectId Gui::bin_target(const doc::Document& d, const doc::MediaBin& b) const {
    if (const doc::Node* n = d.find_node(b.target); n && n->type == graph::kDeckType) return n->id;
    const std::vector<LayerInfo> rows = layer_infos(d);
    return rows.empty() ? doc::ObjectId{} : rows.front().deck->id;
}

void Gui::fire_slot(app::App& app, const doc::MediaBin& b, int index, doc::ObjectId deck) {
    if (index < 0 || index >= static_cast<int>(b.slots.size())) return;
    const std::string& path = b.slots[static_cast<std::size_t>(index)].path;
    if (path.empty()) return;
    if (!deck.valid()) deck = bin_target(app.doc(), b);
    if (!deck.valid()) {
        // No layer yet: make one, play the clip on it and make it the bin's target.
        const doc::ObjectId made = add_layer(app, {path});
        doc::MediaBin edit = b;
        edit.target = made;
        app.session().submit(doc::update_bin(std::move(edit)));
        return;
    }
    app.session().submit(doc::load_clip(deck, path));
}

void Gui::add_to_bin(app::App& app, doc::ObjectId bin, int at, const std::vector<std::string>& files) {
    if (files.empty()) return;
    const doc::Document& d = app.doc();
    const doc::MediaBin* existing = d.find_bin(bin);
    if (!existing && !d.bins.empty()) existing = &d.bins.front();
    doc::MediaBin b;
    if (existing) {
        b = *existing;
    } else {
        b.id = doc::ObjectId::generate();
        b.name = "Page 1";
    }
    // Fill empty cells from `at` on (occupied cells are skipped), then append.
    std::size_t pos = static_cast<std::size_t>(std::max(0, at));
    for (const std::string& f : files) {
        while (pos < b.slots.size() && !b.slots[pos].path.empty()) ++pos;
        if (pos >= b.slots.size()) b.slots.resize(pos + 1);
        b.slots[pos].path = f;
        ++pos;
    }
    if (existing) {
        app.session().submit(doc::update_bin(std::move(b)));
    } else {
        bin_page_ = b.id;
        bin_select_page_ = true;
        app.session().submit(doc::add_bin(std::move(b)));
    }
    show_bin_ = true;
}

void Gui::media_bin(app::App& app) {
    const doc::Document& d = app.doc();
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.25f, ds.y * 0.55f + 22), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ds.x * 0.45f, ds.y * 0.45f - 22), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(1.0f);
    bin_cells_.clear();
    if (!ImGui::Begin(panel_title("Media Bin"), &show_bin_)) {
        bin_focused_ = false;
        ImGui::End();
        return;
    }
    bin_focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    // MIDI learn for a slot trigger: the next note-on assigns it.
    if (slot_learn_.active && app.midi().event_count.load(std::memory_order_acquire) != slot_learn_.start_count) {
        const std::uint32_t ev = app.midi().last_event.load();
        if (static_cast<int>(ev >> 16) == control::kMidiKindNote) {
            if (const doc::MediaBin* b = d.find_bin(slot_learn_.bin); b && slot_learn_.slot < static_cast<int>(b->slots.size())) {
                doc::MediaBin edit = *b;
                edit.slots[static_cast<std::size_t>(slot_learn_.slot)].midi_channel = static_cast<int>((ev >> 8) & 0xFF);
                edit.slots[static_cast<std::size_t>(slot_learn_.slot)].midi_note = static_cast<int>(ev & 0xFF);
                app.session().submit(doc::update_bin(std::move(edit)));
            }
            slot_learn_.active = false;
        } else {
            slot_learn_.start_count = app.midi().event_count.load();
        }
    }

    const std::vector<LayerInfo> rows = layer_infos(d);
    const doc::MediaBin* page = d.find_bin(bin_page_);
    if (!page && !d.bins.empty()) page = &d.bins.front();

    // Toolbar: target layer, grid width, add files.
    if (page) {
        const doc::ObjectId target = bin_target(d, *page);
        std::string current = "(none: first click makes a layer)";
        for (const LayerInfo& l : rows)
            if (l.deck->id == target) current = layer_name(l);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("Target"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(170);
        if (ImGui::BeginCombo("##target", current.c_str())) {
            for (const LayerInfo& l : rows) {
                ImGui::PushID(static_cast<int>(l.deck->id.value & 0x7fffffff));
                if (ImGui::Selectable(layer_name(l).c_str(), l.deck->id == target)) {
                    doc::MediaBin edit = *page;
                    edit.target = l.deck->id;
                    app.session().submit(doc::update_bin(std::move(edit)));
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Layer that plays the clips you trigger on this page"));
        ImGui::SameLine();
        int columns = page->columns;
        ImGui::SetNextItemWidth(90);
        if (ImGui::SliderInt("##cols", &columns, 2, 16, "%d columns")) {
            doc::MediaBin edit = *page;
            edit.columns = columns;
            app.session().submit(doc::update_bin(std::move(edit), gesture_));
        }
        if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
        ImGui::SameLine();
    }
    if (ImGui::Button(tr("+ Files"))) {
        add_clips_bin_ = page ? page->id : doc::ObjectId{};
        add_clips_at_ = page ? static_cast<int>(page->slots.size()) : 0;
        services_.post({ShellServices::Dialog::OpenFiles, L"Add clips", L"Video and images",
                        L"*.mp4;*.mov;*.mkv;*.avi;*.webm;*.m4v;*.wmv;*.gif;*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.webp", L"", L"", AddClips});
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Add video or image files to this page (several at once)"));
    ImGui::SameLine();
    ImGui::TextDisabled(bin_focused_ ? tr("keys trigger slots") : tr("drop files here"));

    if (d.bins.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled(tr("The media bin is empty. Press + Files or drop video/image files onto this window."));
        ImGui::End();
        return;
    }

    // Page tabs.
    if (ImGui::BeginTabBar("pages", ImGuiTabBarFlags_FittingPolicyScroll)) {
        bool select_found = false;
        for (std::size_t pi = 0; pi < d.bins.size(); ++pi) {
            const doc::MediaBin& b = d.bins[pi];
            ImGui::PushID(static_cast<int>(b.id.value & 0x7fffffff));
            const std::string title = (b.name.empty() ? "Page " + std::to_string(pi + 1) : b.name) + "###page";
            ImGuiTabItemFlags flags = 0;
            if (bin_select_page_ && b.id == bin_page_) {
                flags |= ImGuiTabItemFlags_SetSelected;
                select_found = true;
            }
            const bool open = ImGui::BeginTabItem(title.c_str(), nullptr, flags);
            if (ImGui::BeginPopupContextItem("page_ctx")) {
                std::string name = b.name;
                ImGui::SetNextItemWidth(160);
                if (ImGui::InputText(tr("Name"), &name, ImGuiInputTextFlags_EnterReturnsTrue)) {
                    doc::MediaBin edit = b;
                    edit.name = name;
                    app.session().submit(doc::update_bin(std::move(edit)));
                    ImGui::CloseCurrentPopup();
                }
                if (ImGui::MenuItem(tr("Move left"), nullptr, false, pi > 0)) app.session().submit(doc::move_bin(b.id, static_cast<int>(pi) - 1));
                if (ImGui::MenuItem(tr("Move right"), nullptr, false, pi + 1 < d.bins.size())) app.session().submit(doc::move_bin(b.id, static_cast<int>(pi) + 1));
                if (ImGui::MenuItem(tr("Delete page"))) app.session().submit(doc::remove_bin(b.id));
                ImGui::EndPopup();
            }
            if (open) {
                if (!bin_select_page_) bin_page_ = b.id;
                ImGui::EndTabItem();
            }
            ImGui::PopID();
        }
        if (select_found) bin_select_page_ = false; // a page added this frame appears in the next snapshot
        if (ImGui::TabItemButton("+", ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip)) {
            doc::MediaBin b;
            b.id = doc::ObjectId::generate();
            b.name = "Page " + std::to_string(d.bins.size() + 1);
            if (page) {
                b.target = page->target;
                b.columns = page->columns;
            }
            bin_page_ = b.id;
            bin_select_page_ = true;
            app.session().submit(doc::add_bin(std::move(b)));
        }
        ImGui::EndTabBar();
    }
    page = d.find_bin(bin_page_);
    if (!page) {
        ImGui::End();
        return;
    }
    const doc::MediaBin& b = *page;
    const doc::ObjectId target = bin_target(d, b);

    // Which layers play which file (resolved paths): the target's clip gets a frame, others a badge.
    struct Playing {
        std::string path;
        int layer;
        bool target;
        bool pending;
        float progress;
        double position;
    };
    std::vector<Playing> playing;
    for (const LayerInfo& l : rows) {
        const engine::NodeRuntime* rt = app.runtime().node(l.deck->id);
        if (!rt) continue;
        const std::vector<std::string> list = doc::deck_clips(*l.deck);
        auto add = [&](int idx, bool pending) {
            if (idx < 0 || idx >= static_cast<int>(list.size())) return;
            playing.push_back({doc::resolve_media_path(d, list[static_cast<std::size_t>(idx)]), l.layer, l.deck->id == target, pending,
                               rt->deck_progress, rt->deck_position});
        };
        add(rt->deck_playing, false);
        if (rt->deck_pending != rt->deck_playing) add(rt->deck_pending, true);
    }

    // Slot hotkeys while the bin has focus.
    const ImGuiIO& io = ImGui::GetIO();
    if (bin_focused_ && !perform_ && !io.WantTextInput && !io.KeyCtrl && !io.KeyAlt) {
        for (int k = 0; k < kSlotKeyCount; ++k) {
            const int row = k / 10, col = k % 10;
            if (col >= b.columns) continue;
            if (ImGui::IsKeyPressed(slot_key(kSlotKeys[k]), false)) fire_slot(app, b, row * b.columns + col, target);
        }
    }

    // Grid: always at least four rows and one free row after the last clip.
    ImGui::BeginChild("grid", ImVec2(0, 0), ImGuiChildFlags_None);
    const int cols = std::max(1, b.columns);
    int last = -1;
    for (std::size_t i = 0; i < b.slots.size(); ++i)
        if (!b.slots[i].path.empty()) last = static_cast<int>(i);
    const int rows_shown = std::max(4, (last + 1) / cols + 1 + ((last + 1) % cols ? 1 : 0));
    const float spacing = 4.0f;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float cw = std::clamp((avail - spacing * static_cast<float>(cols - 1)) / static_cast<float>(cols), 40.0f, 260.0f);
    const float ch = cw * 9.0f / 16.0f;
    const float label_h = ImGui::GetTextLineHeight() + 2.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int cell = 0; cell < rows_shown * cols; ++cell) {
        if (cell % cols) ImGui::SameLine(0, spacing);
        ImGui::PushID(cell);
        const bool filled = cell < static_cast<int>(b.slots.size()) && !b.slots[static_cast<std::size_t>(cell)].path.empty();
        const doc::BinSlot* slot = cell < static_cast<int>(b.slots.size()) ? &b.slots[static_cast<std::size_t>(cell)] : nullptr;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + cw, p0.y + ch);
        ImGui::InvisibleButton("cell", ImVec2(cw, ch + label_h));
        const bool hovered = ImGui::IsItemHovered();
        bin_cells_.push_back({b.id, cell, p0, ImVec2(p1.x, p1.y + label_h)});
        const std::string resolved = filled ? doc::resolve_media_path(d, slot->path) : std::string();
        const Thumb* t = filled ? &thumb_for(app, resolved) : nullptr;
        if (filled) {
            draw_thumb(*t, p0, p1);
        } else {
            dl->AddRectFilled(p0, p1, theme::c().cell_empty, theme::c().cell_rounding);
            dl->AddRect(p0, p1, theme::c().cell_border, theme::c().cell_rounding);
        }
        if (hovered) dl->AddRectFilled(p0, p1, theme::c().hover_overlay);

        // State: target layer frame / progress, other layers as badges.
        float badge_x = p1.x - 3.0f;
        for (const Playing& pl : playing) {
            if (!filled || pl.path != resolved) continue;
            if (pl.target) {
                const ImU32 col = pl.pending ? theme::c().pending : theme::c().playing;
                dl->AddRect(p0, p1, col, 3.0f, 0, 3.0f);
                if (pl.pending) {
                    dl->AddRectFilled(ImVec2(p0.x, p1.y - 4), ImVec2(p0.x + cw * pl.progress, p1.y), col);
                } else if (t && t->duration > 0.0) {
                    const float f = static_cast<float>(std::fmod(pl.position, t->duration) / t->duration);
                    dl->AddRectFilled(ImVec2(p0.x, p1.y - 3), ImVec2(p0.x + cw * f, p1.y), col);
                }
            } else if (pl.layer > 0) {
                char badge[8];
                std::snprintf(badge, sizeof(badge), "L%d", pl.layer);
                const ImVec2 bs = ImGui::CalcTextSize(badge);
                const ImVec2 b0(badge_x - bs.x - 4, p0.y + 3), b1(badge_x, p0.y + 3 + bs.y + 2);
                dl->AddRectFilled(b0, b1, pl.pending ? theme::c().pending_badge : theme::c().playing_badge, 2.0f);
                dl->AddText(ImVec2(b0.x + 2, b0.y + 1), theme::c().badge_text, badge);
                badge_x = b0.x - 2;
            }
        }
        if (const char key = key_for_cell(cell, cols); key && (filled || bin_focused_)) {
            const char s[2] = {key, 0};
            dl->AddRectFilled(ImVec2(p0.x + 2, p0.y + 2), ImVec2(p0.x + 15, p0.y + 16), theme::c().shade, 2.0f);
            dl->AddText(ImVec2(p0.x + 5, p0.y + 2), bin_focused_ ? theme::c().target : theme::c().key_label, s);
        }
        if (slot && (slot->midi_note >= 0 || !slot->osc_address.empty())) {
            const char* m = slot->midi_note >= 0 ? "MIDI" : "OSC";
            const ImVec2 ms = ImGui::CalcTextSize(m);
            dl->AddRectFilled(ImVec2(p0.x + 2, p1.y - ms.y - 4), ImVec2(p0.x + ms.x + 6, p1.y - 2), theme::c().trigger_badge, 2.0f);
            dl->AddText(ImVec2(p0.x + 4, p1.y - ms.y - 3), theme::c().badge_text, m);
        }
        if (filled) {
            std::string label = file_label(slot->path);
            while (label.size() > 1 && ImGui::CalcTextSize(label.c_str()).x > cw) label = label.substr(0, label.size() - 2) + "~";
            dl->AddText(ImVec2(p0.x, p1.y + 1), theme::c().cell_text, label.c_str());
        }

        // Interaction.
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !filled) {
            add_clips_bin_ = b.id;
            add_clips_at_ = cell;
            services_.post({ShellServices::Dialog::OpenFiles, L"Add clips", L"Video and images",
                            L"*.mp4;*.mov;*.mkv;*.avi;*.webm;*.m4v;*.wmv;*.gif;*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.webp", L"", L"", AddClips});
        }
        if (filled && ImGui::IsItemDeactivated() && hovered && io.MouseDragMaxDistanceSqr[0] < io.MouseDragThreshold * io.MouseDragThreshold)
            fire_slot(app, b, cell, target);
        if (filled && ImGui::BeginDragDropSource()) {
            const SlotPayload pl{b.id.value, cell};
            ImGui::SetDragDropPayload("VJ_BIN_SLOT", &pl, sizeof(pl));
            draw_thumb(*t, ImGui::GetCursorScreenPos(), ImVec2(ImGui::GetCursorScreenPos().x + 96, ImGui::GetCursorScreenPos().y + 54));
            ImGui::Dummy(ImVec2(96, 54));
            ImGui::TextUnformatted(file_label(slot->path).c_str());
            ImGui::TextDisabled(tr("drop on a cell to move, on a layer to play there"));
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("VJ_BIN_SLOT")) {
                SlotPayload pl;
                std::memcpy(&pl, p->Data, sizeof(pl));
                if (pl.bin == b.id.value && pl.index != cell) {
                    doc::MediaBin edit = b;
                    const std::size_t need = static_cast<std::size_t>(std::max(pl.index, cell)) + 1;
                    if (edit.slots.size() < need) edit.slots.resize(need);
                    std::swap(edit.slots[static_cast<std::size_t>(pl.index)], edit.slots[static_cast<std::size_t>(cell)]);
                    while (!edit.slots.empty() && edit.slots.back() == doc::BinSlot{}) edit.slots.pop_back();
                    app.session().submit(doc::update_bin(std::move(edit)));
                }
            }
            ImGui::EndDragDropTarget();
        }
        if (filled && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_Stationary) &&
            ImGui::BeginTooltip()) {
            const ImVec2 q = ImGui::GetCursorScreenPos();
            draw_thumb(*t, q, ImVec2(q.x + 192, q.y + 108));
            ImGui::Dummy(ImVec2(192, 108));
            ImGui::TextUnformatted(file_label(slot->path).c_str());
            if (t->duration > 0.0) ImGui::TextDisabled(tr("%d:%05.2f"), static_cast<int>(t->duration) / 60, std::fmod(t->duration, 60.0));
            ImGui::TextDisabled(tr("%s"), slot->path.c_str());
            if (!t->error.empty()) ImGui::TextColored(theme::c().error_text, tr("%s"), t->error.c_str());
            if (slot->midi_note >= 0) ImGui::TextDisabled(tr("MIDI note %d (ch %d)"), slot->midi_note, slot->midi_channel);
            if (!slot->osc_address.empty()) ImGui::TextDisabled(tr("OSC %s"), slot->osc_address.c_str());
            ImGui::TextDisabled(tr("click: play on the target layer   drag: move, or drop on a layer   right-click: more"));
            ImGui::EndTooltip();
        }
        if (filled && ImGui::BeginPopupContextItem("slot_ctx")) {
            if (ImGui::BeginMenu(tr("Play on"))) {
                for (const LayerInfo& l : rows) {
                    ImGui::PushID(static_cast<int>(l.deck->id.value & 0x7fffffff));
                    if (ImGui::MenuItem(layer_name(l).c_str())) fire_slot(app, b, cell, l.deck->id);
                    ImGui::PopID();
                }
                if (ImGui::MenuItem(tr("New layer"))) add_layer(app, {slot->path});
                ImGui::EndMenu();
            }
            ImGui::Separator();
            if (slot_learn_.active && slot_learn_.bin == b.id && slot_learn_.slot == cell) {
                if (ImGui::MenuItem(tr("Cancel MIDI learn"))) slot_learn_.active = false;
            } else if (ImGui::MenuItem(tr("Learn MIDI note"))) {
                slot_learn_ = {true, b.id, cell, app.midi().event_count.load()};
            }
            (void)key_learn_item(slot->key.empty() ? tr("Learn key") : trf("Learn key (now {})", slot->key).c_str(),
                                 KeyLearn{KeyLearn::Slot, b.id, {}, cell, {}, 0, 1, trf("slot {}", cell + 1)});
            if (ImGui::MenuItem(tr("Clear key"), nullptr, false, !slot->key.empty())) {
                doc::MediaBin edit = b;
                edit.slots[static_cast<std::size_t>(cell)].key.clear();
                app.session().submit(doc::update_bin(std::move(edit)));
            }
            std::string osc = slot->osc_address;
            ImGui::SetNextItemWidth(180);
            if (ImGui::InputTextWithHint("##osc", "OSC address, e.g. /bin/1", &osc, ImGuiInputTextFlags_EnterReturnsTrue)) {
                doc::MediaBin edit = b;
                edit.slots[static_cast<std::size_t>(cell)].osc_address = osc;
                app.session().submit(doc::update_bin(std::move(edit)));
            }
            if (ImGui::MenuItem(tr("Clear triggers"), nullptr, false, slot->midi_note >= 0 || !slot->osc_address.empty())) {
                doc::MediaBin edit = b;
                edit.slots[static_cast<std::size_t>(cell)].midi_note = -1;
                edit.slots[static_cast<std::size_t>(cell)].osc_address.clear();
                app.session().submit(doc::update_bin(std::move(edit)));
            }
            ImGui::Separator();
            if (ImGui::MenuItem(tr("Remove from bin"))) {
                doc::MediaBin edit = b;
                edit.slots[static_cast<std::size_t>(cell)] = {};
                while (!edit.slots.empty() && edit.slots.back() == doc::BinSlot{}) edit.slots.pop_back();
                app.session().submit(doc::update_bin(std::move(edit)));
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (slot_learn_.active && slot_learn_.bin == b.id) ImGui::TextColored(theme::c().warning_text, tr("Press a MIDI note for slot %d..."), slot_learn_.slot + 1);
    ImGui::EndChild();
    ImGui::End();
}

void Gui::wipe_combo(app::App& app, doc::ObjectId node, const std::string& type, const char* key, float width) {
    const graph::NodeTypeDesc* t = app.registry().find(type);
    const doc::Node* n = app.doc().find_node(node);
    if (!t || !n) return;
    for (const graph::ParamDef& p : t->meta.params) {
        if (p.key != key || p.options.empty()) continue;
        int v = static_cast<int>(p.def[0]);
        if (auto it = n->params.find(key); it != n->params.end() && !it->second.is_string) v = static_cast<int>(std::lround(it->second.v[0]));
        v = std::clamp(v, 0, static_cast<int>(p.options.size()) - 1);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(width);
        ImGui::PushID(key);
        if (ImGui::BeginCombo("##wipe", p.options[static_cast<std::size_t>(v)].c_str())) {
            for (int k = 0; k < static_cast<int>(p.options.size()); ++k)
                if (ImGui::Selectable(p.options[static_cast<std::size_t>(k)].c_str(), k == v))
                    app.session().submit(doc::set_param(node, key, doc::Value::number(static_cast<float>(k))));
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Wipe pattern"));
        ImGui::PopID();
        return;
    }
}

void Gui::layers(app::App& app, realtime::FrameContext& ctx) {
    const doc::Document& d = app.doc();
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(0, ds.y * 0.55f + 22), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ds.x * 0.25f, ds.y * 0.45f - 22), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(1.0f);
    layer_rects_.clear();
    if (!ImGui::Begin(panel_title("Layers"), &show_layers_)) {
        ImGui::End();
        return;
    }
    const std::vector<LayerInfo> rows = layer_infos(d);
    const doc::Node* mixer = rows.empty() ? nullptr : rows.front().mixer;
    if (!mixer)
        for (const doc::Node& n : d.nodes)
            if (n.type == "vjjjj.mix.layers") mixer = &n;
    auto mixer_value = [&](const std::string& key, float def) {
        if (!mixer) return def;
        auto it = mixer->params.find(key);
        return it != mixer->params.end() ? it->second.v[0] : def;
    };
    auto mixer_drag = [&](const char* id, const std::string& key, float def, float width) {
        float v = mixer_value(key, def);
        ImGui::SetNextItemWidth(width);
        if (fine_drag(id, &v, 1, 0.0f, 1.0f)) app.session().submit(doc::set_param(mixer->id, key, doc::Value::number(v), gesture_));
        if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
    };

    if (ImGui::Button(tr("+ Layer"))) add_layer(app, {});
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Adds a clip deck as a new layer of the Layer Mix (created if needed)"));
    if (mixer) {
        ImGui::SameLine();
        ImGui::TextUnformatted(tr("A"));
        ImGui::SameLine();
        float xf = mixer_value("crossfader", 0.5f);
        ImGui::SetNextItemWidth(std::max(60.0f, ImGui::GetContentRegionAvail().x - 120.0f));
        if (ImGui::SliderFloat("##xf", &xf, 0.0f, 1.0f, "")) app.session().submit(doc::set_param(mixer->id, "crossfader", doc::Value::number(xf), gesture_));
        if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) app.session().submit(doc::set_param(mixer->id, "crossfader", doc::Value::number(0.5f)));
        ImGui::SameLine();
        ImGui::TextUnformatted(tr("B"));
        ImGui::SameLine();
        mixer_drag("##master", "master", 1.0f, 60);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("master"));
        // the crossfader as a fade or as a wipe between sides A and B (ADR-046)
        int fmode = static_cast<int>(mixer_value("fader_mode", 0.0f));
        const char* fmodes[] = {tr("Fade"), tr("Wipe")};
        ImGui::SetNextItemWidth(64);
        if (ImGui::Combo("##fmode", &fmode, fmodes, 2)) app.session().submit(doc::set_param(mixer->id, "fader_mode", doc::Value::number(static_cast<float>(fmode))));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Crossfader: fade between sides A and B, or wipe from A to B"));
        if (fmode == 1) wipe_combo(app, mixer->id, mixer->type, "wipe", 110);
    }
    if (rows.empty()) ImGui::TextDisabled(tr("No layers yet. Press + Layer, or click a clip in the Media Bin."));

    const doc::MediaBin* page = d.find_bin(bin_page_);
    if (!page && !d.bins.empty()) page = &d.bins.front();
    const doc::ObjectId target = page ? bin_target(d, *page) : doc::ObjectId{};
    const float aspect = static_cast<float>(d.settings.width) / static_cast<float>(std::max(1u, d.settings.height));
    const float pw = 128.0f, ph = pw / aspect;
    int image_slot = 2;
    for (const LayerInfo& l : rows) {
        const doc::Node& n = *l.deck;
        ImGui::PushID(static_cast<int>(n.id.value & 0x7fffffff));
        ImGui::Separator();
        const ImVec2 row_min = ImGui::GetCursorScreenPos();
        // Live preview of the layer (the deck's output before mixing).
        const ImVec2 q = ImGui::GetCursorScreenPos();
        if (image_slot < kImageSlots) {
            const D3D12_GPU_DESCRIPTOR_HANDLE h = image_for(app, ctx, app.runtime().node_result(n.id), image_slot++);
            ImGui::Image(static_cast<ImTextureID>(h.ptr), ImVec2(pw, ph));
        } else {
            ImGui::Dummy(ImVec2(pw, ph));
        }
        const engine::NodeRuntime* rt = app.runtime().node(n.id);
        if (rt && rt->deck_pending >= 0 && rt->deck_pending != rt->deck_playing)
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(q.x, q.y + ph - 4), ImVec2(q.x + pw * rt->deck_progress, q.y + ph), theme::c().pending);
        if (n.bypass) ImGui::GetWindowDrawList()->AddRectFilled(q, ImVec2(q.x + pw, q.y + ph), theme::c().shade);
        if (n.id == target) ImGui::GetWindowDrawList()->AddRect(q, ImVec2(q.x + pw, q.y + ph), theme::c().target, 0, 0, 2.0f);
        ImGui::SameLine();
        ImGui::BeginGroup();
        const std::string name = layer_name(l);
        if (ImGui::Selectable(name.c_str(), selected_ == n.id, 0, ImVec2(std::max(80.0f, ImGui::GetContentRegionAvail().x - 70), 0))) {
            selected_ = n.id;
            fx_target_ = n.id;
            if (page && page->target != n.id) { // clicking a layer makes it the media bin's target
                doc::MediaBin edit = *page;
                edit.target = n.id;
                app.session().submit(doc::update_bin(std::move(edit)));
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Click: select and make it the Media Bin target. Right-click: copy / paste its FX chain"));
        if (ImGui::BeginPopupContextItem("layer_ctx")) {
            ImGui::TextDisabled(tr("%s"), name.c_str());
            chain_clipboard_menu(app, n.id, 1 << 20);
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        bool bypass = n.bypass;
        if (ImGui::Checkbox(tr("off"), &bypass)) app.session().submit(doc::set_bypass(n.id, bypass));
        // now playing
        const std::vector<std::string> list = doc::deck_clips(n);
        if (rt && rt->deck_playing >= 0 && rt->deck_playing < static_cast<int>(list.size()))
            ImGui::TextColored(theme::c().playing_text, tr("%s"), file_label(list[static_cast<std::size_t>(rt->deck_playing)]).c_str());
        else
            ImGui::TextDisabled(tr("(no clip)"));
        if (l.layer > 0 && mixer) {
            const std::string k = std::to_string(l.layer);
            mixer_drag("##op", "opacity" + k, 1.0f, 60);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("opacity"));
            ImGui::SameLine();
            int mode = static_cast<int>(mixer_value("mode" + k, 0.0f));
            const char* modes[] = {"Normal", "Add", "Screen", "Multiply", "Overlay", "Difference", "Lighten", "Darken"};
            ImGui::SetNextItemWidth(84);
            if (ImGui::Combo("##mode", &mode, modes, 8)) app.session().submit(doc::set_param(mixer->id, "mode" + k, doc::Value::number(static_cast<float>(mode))));
            ImGui::SameLine();
            int side = static_cast<int>(mixer_value("side" + k, 0.0f));
            const char* sides[] = {"A+B", "A", "B"};
            ImGui::SetNextItemWidth(50);
            if (ImGui::Combo("##side", &side, sides, 3)) app.session().submit(doc::set_param(mixer->id, "side" + k, doc::Value::number(static_cast<float>(side))));
        } else {
            ImGui::TextDisabled(tr("not in a Layer Mix"));
        }
        int transition = 1, launch = 0;
        float duration = 1.0f;
        if (auto it = n.params.find("transition"); it != n.params.end()) transition = static_cast<int>(it->second.v[0]);
        if (auto it = n.params.find("duration"); it != n.params.end()) duration = it->second.v[0];
        if (auto it = n.params.find("launch"); it != n.params.end()) launch = static_cast<int>(it->second.v[0]);
        const char* transitions[] = {"Cut", "Crossfade", "Through black", "Wipe"};
        ImGui::SetNextItemWidth(84);
        if (ImGui::Combo("##tr", &transition, transitions, 4)) app.session().submit(doc::set_param(n.id, "transition", doc::Value::number(static_cast<float>(transition))));
        if (transition == 3) wipe_combo(app, n.id, graph::kDeckType, "wipe", 110); // wipe pattern (ADR-046)
        ImGui::SameLine();
        ImGui::SetNextItemWidth(48);
        if (fine_drag("##dur", &duration, 1, 0.0f, 16.0f)) app.session().submit(doc::set_param(n.id, "duration", doc::Value::number(duration), gesture_));
        if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("transition length in beats"));
        ImGui::SameLine();
        const char* launches[] = {"Now", "Beat", "Bar"};
        ImGui::SetNextItemWidth(56);
        if (ImGui::Combo("##launch", &launch, launches, 3)) app.session().submit(doc::set_param(n.id, "launch", doc::Value::number(static_cast<float>(launch))));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("when a triggered clip starts"));
        ImGui::EndGroup();
        const ImVec2 row_max(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), ImGui::GetItemRectMax().y);
        layer_rects_.push_back({n.id, row_min, row_max});
        // Drop a media bin slot on a layer: play it there.
        ImGui::SetCursorScreenPos(row_min);
        ImGui::Dummy(ImVec2(row_max.x - row_min.x, row_max.y - row_min.y));
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("VJ_BIN_SLOT")) {
                SlotPayload pl;
                std::memcpy(&pl, p->Data, sizeof(pl));
                for (const doc::MediaBin& b : d.bins)
                    if (b.id.value == pl.bin) fire_slot(app, b, pl.index, n.id);
            }
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("VJ_FX_TYPE")) add_effect(app, n.id, 1 << 20, static_cast<const char*>(p->Data));
            ImGui::EndDragDropTarget();
        }
        ImGui::PopID();
    }
    ImGui::End();
}

// Files dropped from Explorer: onto a bin cell -> fill from that cell; onto a layer row -> add
// to the bin and play the first one on that layer; anywhere else -> append to the current page.
void Gui::handle_file_drop(app::App& app) {
    std::vector<std::string> dropped;
    POINT drop_at{};
    if (!services_.take_drop(dropped, drop_at)) return;
    add_music(app, dropped); // audio files go to the Music playlist
    std::erase_if(dropped, [](const std::string& p) { return !is_media_file(p); });
    if (dropped.empty()) return;
    const ImVec2 at(static_cast<float>(drop_at.x), static_cast<float>(drop_at.y));
    const doc::Document& d = app.doc();
    doc::ObjectId bin = bin_page_;
    if (!d.find_bin(bin) && !d.bins.empty()) bin = d.bins.front().id;
    for (const BinCell& c : bin_cells_) {
        if (inside(at, c.min, c.max)) {
            add_to_bin(app, c.bin, c.index, dropped);
            return;
        }
    }
    for (const LayerRect& r : layer_rects_) {
        if (inside(at, r.min, r.max)) {
            const doc::MediaBin* b = d.find_bin(bin);
            add_to_bin(app, bin, b ? static_cast<int>(b->slots.size()) : 0, dropped);
            app.session().submit(doc::load_clip(r.deck, dropped.front()));
            return;
        }
    }
    const doc::MediaBin* b = d.find_bin(bin);
    add_to_bin(app, bin, b ? static_cast<int>(b->slots.size()) : 0, dropped);
}

} // namespace vjjjj::shell
