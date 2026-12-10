#include "vjjjj/doc/collect.hpp"
#include "vjjjj/doc/commands.hpp"
#include "vjjjj/doc/history.hpp"
#include "vjjjj/doc/serialize.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

using namespace vjjjj::doc;
namespace fs = std::filesystem;

namespace {
std::string u8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}
void write_file(const fs::path& p, std::size_t bytes) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    f << std::string(bytes, 'x');
}
} // namespace

TEST_CASE("Collect Media plans copies next to the project and relinks every reference", "[doc][collect]") {
    const fs::path root = fs::temp_directory_path() / ("vjjjj_collect_" + std::to_string(ObjectId::generate().value));
    const fs::path project = root / u8"セット" / "show.vjjjj";
    write_file(root / "src_a" / "loop.mp4", 10);
    write_file(root / "src_b" / "loop.mp4", 20); // same name, different file
    write_file(root / "src_a" / "still.png", 5);
    write_file(project.parent_path() / "inside.mp4", 7);
    fs::create_directories(project.parent_path());

    Document doc;
    doc.file_path = u8(project);
    Node deck;
    deck.id = ObjectId::generate();
    deck.type = "vjjjj.media.deck";
    deck.params["clip.0"] = Value::string(u8(root / "src_a" / "loop.mp4"));
    deck.params["clip.1"] = Value::string("inside.mp4"); // relative to the project
    deck.params["clip.2"] = Value::string(u8(root / "gone.mp4"));
    doc.nodes.push_back(deck);
    Node image;
    image.id = ObjectId::generate();
    image.type = "vjjjj.media.image";
    image.params["path"] = Value::string(u8(root / "src_a" / "still.png"));
    doc.nodes.push_back(image);
    Node shader;
    shader.id = ObjectId::generate();
    shader.type = "vjjjj.custom.shader";
    shader.params["path"] = Value::string(u8(root / "src_a" / "mine.hlsl"));
    doc.nodes.push_back(shader);
    MediaBin bin;
    bin.id = ObjectId::generate();
    bin.slots.resize(2);
    bin.slots[0].path = u8(root / "src_b" / "loop.mp4");
    bin.slots[1].path = u8(root / "src_a" / "LOOP.mp4"); // same file as clip.0 (Windows ignores case)
    doc.bins.push_back(bin);

    const std::vector<std::string> media = referenced_media(doc);
    REQUIRE(media.size() == 5); // loop a, inside, gone, still, loop b; no shader, no case duplicate

    CollectPlan plan = plan_collect(media, doc.file_path);
    REQUIRE(plan.folder == u8(project.parent_path() / "show_media"));
    REQUIRE(plan.already_inside == 1);
    REQUIRE(plan.missing == std::vector<std::string>{u8(root / "gone.mp4")});
    REQUIRE(plan.copies.size() == 3);
    REQUIRE(plan.copies[0].dest == u8(project.parent_path() / "show_media" / "loop.mp4"));
    REQUIRE(plan.copies[1].dest == u8(project.parent_path() / "show_media" / "still.png"));
    REQUIRE(plan.copies[2].dest == u8(project.parent_path() / "show_media" / "loop (2).mp4"));
    REQUIRE(plan.bytes_to_copy == 35);

    fs::create_directories(project.parent_path() / "show_media");
    // Pretend the copy ran, then relink: one undo step, stored relative to the project.
    for (const MediaCopy& c : plan.copies) fs::copy_file(fs::path(std::u8string(c.source.begin(), c.source.end())),
                                                          fs::path(std::u8string(c.dest.begin(), c.dest.end())));
    History h;
    DocPtr d = std::make_shared<const Document>(doc);
    CommandPtr cmd = relink_media(plan.copies);
    DocPtr next = h.apply(d, *cmd);
    REQUIRE(next);
    REQUIRE(next->nodes[0].params.at("clip.0").s == "show_media/loop.mp4");
    REQUIRE(next->nodes[0].params.at("clip.1").s == "inside.mp4");
    REQUIRE(next->nodes[0].params.at("clip.2").s == u8(root / "gone.mp4"));
    REQUIRE(next->nodes[1].params.at("path").s == "show_media/still.png");
    REQUIRE(next->nodes[2].params.at("path").s == u8(root / "src_a" / "mine.hlsl"));
    REQUIRE(next->bins[0].slots[0].path == "show_media/loop (2).mp4");
    REQUIRE(next->bins[0].slots[1].path == "show_media/loop.mp4");
    REQUIRE(h.undo(next)->nodes[0].params.at("clip.0").s == u8(root / "src_a" / "loop.mp4"));

    // A second collect finds everything inside the project already.
    const CollectPlan again = plan_collect(referenced_media(*next), next->file_path);
    REQUIRE(again.copies.empty());
    REQUIRE(again.already_inside == 4);

    // An earlier copy with the same name and size is reused instead of copied again.
    const CollectPlan reuse = plan_collect({u8(root / "src_a" / "loop.mp4")}, doc.file_path);
    REQUIRE(reuse.copies.size() == 1);
    REQUIRE(reuse.copies[0].reuse);
    REQUIRE(reuse.copies[0].dest == u8(project.parent_path() / "show_media" / "loop.mp4"));
    REQUIRE(reuse.bytes_to_copy == 0);

    // Nothing to relink: rejected, no undo step.
    REQUIRE_FALSE(h.apply(next, *relink_media({})));

    std::error_code ec;
    fs::remove_all(root, ec);
}
