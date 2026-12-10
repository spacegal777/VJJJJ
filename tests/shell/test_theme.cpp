#include "theme_pack.hpp"

#include <catch2/catch_test_macros.hpp>

#include <fstream>

using namespace vjjjj::shell::theme;

namespace {
std::filesystem::path scratch(const char* name) {
    auto p = std::filesystem::temp_directory_path() / "vjjjj_theme_tests" / name;
    std::error_code ec;
    std::filesystem::remove_all(p, ec);
    std::filesystem::create_directories(p);
    return p;
}
} // namespace

TEST_CASE("The Default theme round-trips through JSON", "[theme]") {
    const std::string a = to_json(default_theme());
    auto t = from_json(a);
    REQUIRE(t);
    CHECK(to_json(*t) == a);
}

TEST_CASE("Missing theme keys take Default values", "[theme]") {
    auto t = from_json(R"({"colors":{"playing":"#ff0000"},"imgui":{"Text":"#00ff0080"}})");
    REQUIRE(t);
    const Theme d = default_theme();
    CHECK(t->pal.playing == IM_COL32(255, 0, 0, 255));
    CHECK(t->pal.pending == d.pal.pending);
    CHECK(t->pal.error_text.x == d.pal.error_text.x);
    CHECK(t->style.Colors[ImGuiCol_Text].y == 1.0f);
    CHECK(t->style.Colors[ImGuiCol_Text].w == 128.0f / 255.0f);
    CHECK(t->style.WindowRounding == d.style.WindowRounding);
    CHECK(t->font_size == d.font_size);
}

TEST_CASE("Unknown theme keys survive a save", "[theme]") {
    auto t = from_json(R"({"mine":{"x":1},"colors":{"zzz":"#000000"},"fonts":{"ui":{"note":"hi"}}})");
    REQUIRE(t);
    auto j = nlohmann::json::parse(to_json(*t));
    CHECK(j["mine"]["x"] == 1);
    CHECK(j["colors"]["zzz"] == "#000000");
    CHECK(j["fonts"]["ui"]["note"] == "hi");
    CHECK(j["colors"]["playing"].is_string());
}

TEST_CASE("Bad theme files are refused with the key named", "[theme]") {
    auto bad_color = from_json(R"({"colors":{"playing":"red"}})");
    REQUIRE_FALSE(bad_color);
    CHECK(bad_color.error().find("colors.playing") != std::string::npos);
    auto bad_size = from_json(R"({"style":{"FramePadding":3}})");
    REQUIRE_FALSE(bad_size);
    CHECK(bad_size.error().find("style.FramePadding") != std::string::npos);
    CHECK_FALSE(from_json("{not json"));
    CHECK_FALSE(from_json("[1,2]"));
}

TEST_CASE("Colours are #RRGGBB or #RRGGBBAA", "[theme]") {
    CHECK(parse_color("#ffffff"));
    CHECK(parse_color("#FFFFFF80"));
    CHECK_FALSE(parse_color("#abc"));
    CHECK_FALSE(parse_color("ffffff"));
    CHECK_FALSE(parse_color("#gg0000"));
    CHECK(format_color(*parse_color("#12ab34cd")) == "#12ab34cd");
}

TEST_CASE("Scale is applied to the unscaled style and never compounds", "[theme]") {
    Theme t = default_theme();
    t.scale = 2.0f;
    const ImGuiStyle a = scaled_style(t);
    const ImGuiStyle b = scaled_style(t);
    CHECK(a.FramePadding.x == b.FramePadding.x);
    CHECK(a.FramePadding.x == t.style.FramePadding.x * 2.0f);
}

TEST_CASE("Only real font files are accepted", "[theme]") {
    const auto dir = scratch("fonts");
    {
        std::ofstream(dir / "fake.ttf") << "this is not a font";
    }
    CHECK(font_file_kind(dir / "fake.ttf") == FontKind::None);
    CHECK(font_file_kind(dir / "missing.ttf") == FontKind::None);
    const std::filesystem::path arial = "C:/Windows/Fonts/arial.ttf";
    if (std::filesystem::exists(arial)) CHECK(font_file_kind(arial) == FontKind::Ttf);
    // lookup: pack folder first, then the Windows fonts folder
    CHECK(resolve_font("fake.ttf", dir, "C:/Windows/Fonts") == dir / "fake.ttf");
    CHECK(resolve_font("nope.ttf", dir, {}).empty());
    CHECK(resolve_font("", dir, {}).empty());
}

TEST_CASE("Pack names are safe folder names and never collide", "[theme]") {
    CHECK(sanitize_pack_name("a/b:c", {}) == "abc");
    CHECK(sanitize_pack_name("", {}) == "Theme");
    CHECK(sanitize_pack_name("  x.  ", {}) == "x");
    CHECK(sanitize_pack_name("default", {}) == "default 2");
    const std::vector<PackInfo> have{{"abc", {}, false}, {"abc 2", {}, false}};
    CHECK(sanitize_pack_name("ABC", have) == "ABC 3");
    CHECK(sanitize_pack_name("夜", {}) == "夜");
}

TEST_CASE("Packs are listed with Default first", "[theme]") {
    const auto root = scratch("packs");
    std::filesystem::create_directories(root / "Zeta");
    std::filesystem::create_directories(root / "alpha");
    std::filesystem::create_directories(root / "empty");
    std::ofstream(root / "Zeta" / "theme.json") << "{}";
    std::ofstream(root / "alpha" / "theme.json") << "{}";
    const auto packs = list_packs(root);
    REQUIRE(packs.size() == 3);
    CHECK(packs[0].builtin);
    CHECK(packs[1].name == "alpha");
    CHECK(packs[2].name == "Zeta");
    CHECK(list_packs({}).size() == 1);
}
