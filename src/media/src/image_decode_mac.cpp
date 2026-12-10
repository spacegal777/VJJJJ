// Cover art decoding on macOS: ImageIO + CoreGraphics.
#include "image_decode.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <algorithm>
#include <string>

namespace vjjjj::media::detail {

std::vector<std::uint8_t> decode_cover(const std::uint8_t* bytes, std::size_t n, const std::filesystem::path* file, int size) {
    std::vector<std::uint8_t> out;
    CGImageSourceRef src = nullptr;
    if (file) {
        const std::string p = file->string();
        CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(p.data()),
                                                               static_cast<CFIndex>(p.size()), false);
        if (url) {
            src = CGImageSourceCreateWithURL(url, nullptr);
            CFRelease(url);
        }
    } else if (bytes && n > 0) {
        CFDataRef data = CFDataCreate(nullptr, bytes, static_cast<CFIndex>(n));
        if (data) {
            src = CGImageSourceCreateWithData(data, nullptr);
            CFRelease(data);
        }
    }
    if (!src) return out;
    CGImageRef image = CGImageSourceCreateImageAtIndex(src, 0, nullptr);
    CFRelease(src);
    if (!image) return out;
    const std::size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
    if (w > 0 && h > 0) {
        // Centre crop to a square, scaled to size x size (premultiplied RGBA, then straight alpha
        // like WIC's 32bppRGBA).
        const double side = static_cast<double>(std::min(w, h));
        const double scale = static_cast<double>(size) / side;
        std::vector<std::uint8_t> px(static_cast<std::size_t>(size) * size * 4, 0);
        CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef ctx = CGBitmapContextCreate(px.data(), static_cast<std::size_t>(size), static_cast<std::size_t>(size), 8,
                                                 static_cast<std::size_t>(size) * 4, rgb,
                                                 kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
        CGColorSpaceRelease(rgb);
        if (ctx) {
            CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
            const double dw = static_cast<double>(w) * scale, dh = static_cast<double>(h) * scale;
            CGContextDrawImage(ctx, CGRectMake((size - dw) * 0.5, (size - dh) * 0.5, dw, dh), image);
            CGContextRelease(ctx);
            for (std::size_t i = 0; i < px.size(); i += 4) {
                const unsigned a = px[i + 3];
                if (a == 0 || a == 255) continue;
                for (int c = 0; c < 3; ++c) px[i + c] = static_cast<std::uint8_t>(std::min(255u, px[i + c] * 255u / a));
            }
            out = std::move(px);
        }
    }
    CGImageRelease(image);
    return out;
}

} // namespace vjjjj::media::detail
