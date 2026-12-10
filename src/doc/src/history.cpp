#include "vjjjj/doc/history.hpp"

namespace vjjjj::doc {
namespace {
const std::string kEmpty;

// Version counters must keep increasing across undo/redo so the renderer notices the change.
std::shared_ptr<Document> restore(const DocPtr& target, const DocPtr& current, bool with_layout) {
    auto d = std::make_shared<Document>(*target);
    d->structure_version = current->structure_version + 1;
    d->value_version = current->value_version + 1;
    d->file_path = current->file_path;
    // Layout (node positions) is not part of undo: keep where the user left the nodes, unless
    // the step itself was a layout step (Clean up graph).
    if (with_layout) return d;
    for (Node& n : d->nodes) {
        if (const Node* cur = current->find_node(n.id)) {
            n.x = cur->x;
            n.y = cur->y;
        }
    }
    return d;
}
} // namespace

DocPtr History::apply(const DocPtr& current, Command& cmd) {
    auto next = std::make_shared<Document>(*current);
    if (!cmd.edit || !cmd.edit(*next)) {
        return nullptr;
    }
    if (cmd.undoable) {
        const bool merge = cmd.merge_key != 0 && cmd.merge_key == last_merge_key_ && !undo_.empty();
        if (!merge) {
            push_undo({current, cmd.label, cmd.merge_key, cmd.layout_step});
        }
        redo_.clear();
        last_merge_key_ = cmd.merge_key;
    } else {
        // Non-undoable edits (layout) create no undo entry; restore() keeps current positions.
        // They still break gesture merging.
        last_merge_key_ = 0;
    }
    return next;
}

DocPtr History::undo(const DocPtr& current) {
    if (undo_.empty()) {
        return nullptr;
    }
    Entry e = std::move(undo_.back());
    undo_.pop_back();
    redo_.push_back({current, e.label, 0, e.layout});
    last_merge_key_ = 0;
    return restore(e.doc, current, e.layout);
}

DocPtr History::redo(const DocPtr& current) {
    if (redo_.empty()) {
        return nullptr;
    }
    Entry e = std::move(redo_.back());
    redo_.pop_back();
    undo_.push_back({current, e.label, 0, e.layout});
    last_merge_key_ = 0;
    return restore(e.doc, current, e.layout);
}

DocPtr History::replace(const DocPtr& current, DocPtr next, std::string label) {
    push_undo({current, std::move(label), 0});
    redo_.clear();
    last_merge_key_ = 0;
    auto d = std::make_shared<Document>(*next);
    d->structure_version = current->structure_version + 1;
    d->value_version = current->value_version + 1;
    return d;
}

void History::clear() {
    undo_.clear();
    redo_.clear();
    last_merge_key_ = 0;
}

void History::push_undo(Entry e) {
    undo_.push_back(std::move(e));
    while (undo_.size() > capacity_) {
        undo_.pop_front();
    }
}

const std::string& History::undo_label() const {
    return undo_.empty() ? kEmpty : undo_.back().label;
}

const std::string& History::redo_label() const {
    return redo_.empty() ? kEmpty : redo_.back().label;
}

} // namespace vjjjj::doc
