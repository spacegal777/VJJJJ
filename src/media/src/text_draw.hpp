#pragma once
// Platform part of TextRasterizer: draws one text image on the rasterizer thread.
// text_draw_win.cpp (DirectWrite / Direct2D) and text_draw_mac.mm (CoreText).

#include "vjjjj/media/text_rasterizer.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace vjjjj::media::detail {

class TextDrawer {
public:
    // Created and destroyed on the rasterizer thread (Windows: initialises COM there).
    TextDrawer(std::uint32_t width, std::uint32_t height);
    ~TextDrawer();
    TextDrawer(const TextDrawer&) = delete;
    TextDrawer& operator=(const TextDrawer&) = delete;

    [[nodiscard]] bool ok() const;
    [[nodiscard]] const std::string& init_error() const;
    // Draws white, premultiplied BGRA8 text into `dst` (width x height, rows `pitch` bytes
    // apart). Returns a problem to show in the editor, or "" when the text drew fine.
    std::string draw(const TextStyle& style, std::uint8_t* dst, std::uint32_t pitch);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::string init_error_;
};

} // namespace vjjjj::media::detail
