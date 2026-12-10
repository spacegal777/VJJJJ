#pragma once
// Every library shader (shaders/builtin, shaders/examples) translated HLSL -> SPIR-V -> MSL.
// Shared by the translation test (all platforms) and the Metal compile test (macOS).

#include "vjjjj/engine/dxc.hpp"
#include "vjjjj/engine/shader_cross.hpp"

#include <string>
#include <vector>

namespace vjjjj::test {

struct MslStage {
    std::string file;  // shader file name
    std::string entry; // HLSL entry point
    engine::ShaderStage stage;
    engine::MslResult msl;
};

struct MslCorpus {
    std::size_t files = 0;
    std::vector<MslStage> stages;
    std::vector<std::string> failures; // "<file> (<step>): <message>"
};

MslCorpus translate_library(const engine::Dxc& dxc);

} // namespace vjjjj::test
