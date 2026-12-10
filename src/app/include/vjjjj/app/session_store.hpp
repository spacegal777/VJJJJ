#pragma once

#include "vjjjj/doc/document.hpp"

#include <filesystem>
#include <optional>

namespace vjjjj::app {

// Last session (ADR-042): what was open when VJJJJ closed comes back on the next start, saved or
// not (the Media Bin, decks, effects, everything in the document).
//   <dir>/last.vjjjj        the document, media paths absolute (it does not live next to the project)
//   <dir>/last_session.txt  origin=<project file or empty>  dirty=<0|1>
// Pure file IO, no threads; callers decide when to call it (never on the render thread).

struct RestoredSession {
    doc::Document doc; // file_path = the project it came from ("" = untitled)
    bool dirty = false;
};

// Writes atomically. False on any IO error (logged).
bool save_last_session(const std::filesystem::path& dir, const doc::Document& d, bool dirty);

// Clean and the project file still exists: the project file itself. Otherwise the autosaved copy,
// pointed back at its project. Nothing saved yet (or unreadable): nullopt.
[[nodiscard]] std::optional<RestoredSession> load_last_session(const std::filesystem::path& dir);

} // namespace vjjjj::app
