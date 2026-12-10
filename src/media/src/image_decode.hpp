#pragma once
// Still-image decoding for cover art, one file per platform: image_decode_win.cpp (WIC) and
// image_decode_mac.cpp (ImageIO).

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace vjjjj::media::detail {

// Decodes an image (bytes in memory, or `file` when it is not null) into a size x size RGBA8
// centre crop. Empty on failure.
std::vector<std::uint8_t> decode_cover(const std::uint8_t* bytes, std::size_t n, const std::filesystem::path* file, int size);

} // namespace vjjjj::media::detail
