#include "vjjjj/engine/dxc.hpp"

#include "dxc_load.hpp"

// dxcapi.h needs the Windows COM declarations on Windows; elsewhere it brings its own
// (WinAdapter.h, shipped with DXC).
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#endif
#include <dxcapi.h>

#include <cstring>
#include <utility>

namespace vjjjj::engine {

namespace {

// Minimal owning COM reference (wrl's ComPtr is Windows-only).
template <class T>
class Ref {
public:
    Ref() = default;
    ~Ref() { reset(); }
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    Ref(Ref&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    Ref& operator=(Ref&& o) noexcept {
        if (this != &o) {
            reset();
            p_ = std::exchange(o.p_, nullptr);
        }
        return *this;
    }
    void reset() {
        if (p_) p_->Release();
        p_ = nullptr;
    }
    T** put() {
        reset();
        return &p_;
    }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }

private:
    T* p_ = nullptr;
};

} // namespace

struct Dxc::Impl {
    Ref<IDxcCompiler3> compiler;
    std::uint64_t compiler_id = 0;
};

Dxc::Dxc() = default;
Dxc::~Dxc() = default;
Dxc::Dxc(Dxc&&) noexcept = default;
Dxc& Dxc::operator=(Dxc&&) noexcept = default;

std::expected<Dxc, std::string> Dxc::create() {
    const detail::DxcLibrary& lib = detail::load_dxc_library();
    if (!lib.create_instance) return std::unexpected(lib.error);
    auto create = reinterpret_cast<DxcCreateInstanceProc>(lib.create_instance);
    Dxc d;
    d.impl_ = std::make_unique<Impl>();
    d.impl_->compiler_id = lib.compiler_id;
    if (FAILED(create(CLSID_DxcCompiler, IID_PPV_ARGS(d.impl_->compiler.put())))) {
        return std::unexpected(std::string("cannot create a DXC compiler instance"));
    }
    return d;
}

std::uint64_t Dxc::compiler_id() const {
    return impl_ ? impl_->compiler_id : 0;
}

std::expected<std::vector<std::uint8_t>, std::string> Dxc::compile(std::string_view source, std::span<const std::wstring> args) const {
    if (!impl_ || !impl_->compiler) return std::unexpected(std::string("DXC is not loaded"));
    std::vector<LPCWSTR> argv;
    argv.reserve(args.size());
    for (const std::wstring& a : args) argv.push_back(a.c_str());
    const DxcBuffer buf{source.data(), source.size(), DXC_CP_UTF8};
    Ref<IDxcResult> result;
    if (FAILED(impl_->compiler->Compile(&buf, argv.data(), static_cast<UINT32>(argv.size()), nullptr, IID_PPV_ARGS(result.put())))) {
        return std::unexpected(std::string("DXC Compile call failed"));
    }
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    if (FAILED(status)) {
        Ref<IDxcBlobUtf8> errors;
        result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(errors.put()), nullptr);
        if (errors && errors->GetStringLength()) return std::unexpected(std::string(errors->GetStringPointer(), errors->GetStringLength()));
        return std::unexpected(std::string("compile failed"));
    }
    Ref<IDxcBlob> object;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(object.put()), nullptr);
    if (!object || object->GetBufferSize() == 0) return std::unexpected(std::string("DXC produced no object"));
    const auto* p = static_cast<const std::uint8_t*>(object->GetBufferPointer());
    return std::vector<std::uint8_t>(p, p + object->GetBufferSize());
}

std::expected<std::vector<std::uint32_t>, std::string> compile_spirv(const Dxc& dxc, std::string_view source, const ShaderEntry& entry) {
    std::vector<std::wstring> args = {L"-E", entry.entry, L"-T", entry.target};
    for (std::wstring& a : spirv_dxc_args()) args.push_back(std::move(a));
    auto object = dxc.compile(source, args);
    if (!object) return std::unexpected(std::move(object.error()));
    if (object->size() % 4 != 0) return std::unexpected(std::string("SPIR-V size is not a multiple of 4"));
    std::vector<std::uint32_t> words(object->size() / 4);
    std::memcpy(words.data(), object->data(), object->size());
    return words;
}

} // namespace vjjjj::engine
