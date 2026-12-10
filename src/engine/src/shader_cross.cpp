#include "vjjjj/engine/shader_cross.hpp"

#include <spirv_msl.hpp>

#include <algorithm>
#include <exception>
#include <format>

namespace vjjjj::engine {

std::vector<std::wstring> spirv_dxc_args() {
    const auto shift = [](int n) { return std::to_wstring(n); };
    return {
        L"-spirv",
        L"-fspv-target-env=vulkan1.1",
        L"-fvk-use-dx-layout", // same constant / structured buffer packing as the DXIL build
        L"-fvk-b-shift", shift(kSpirvBShift), L"0",
        L"-fvk-t-shift", shift(kSpirvTShift), L"0",
        L"-fvk-s-shift", shift(kSpirvSShift), L"0",
        L"-fvk-u-shift", shift(kSpirvUShift), L"0",
        L"-HV", L"2021",
        L"-O3",
    };
}

std::vector<ShaderEntry> shader_entries(std::string_view pipeline) {
    if (pipeline == "pixel") return {{ShaderStage::Pixel, L"ps_6_0", L"main"}};
    if (pipeline == "compute2d") {
        return {{ShaderStage::Vertex, L"vs_6_0", L"vs_main"}, {ShaderStage::Pixel, L"ps_6_0", L"main"},
                {ShaderStage::Compute, L"cs_6_0", L"cs_main"}};
    }
    if (pipeline == "particles") {
        return {{ShaderStage::Vertex, L"vs_6_0", L"vs_main"}, {ShaderStage::Pixel, L"ps_6_0", L"ps_main"},
                {ShaderStage::Compute, L"cs_6_0", L"cs_main"}};
    }
    // mesh
    return {{ShaderStage::Vertex, L"vs_6_0", L"vs_main"}, {ShaderStage::Pixel, L"ps_6_0", L"ps_main"}};
}

namespace {

spv::ExecutionModel model_of(ShaderStage s) {
    switch (s) {
    case ShaderStage::Vertex: return spv::ExecutionModelVertex;
    case ShaderStage::Pixel: return spv::ExecutionModelFragment;
    case ShaderStage::Compute: return spv::ExecutionModelGLCompute;
    }
    return spv::ExecutionModelFragment;
}

// The fixed table from shader_cross.hpp. Returns false for a binding outside it.
bool msl_binding(std::uint32_t binding, spirv_cross::MSLResourceBinding& b) {
    const int n = static_cast<int>(binding);
    if (n == kSpirvBShift) {
        b.msl_buffer = kMslFrameBuffer;
        return true;
    }
    if (n >= kSpirvTShift && n < kSpirvTShift + 8) {
        b.msl_texture = static_cast<std::uint32_t>(n - kSpirvTShift);
        b.msl_buffer = kMslStructuredBuffer; // used only when t6 is a StructuredBuffer
        return true;
    }
    if (n >= kSpirvSShift && n < kSpirvSShift + 2) {
        b.msl_sampler = static_cast<std::uint32_t>(n - kSpirvSShift);
        return true;
    }
    if (n == kSpirvUShift) {
        b.msl_buffer = kMslRwBuffer;
        return true;
    }
    return false;
}

std::string register_name(std::uint32_t binding) {
    const int n = static_cast<int>(binding);
    if (n >= kSpirvUShift) return std::format("u{}", n - kSpirvUShift);
    if (n >= kSpirvSShift) return std::format("s{}", n - kSpirvSShift);
    if (n >= kSpirvTShift) return std::format("t{}", n - kSpirvTShift);
    return std::format("b{}", n - kSpirvBShift);
}

} // namespace

std::expected<MslResult, std::string> spirv_to_msl(std::span<const std::uint32_t> spirv, ShaderStage stage, std::string_view entry) {
    try {
        spirv_cross::CompilerMSL c(spirv.data(), spirv.size());
        const spv::ExecutionModel model = model_of(stage);
        c.set_entry_point(std::string(entry), model);

        spirv_cross::CompilerMSL::Options o = c.get_msl_options();
        o.platform = spirv_cross::CompilerMSL::Options::macOS;
        o.set_msl_version(3, 0);
        c.set_msl_options(o);

        // Bind every resource the entry point uses to the fixed table; anything else is an error,
        // so a shader with a register the Metal backend does not bind fails loudly here.
        const spirv_cross::ShaderResources res = c.get_shader_resources(c.get_active_interface_variables());
        const spirv_cross::SmallVector<spirv_cross::Resource>* lists[] = {
            &res.uniform_buffers, &res.storage_buffers, &res.separate_images, &res.separate_samplers, &res.storage_images,
            &res.sampled_images};
        for (const auto* list : lists) {
            for (const spirv_cross::Resource& r : *list) {
                const std::uint32_t binding = c.get_decoration(r.id, spv::DecorationBinding);
                const std::uint32_t set = c.get_decoration(r.id, spv::DecorationDescriptorSet);
                spirv_cross::MSLResourceBinding b;
                b.stage = model;
                b.desc_set = set;
                b.binding = binding;
                if (set != 0 || !msl_binding(binding, b)) {
                    return std::unexpected(std::format("resource '{}' uses register {} (space {}), which the Metal backend does not bind",
                                                       r.name, register_name(binding), set));
                }
                c.add_msl_resource_binding(b);
            }
        }
        MslResult out;
        out.source = c.compile();
        out.entry = c.get_cleansed_entry_point_name(std::string(entry), model);
        if (stage == ShaderStage::Compute) {
            for (std::uint32_t i = 0; i < 3; ++i) out.threads[i] = std::max(1u, c.get_execution_mode_argument(spv::ExecutionModeLocalSize, i));
        }
        return out;
    } catch (const std::exception& e) {
        return std::unexpected(std::string("SPIR-V to MSL: ") + e.what());
    }
}

} // namespace vjjjj::engine
