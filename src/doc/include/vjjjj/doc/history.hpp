#pragma once

#include "vjjjj/doc/commands.hpp"
#include "vjjjj/doc/document.hpp"

#include <cstddef>
#include <deque>
#include <memory>
#include <string>

namespace vjjjj::doc {

using DocPtr = std::shared_ptr<const Document>;

// Undo/redo by immutable document snapshots. Owned by the control thread.
class History {
public:
    explicit History(std::size_t capacity = 256) : capacity_(capacity) {}

    // Applies `cmd` (Edit kind) to `current`. Returns the new document, or nullptr if rejected.
    DocPtr apply(const DocPtr& current, Command& cmd);
    DocPtr undo(const DocPtr& current);
    DocPtr redo(const DocPtr& current);
    // Replaces the document as a single undoable step (load / new).
    DocPtr replace(const DocPtr& current, DocPtr next, std::string label);
    void clear();

    [[nodiscard]] bool can_undo() const { return !undo_.empty(); }
    [[nodiscard]] bool can_redo() const { return !redo_.empty(); }
    [[nodiscard]] const std::string& undo_label() const;
    [[nodiscard]] const std::string& redo_label() const;

private:
    struct Entry {
        DocPtr doc; // state before the step
        std::string label;
        std::uint64_t merge_key = 0;
        bool layout = false; // the step moved nodes: undo / redo restore its positions too
    };
    void push_undo(Entry e);

    std::size_t capacity_;
    std::deque<Entry> undo_;
    std::deque<Entry> redo_;
    std::uint64_t last_merge_key_ = 0;
};

} // namespace vjjjj::doc
