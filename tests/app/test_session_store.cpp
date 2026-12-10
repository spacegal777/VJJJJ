// Last session (ADR-042): what was open at exit comes back, Media Bin included.
#include "vjjjj/app/session.hpp"
#include "vjjjj/app/session_store.hpp"
#include "vjjjj/doc/commands.hpp"
#include "vjjjj/doc/serialize.hpp"

#include <catch2/catch_test_macros.hpp>


#include <chrono>
#include <filesystem>
#include <thread>

using namespace vjjjj;
namespace fs = std::filesystem;

namespace {
std::string u8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}
doc::Document with_bin(const std::string& slot_path) {
    doc::Document d = doc::make_default_document();
    doc::MediaBin b;
    b.id = doc::ObjectId::generate();
    b.name = "Page 1";
    b.slots.resize(2);
    b.slots[0].path = slot_path;
    d.bins.push_back(b);
    return d;
}
} // namespace

TEST_CASE("Last session: unsaved bins come back, clean projects reopen from their file", "[app][session]") {
    const fs::path root = fs::temp_directory_path() / ("vjjjj_last_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    fs::remove_all(root, ec);
    const fs::path dir = root / "session";
    REQUIRE_FALSE(app::load_last_session(dir)); // nothing saved yet

    // Untitled, with a clip in the bin: restored as it was, still unsaved.
    REQUIRE(app::save_last_session(dir, with_bin("C:/clips/loop.mp4"), true));
    auto r = app::load_last_session(dir);
    REQUIRE(r);
    REQUIRE(r->dirty);
    REQUIRE(r->doc.file_path.empty());
    REQUIRE(r->doc.bins.size() == 1);
    REQUIRE(r->doc.bins[0].slots[0].path == "C:/clips/loop.mp4");

    // A saved project with a relative media path, then edited: the copy keeps working although it
    // is stored elsewhere, and still belongs to its project.
    fs::create_directories(root / "set");
    const std::string project = u8(root / "set" / "show.vjjjj");
    doc::Document d = with_bin("media/a.mp4");
    REQUIRE(doc::save_file(d, project));
    d.file_path = project;
    d.bins[0].slots[1].path = "media/b.mp4"; // added after the last save
    REQUIRE(app::save_last_session(dir, d, true));
    r = app::load_last_session(dir);
    REQUIRE(r);
    REQUIRE(r->dirty);
    REQUIRE(r->doc.file_path == project);
    REQUIRE(doc::resolve_media_path(r->doc, r->doc.bins[0].slots[1].path) == u8(root / "set" / "media" / "b.mp4"));
    REQUIRE(fs::path(r->doc.bins[0].slots[0].path).is_absolute());

    // Clean: the project file itself is opened (an edit made to it outside VJJJJ wins).
    doc::Document outside = with_bin("media/c.mp4");
    REQUIRE(doc::save_file(outside, project));
    REQUIRE(app::save_last_session(dir, d, false));
    r = app::load_last_session(dir);
    REQUIRE(r);
    REQUIRE_FALSE(r->dirty);
    REQUIRE(r->doc.bins[0].slots[0].path == "media/c.mp4");

    // Clean but the project file is gone: fall back to the copy.
    fs::remove(project);
    r = app::load_last_session(dir);
    REQUIRE(r);
    REQUIRE(r->doc.bins[0].slots[1].path.find("b.mp4") != std::string::npos);

    // A restored dirty session shows as unsaved.
    app::Session s;
    s.start(r->doc, true);
    REQUIRE(s.status()->dirty);
    s.stop();
    fs::remove_all(root, ec);
}
