// The control thread end to end: commands from another thread, publish, save, load.
#include "vjjjj/app/session.hpp"
#include "vjjjj/doc/serialize.hpp"

#include <catch2/catch_test_macros.hpp>


#include <chrono>
#include <filesystem>
#include <thread>

using namespace vjjjj;
namespace fs = std::filesystem;

namespace {
template <typename Pred>
bool eventually(Pred p) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < end) {
        if (p()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}
} // namespace

TEST_CASE("Session applies commands, saves and reopens a project", "[app][session]") {
    const fs::path dir = fs::temp_directory_path() / ("vjjjj_session_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    const std::string path = (dir / "set.vjjjj").string();

    app::Session s;
    s.start(doc::make_default_document());
    const auto nodes0 = s.latest()->nodes.size();
    const doc::ObjectId id = doc::ObjectId::generate();
    REQUIRE(s.submit(doc::add_node(id, "vjjjj.gen.plasma", 1, 2)));
    REQUIRE(eventually([&] { return s.latest()->find_node(id) != nullptr; }));
    REQUIRE(eventually([&] { return s.status()->dirty; }));

    REQUIRE(s.submit(doc::save(path)));
    REQUIRE(eventually([&] { return !s.status()->dirty && s.latest()->file_path == path; }));
    REQUIRE(fs::exists(path));

    REQUIRE(s.submit(doc::undo()));
    REQUIRE(eventually([&] { return s.latest()->nodes.size() == nodes0; }));

    REQUIRE(s.submit(doc::load(path)));
    REQUIRE(eventually([&] { return s.latest()->find_node(id) != nullptr && s.latest()->nodes.size() == nodes0 + 1; }));
    REQUIRE_FALSE(s.status()->can_undo); // opening starts a fresh history

    REQUIRE(s.submit(doc::load((dir / "missing.vjjjj").string())));
    REQUIRE(eventually([&] { return s.status()->message.find("Open failed") != std::string::npos; }));
    REQUIRE(s.latest()->find_node(id) != nullptr); // failed open leaves the project alone

    // Snapshots handed back by the renderer are released on the control thread.
    s.retire(s.latest());
    s.stop();
    std::error_code ec;
    fs::remove_all(dir, ec);
}
