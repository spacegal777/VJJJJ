#pragma once
// Automatic node layout ("Clean up graph", like DaVinci Resolve's Clean Up Node Graph).
// Pure CPU, no document access: the caller passes node sizes and links and gets positions back.
#include <cstdint>
#include <vector>

namespace vjjjj::graph {

struct LayoutNode {
    std::uint64_t id = 0;
    float x = 0, y = 0; // current position (top-left); used for the anchor and as a tie-break
    float w = 140, h = 60;
};

struct LayoutLink {
    std::uint64_t from = 0, to = 0;
    int to_input = 0; // input index on `to` (keeps pin order: input 0 above input 1)
};

struct LayoutOptions {
    float column_gap = 70;
    float row_gap = 28;
    float component_gap = 80; // between unconnected sub-graphs
    float pin_pitch = 21;     // vertical distance between two input pins of a node
    float grid = 10;          // x and the anchor snap to this grid (0 = off); y stays pin-aligned
};

struct LayoutPos {
    std::uint64_t id = 0;
    float x = 0, y = 0;
};

// Data flows left to right: every node sits in a column right of all its inputs, as close to its
// consumers as possible. Nodes in a column are ordered to reduce crossings and placed so that their
// output lines up with the input it feeds. Unconnected sub-graphs are stacked top to bottom in
// their old order; nodes without any link form rows at the bottom. The result keeps the top-left of the old bounding box.
// Links that would form a cycle are ignored for the ranking. Links to unknown ids are ignored.
std::vector<LayoutPos> auto_layout(const std::vector<LayoutNode>& nodes, const std::vector<LayoutLink>& links,
                                   const LayoutOptions& opt = {});

} // namespace vjjjj::graph
