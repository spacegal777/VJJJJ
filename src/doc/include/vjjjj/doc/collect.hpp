#pragma once

#include "vjjjj/doc/commands.hpp"
#include "vjjjj/doc/document.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vjjjj::doc {

// Collect Media (ADR-039): copies the media a project uses into a folder next to the project file
// so the set keeps working when the originals move and can be carried to another machine.

// Every media file the document refers to (node media params, deck clips, bin slots, playlist), resolved
// against the project, without duplicates, in document order. Shader sources are left out: their
// #include lines are relative to where they are, so copying them alone would break them.
[[nodiscard]] std::vector<std::string> referenced_media(const Document& d);

// "<project folder>/<project name>_media".
[[nodiscard]] std::string collect_folder(const std::string& project_path);

struct MediaCopy {
    std::string source;      // absolute
    std::string dest;        // absolute, inside the collect folder
    std::uint64_t bytes = 0; // size of the source
    bool reuse = false;      // dest already holds this file (same name and size): no copy needed
};

struct CollectPlan {
    std::string folder;
    std::vector<MediaCopy> copies;    // files to copy (or reuse) and relink
    std::vector<std::string> missing; // referenced files that do not exist (left as they are)
    int already_inside = 0;           // files already in the project folder (left as they are)
    std::uint64_t bytes_to_copy = 0;  // sum over copies that are not reused
};

// Looks at the file system (sizes, existing files) but changes nothing. Two sources with the same
// file name get "name (2).ext", ... so neither overwrites the other.
[[nodiscard]] CollectPlan plan_collect(const std::vector<std::string>& sources, const std::string& project_path);

// Points every reference to a moved source at its copy (stored relative to the project). One undo
// step; references to other files are left alone. Rejected (no step) when nothing matches.
CommandPtr relink_media(std::vector<MediaCopy> copies);

} // namespace vjjjj::doc
