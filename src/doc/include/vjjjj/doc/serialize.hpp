#pragma once

#include "vjjjj/doc/document.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace vjjjj::doc {

// JSON project format, schema version kSchemaVersion (PROJECT_FORMAT.md).
[[nodiscard]] std::string to_json(const Document& doc);
[[nodiscard]] std::expected<Document, std::string> from_json(std::string_view json);

// Clipboard format for copied nodes: {"format": "vjjjj.nodes", "nodes": [...], "links": [...]}.
[[nodiscard]] std::string fragment_to_json(const Fragment& f);
[[nodiscard]] std::expected<Fragment, std::string> fragment_from_json(std::string_view json);

// Atomic file save (write temp, then replace) and load. Paths are UTF-8.
[[nodiscard]] std::expected<void, std::string> save_file(const Document& doc, const std::string& path);
[[nodiscard]] std::expected<Document, std::string> load_file(const std::string& path);

// Resolve a media path stored in a project: absolute paths stay; relative ones are relative to
// the project file's directory. And the reverse, used when saving.
[[nodiscard]] std::string resolve_media_path(const Document& doc, const std::string& stored);
[[nodiscard]] std::string make_stored_path(const std::string& project_path, const std::string& absolute);
// Every media reference (node media params, deck clips, bin slots) resolved to an absolute path,
// so the document can be written somewhere other than next to its project.
void make_media_absolute(Document& doc);

} // namespace vjjjj::doc
