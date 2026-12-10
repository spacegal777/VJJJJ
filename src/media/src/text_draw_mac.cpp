// TextRasterizer drawing on macOS: CoreText layout, drawn by CoreGraphics straight into the slot
// (premultiplied BGRA8, the same layout DirectWrite produces on Windows).
#include "text_draw.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vjjjj::media::detail {

namespace {

// Releases a CoreFoundation object at the end of a scope.
template <class T>
class CfRef {
public:
    explicit CfRef(T ref = nullptr) : ref_(ref) {}
    ~CfRef() {
        if (ref_) CFRelease(ref_);
    }
    CfRef(const CfRef&) = delete;
    CfRef& operator=(const CfRef&) = delete;
    void reset(T ref) {
        if (ref_) CFRelease(ref_);
        ref_ = ref;
    }
    T get() const { return ref_; }
    explicit operator bool() const { return ref_ != nullptr; }

private:
    T ref_;
};

CfRef<CFStringRef> cf_string(const std::string& s) {
    CFStringRef r = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(s.data()), static_cast<CFIndex>(s.size()),
                                            kCFStringEncodingUTF8, false);
    return CfRef<CFStringRef>(r ? r : CFStringCreateWithCString(nullptr, "", kCFStringEncodingUTF8));
}

} // namespace

struct TextDrawer::Impl {
    std::uint32_t width = 0, height = 0;
    CGColorSpaceRef space = nullptr;
    CGColorRef white = nullptr;
};

TextDrawer::TextDrawer(std::uint32_t width, std::uint32_t height) : impl_(std::make_unique<Impl>()) {
    impl_->width = width;
    impl_->height = height;
    impl_->space = CGColorSpaceCreateDeviceRGB();
    impl_->white = CGColorCreateSRGB(1, 1, 1, 1);
    if (!impl_->space || !impl_->white) init_error_ = "CoreGraphics initialisation failed";
}

TextDrawer::~TextDrawer() {
    if (impl_->white) CGColorRelease(impl_->white);
    if (impl_->space) CGColorSpaceRelease(impl_->space);
}

bool TextDrawer::ok() const {
    return impl_->space && impl_->white;
}

const std::string& TextDrawer::init_error() const {
    return init_error_;
}

std::string TextDrawer::draw(const TextStyle& style, std::uint8_t* dst, std::uint32_t pitch) {
    const Impl& m = *impl_;
    for (std::uint32_t y = 0; y < m.height; ++y) std::memset(dst + static_cast<std::size_t>(y) * pitch, 0, static_cast<std::size_t>(m.width) * 4);
    CGContextRef ctx = CGBitmapContextCreate(dst, m.width, m.height, 8, pitch, m.space,
                                             kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little); // BGRA in memory
    if (!ctx) return "cannot create the text bitmap";

    // "Segoe UI" (the project default, a Windows font) and an empty name use the system font.
    const CGFloat size = std::clamp(style.size, 1.0f, 2000.0f);
    CfRef<CTFontRef> font(style.font.empty() || style.font == "Segoe UI"
                              ? CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, size, nullptr)
                              : CTFontCreateWithName(cf_string(style.font).get(), size, nullptr));
    const CTFontSymbolicTraits traits = (style.bold ? kCTFontTraitBold : 0u) | (style.italic ? kCTFontTraitItalic : 0u);
    if (font && traits) {
        if (CTFontRef styled = CTFontCreateCopyWithSymbolicTraits(font.get(), size, nullptr, traits, traits)) font.reset(styled);
    }
    if (!font) {
        CGContextRelease(ctx);
        return "cannot create font '" + style.font + "'";
    }

    const CTTextAlignment align = style.align == 0 ? kCTTextAlignmentLeft : style.align == 2 ? kCTTextAlignmentRight : kCTTextAlignmentCenter;
    const CTParagraphStyleSetting setting{kCTParagraphStyleSpecifierAlignment, sizeof(align), &align};
    CfRef<CTParagraphStyleRef> paragraph(CTParagraphStyleCreate(&setting, 1));
    const void* keys[] = {kCTFontAttributeName, kCTForegroundColorAttributeName, kCTParagraphStyleAttributeName};
    const void* values[] = {font.get(), m.white, paragraph.get()};
    CfRef<CFDictionaryRef> attributes(
        CFDictionaryCreate(nullptr, keys, values, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    CfRef<CFStringRef> text = cf_string(style.text);
    CfRef<CFAttributedStringRef> attributed(CFAttributedStringCreate(nullptr, text.get(), attributes.get()));
    CfRef<CTFramesetterRef> framesetter(CTFramesetterCreateWithAttributedString(attributed.get()));

    // Same layout box as on Windows: `wrap` of the width, centred; the text block is centred
    // vertically.
    const CGFloat layout_w = static_cast<CGFloat>(m.width) * std::clamp(style.wrap, 0.05f, 1.0f);
    const CGSize fit = CTFramesetterSuggestFrameSizeWithConstraints(framesetter.get(), CFRangeMake(0, 0), nullptr,
                                                                    CGSizeMake(layout_w, CGFLOAT_MAX), nullptr);
    const CGFloat text_h = std::min<CGFloat>(std::ceil(fit.height), static_cast<CGFloat>(m.height));
    const CGRect rect = CGRectMake((static_cast<CGFloat>(m.width) - layout_w) * 0.5, (static_cast<CGFloat>(m.height) - text_h) * 0.5,
                                   layout_w, text_h);
    CfRef<CGPathRef> path(CGPathCreateWithRect(rect, nullptr));
    CfRef<CTFrameRef> frame(CTFramesetterCreateFrame(framesetter.get(), CFRangeMake(0, 0), path.get(), nullptr));
    CGContextSetTextMatrix(ctx, CGAffineTransformIdentity);
    CTFrameDraw(frame.get(), ctx);
    CGContextFlush(ctx);
    CGContextRelease(ctx);
    return {};
}

} // namespace vjjjj::media::detail
