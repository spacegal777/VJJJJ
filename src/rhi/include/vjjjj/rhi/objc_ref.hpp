#pragma once
// Owning reference to an Objective-C object (Metal device, texture, pipeline, ...) that plain C++
// code can hold, copy and destroy. Objective-C objects are CoreFoundation-compatible, so
// CFRetain / CFRelease manage them without Objective-C in the header. macOS only.
//
// In Objective-C++ (ARC):  ObjRef::adopt((__bridge_retained void*)obj)  stores a new object,
//                          (__bridge id<MTLTexture>)ref.get()           reads it back.

#include <CoreFoundation/CoreFoundation.h>

#include <utility>

namespace vjjjj::rhi {

class ObjRef {
public:
    ObjRef() = default;
    ObjRef(std::nullptr_t) {}
    // Takes over a reference the caller already owns (+1, e.g. from __bridge_retained).
    [[nodiscard]] static ObjRef adopt(void* object) {
        ObjRef r;
        r.p_ = object;
        return r;
    }
    ~ObjRef() { reset(); }
    ObjRef(const ObjRef& o) : p_(o.p_) {
        if (p_) CFRetain(p_);
    }
    ObjRef& operator=(const ObjRef& o) {
        if (this != &o) {
            if (o.p_) CFRetain(o.p_);
            reset();
            p_ = o.p_;
        }
        return *this;
    }
    ObjRef(ObjRef&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    ObjRef& operator=(ObjRef&& o) noexcept {
        if (this != &o) {
            reset();
            p_ = std::exchange(o.p_, nullptr);
        }
        return *this;
    }
    void reset() {
        if (p_) CFRelease(p_);
        p_ = nullptr;
    }

    [[nodiscard]] void* get() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    friend bool operator==(const ObjRef& r, std::nullptr_t) { return r.p_ == nullptr; }

private:
    void* p_ = nullptr;
};

} // namespace vjjjj::rhi
