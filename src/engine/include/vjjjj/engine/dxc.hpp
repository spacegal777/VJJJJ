#pragma once
// DirectX Shader Compiler, loaded at run time on every platform (ADR-049, ADR-051).
// Windows: dxcompiler.dll next to the executable. macOS: libdxcompiler.dylib next to the
// executable or in the app bundle's Frameworks folder.
// Compiling is slow: call it on a worker thread or at start-up, never on the render thread.

#include "vjjjj/engine/shader_cross.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vjjjj::engine {

// One compiler instance. Not thread-safe: use one per thread.
class Dxc {
public:
    Dxc();
    ~Dxc();
    Dxc(Dxc&&) noexcept;
    Dxc& operator=(Dxc&&) noexcept;

    // Loads the DXC library (once per process) and creates a compiler.
    [[nodiscard]] static std::expected<Dxc, std::string> create();

    // Compiles HLSL (UTF-8) with the given DXC arguments (-E, -T, ...). Returns the object
    // (DXIL or SPIR-V), or the compiler's messages.
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> compile(std::string_view source,
                                                                                std::span<const std::wstring> args) const;

    // Identifies the loaded compiler build (size and modification time of the library), so a
    // different compiler never reuses cached shader objects.
    [[nodiscard]] std::uint64_t compiler_id() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// SPIR-V for one entry point, with the binding layout of spirv_dxc_args().
[[nodiscard]] std::expected<std::vector<std::uint32_t>, std::string> compile_spirv(const Dxc& dxc, std::string_view source,
                                                                                   const ShaderEntry& entry);

} // namespace vjjjj::engine
