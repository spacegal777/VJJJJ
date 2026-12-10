#pragma once

#include "vjjjj/doc/document.hpp"

#include <functional>
#include <string>
#include <vector>

namespace vjjjj::graph {

struct PlanStep {
    doc::ObjectId node;
    std::vector<doc::ObjectId> inputs; // per declared input; invalid id = unconnected
};

struct PlanIssue {
    doc::ObjectId node;
    std::string message;
};

struct Plan {
    std::vector<PlanStep> steps; // dependency order: inputs before consumers
    doc::ObjectId output;        // the active output node (invalid if none)
    std::vector<PlanIssue> issues;
};

// Returns the declared input names of a node, or nullptr if the node type is unknown.
using InputResolver = std::function<const std::vector<std::string>*(const doc::Node&)>;

// Topologically orders every node needed by the output and by `extra_roots` (e.g. the node being
// previewed in the editor). Pure CPU work, no allocation of GPU resources.
[[nodiscard]] Plan build_plan(const doc::Document& doc, const InputResolver& inputs_of,
                              const std::vector<doc::ObjectId>& extra_roots = {});

} // namespace vjjjj::graph
