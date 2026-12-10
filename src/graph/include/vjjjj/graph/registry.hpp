#pragma once

#include "vjjjj/graph/shader_meta.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace vjjjj::graph {

enum class NodeKind {
    Shader,     // built-in shader node (shaders/builtin/*.hlsl)
    ShaderFile, // user shader file; inputs/params come from the file at run time
    Video,      // video/image file through the media engine
    Output,     // the program output
    Text,       // DirectWrite text, rasterised off-thread
    Deck,       // clip deck: a list of video/image clips, one playing, triggered with transitions
};

struct NodeTypeDesc {
    std::string type;
    std::string name;
    std::string category;
    NodeKind kind = NodeKind::Shader;
    std::filesystem::path shader_path; // Shader kind
    ShaderMeta meta;                   // inputs + params (static part for ShaderFile/Video)
};

// Node types known at start-up. Immutable after load(); safe to read from any thread.
class NodeRegistry {
public:
    // Loads built-in shader nodes from `shader_dir/builtin` and registers the code-defined types.
    // Returns human-readable problems (bad metadata) without failing the whole load.
    std::vector<std::string> load(const std::filesystem::path& shader_dir);

    [[nodiscard]] const NodeTypeDesc* find(const std::string& type) const;
    [[nodiscard]] const std::vector<NodeTypeDesc>& types() const { return types_; }
    [[nodiscard]] const std::filesystem::path& shader_dir() const { return shader_dir_; }

private:
    std::vector<NodeTypeDesc> types_;
    std::filesystem::path shader_dir_;
};

inline constexpr const char* kOutputType = "vjjjj.output";
inline constexpr const char* kVideoType = "vjjjj.media.video";
inline constexpr const char* kShaderFileType = "vjjjj.shader.file";
inline constexpr const char* kTextType = "vjjjj.gen.text";
inline constexpr const char* kDeckType = "vjjjj.media.deck";

} // namespace vjjjj::graph
