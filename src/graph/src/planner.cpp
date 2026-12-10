#include "vjjjj/graph/planner.hpp"

#include "vjjjj/graph/registry.hpp"

#include <algorithm>
#include <unordered_map>

namespace vjjjj::graph {

Plan build_plan(const doc::Document& d, const InputResolver& inputs_of, const std::vector<doc::ObjectId>& extra_roots) {
    Plan plan;
    for (const doc::Node& n : d.nodes) {
        if (n.type == kOutputType) {
            if (!plan.output.valid()) {
                plan.output = n.id;
            } else {
                plan.issues.push_back({n.id, "only the first Output node is used"});
            }
        }
    }

    enum class Mark : std::uint8_t { None, Visiting, Done };
    std::unordered_map<doc::ObjectId, Mark> marks;

    // Iterative DFS post-order (graphs from users can be deep).
    struct Frame {
        doc::ObjectId id;
        std::size_t next_input = 0;
    };
    auto visit = [&](doc::ObjectId root) {
        if (!d.find_node(root) || marks[root] == Mark::Done) return;
        std::vector<Frame> stack{{root}};
        std::vector<PlanStep> pending; // parallel to stack
        marks[root] = Mark::Visiting;
        while (!stack.empty()) {
            Frame& f = stack.back();
            const doc::Node* node = d.find_node(f.id);
            const std::vector<std::string>* inputs = inputs_of(*node);
            if (f.next_input == 0 && pending.size() < stack.size()) {
                PlanStep step{f.id, {}};
                if (inputs) step.inputs.resize(inputs->size());
                pending.push_back(std::move(step));
                if (!inputs) plan.issues.push_back({f.id, "unknown node type '" + node->type + "'"});
            }
            if (inputs && f.next_input < inputs->size()) {
                const std::size_t idx = f.next_input++;
                const doc::Link* link = d.find_input_link(f.id, (*inputs)[idx]);
                if (!link || !d.find_node(link->from)) continue;
                pending.back().inputs[idx] = link->from;
                Mark& m = marks[link->from];
                if (m == Mark::Visiting) {
                    plan.issues.push_back({f.id, "cycle through input '" + (*inputs)[idx] + "' ignored"});
                    pending.back().inputs[idx] = {};
                } else if (m == Mark::None) {
                    m = Mark::Visiting;
                    stack.push_back({link->from});
                }
                continue;
            }
            marks[f.id] = Mark::Done;
            plan.steps.push_back(std::move(pending.back()));
            pending.pop_back();
            stack.pop_back();
        }
    };

    if (plan.output.valid()) visit(plan.output);
    for (doc::ObjectId r : extra_roots) visit(r);

    // Links into inputs a node does not declare (e.g. a user shader lost an input) are reported.
    for (const doc::Link& l : d.links) {
        const doc::Node* to = d.find_node(l.to);
        if (!to) continue;
        const std::vector<std::string>* inputs = inputs_of(*to);
        if (inputs && std::find(inputs->begin(), inputs->end(), l.to_input) == inputs->end()) {
            plan.issues.push_back({l.to, "link into unknown input '" + l.to_input + "' ignored"});
        }
    }
    return plan;
}

} // namespace vjjjj::graph
