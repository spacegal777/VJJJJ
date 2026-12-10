#include "vjjjj/graph/layout.hpp"
#include "vjjjj/graph/planner.hpp"
#include "vjjjj/graph/registry.hpp"
#include "vjjjj/graph/shader_meta.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace vjjjj;
using namespace vjjjj::graph;

TEST_CASE("Shader metadata parses inputs, params and options", "[graph][meta]") {
    const char* src = R"(/*@vjjjj
{ "type": "t.x", "name": "X", "inputs": ["src", "map"], "passes": 2, "feedback": true,
  "params": [ { "key": "amount", "type": "float", "default": 0.5, "min": 0, "max": 2 },
              { "key": "mode", "type": "enum", "options": ["A", "B", "C"] },
              { "key": "tint", "type": "color" } ] }
*/
float4 main(VJ_PSIn i) : SV_Target { return 0; })";
    auto m = parse_shader_meta(src);
    REQUIRE(m.has_value());
    REQUIRE(m->inputs == std::vector<std::string>{"src", "map"});
    REQUIRE(m->passes == 2);
    REQUIRE(m->feedback);
    REQUIRE(m->params.size() == 3);
    REQUIRE(m->params[1].max == 2.0f); // enum max = option count - 1
    REQUIRE(m->params[2].def[3] == 1.0f); // colour default is opaque white
    REQUIRE(m->body_line == 6); // line holding the closing */

    const std::string full = build_shader_source(*m, src, "x.hlsl");
    REQUIRE(full.find("Texture2D map : register(t1);") != std::string::npos);
    REQUIRE(full.find("#define amount (vj_p[0].x)") != std::string::npos);
    REQUIRE(full.find("#define mode ((int)round(vj_p[1].x))") != std::string::npos);
    REQUIRE(full.find("#line 1 \"x.hlsl\"") != std::string::npos);
    REQUIRE(full.find("\"inputs\"") == std::string::npos); // metadata blanked out
}

TEST_CASE("Bad metadata is reported, not accepted", "[graph][meta]") {
    REQUIRE_FALSE(parse_shader_meta("float4 main() : SV_Target { return 0; }").has_value());
    REQUIRE_FALSE(parse_shader_meta("/*@vjjjj { nope */").has_value());
    REQUIRE_FALSE(parse_shader_meta(R"(/*@vjjjj { "params": [ { "key": "1bad" } ] } */)").has_value());
    REQUIRE_FALSE(parse_shader_meta(R"(/*@vjjjj { "params": [ { "key": "a", "type": "matrix" } ] } */)").has_value());
}

TEST_CASE("Parameters pack into slots in declaration order", "[graph][meta]") {
    auto m = parse_shader_meta(R"(/*@vjjjj { "params": [ { "key": "a", "default": 1 }, { "key": "c", "type": "color" } ] } */)");
    REQUIRE(m.has_value());
    doc::ParamMap values{{"c", doc::Value::number(0.1f, 0.2f, 0.3f, 0.4f)}};
    std::array<float, kMaxParams * 4> out{};
    pack_params(*m, values, out);
    REQUIRE(out[0] == 1.0f);   // default
    REQUIRE(out[4] == 0.1f);   // slot 1
    REQUIRE(out[7] == 0.4f);
}

TEST_CASE("Planner orders dependencies and skips unreachable nodes", "[graph][planner]") {
    doc::Document d;
    auto add = [&](const char* type) {
        doc::Node n;
        n.id = doc::ObjectId::generate();
        n.type = type;
        d.nodes.push_back(n);
        return n.id;
    };
    const auto gen = add("gen"), fx = add("fx"), mix = add("mix"), out = add(kOutputType), lonely = add("gen");
    auto link = [&](doc::ObjectId a, doc::ObjectId b, const char* in) { d.links.push_back({doc::ObjectId::generate(), a, b, in}); };
    link(gen, fx, "src");
    link(fx, mix, "a");
    link(gen, mix, "b");
    link(mix, out, "src");
    const std::vector<std::string> none, one{"src"}, two{"a", "b"};
    auto inputs = [&](const doc::Node& n) -> const std::vector<std::string>* {
        if (n.type == "gen") return &none;
        if (n.type == "mix") return &two;
        return &one;
    };
    Plan p = build_plan(d, inputs);
    REQUIRE(p.output == out);
    REQUIRE(p.steps.size() == 4);
    auto pos = [&](doc::ObjectId id) {
        return std::find_if(p.steps.begin(), p.steps.end(), [&](const PlanStep& s) { return s.node == id; }) - p.steps.begin();
    };
    REQUIRE(pos(gen) < pos(fx));
    REQUIRE(pos(fx) < pos(mix));
    REQUIRE(pos(mix) < pos(out));
    REQUIRE(p.steps[static_cast<std::size_t>(pos(mix))].inputs == std::vector<doc::ObjectId>{fx, gen});

    // A previewed node is evaluated even if not connected to the output.
    Plan with_preview = build_plan(d, inputs, {lonely});
    REQUIRE(with_preview.steps.size() == 5);
}

TEST_CASE("Planner reports unknown types and links into missing inputs", "[graph][planner]") {
    doc::Document d;
    doc::Node a{doc::ObjectId::generate(), "mystery"}, o{doc::ObjectId::generate(), kOutputType};
    d.nodes = {a, o};
    d.links.push_back({doc::ObjectId::generate(), a.id, o.id, "src"});
    d.links.push_back({doc::ObjectId::generate(), o.id, a.id, "nope"});
    const std::vector<std::string> one{"src"};
    auto inputs = [&](const doc::Node& n) -> const std::vector<std::string>* { return n.type == kOutputType ? &one : nullptr; };
    Plan p = build_plan(d, inputs);
    REQUIRE(p.issues.size() >= 1);
    REQUIRE(std::any_of(p.issues.begin(), p.issues.end(), [](const PlanIssue& i) { return i.message.find("unknown node type") != std::string::npos; }));
}

TEST_CASE("Built-in shader library loads with valid metadata", "[graph][registry]") {
    NodeRegistry r;
    const auto problems = r.load(VJJJJ_TEST_SHADER_DIR);
    REQUIRE(problems.empty());
    REQUIRE(r.find("vjjjj.fx.feedback") != nullptr);
    REQUIRE(r.find("vjjjj.fx.feedback")->meta.feedback);
    REQUIRE(r.find("vjjjj.fx.blur")->meta.passes == 2);
    REQUIRE(r.find(kVideoType) != nullptr);
    REQUIRE(r.find(kOutputType) != nullptr);
    REQUIRE(r.types().size() >= 18);
}

TEST_CASE("Integrated parameters expose seconds and beat phases", "[graph][meta]") {
    auto m = parse_shader_meta(R"(/*@vjjjj { "params": [ { "key": "spin", "default": 1, "integrate": true }, { "key": "n", "type": "int", "integrate": true } ] } */)");
    REQUIRE(m.has_value());
    REQUIRE(m->params[0].integrate);
    REQUIRE_FALSE(m->params[1].integrate); // only floats integrate
    const std::string pre = build_prelude(*m);
    REQUIRE(pre.find("#define spin_phase (vj_p[0].y)") != std::string::npos);
    REQUIRE(pre.find("#define spin_beat_phase (vj_p[0].z)") != std::string::npos);
    REQUIRE(pre.find("#define n_phase") == std::string::npos);
}

TEST_CASE("FX library metadata: tags, description, identity, flash, random", "[graph][meta][fx]") {
    const auto m = parse_shader_meta(R"(/*@vjjjj
{ "name": "X", "category": "Flash", "flash": true, "scalable": true, "description": "d",
  "tags": ["a", "b"], "identity": { "amount": 0, "on": false },
  "inputs": ["src"],
  "params": [ { "key": "amount", "type": "float" }, { "key": "seed", "type": "float", "random": false },
              { "key": "on", "type": "bool" } ] }
*/
float4 main() : SV_Target { return 0; })");
    REQUIRE(m.has_value());
    REQUIRE(m->category == "Flash");
    REQUIRE(m->flash);
    REQUIRE(m->scalable);
    REQUIRE(m->description == "d");
    REQUIRE(m->tags == std::vector<std::string>{"a", "b"});
    REQUIRE(m->identity.size() == 2);
    REQUIRE(m->params[0].random);
    REQUIRE_FALSE(m->params[1].random);
}

TEST_CASE("Shader includes expand from the lib folder with line directives", "[graph][meta][fx]") {
    const std::filesystem::path lib = std::filesystem::path(VJJJJ_TEST_SHADER_DIR) / "lib";
    const auto ok = expand_includes("float a;\n#include \"vj.hlsli\"\nfloat b;\n", {lib}, "x.hlsl");
    REQUIRE(ok.has_value());
    REQUIRE(ok->find("#line 1 \"lib/vj.hlsli\"") != std::string::npos);
    REQUIRE(ok->find("vj_hash12") != std::string::npos);
    REQUIRE(ok->find("#line 3 \"x.hlsl\"") != std::string::npos);
    const auto missing = expand_includes("#include \"nope.hlsli\"\n", {lib}, "x.hlsl");
    REQUIRE_FALSE(missing.has_value());
    REQUIRE(missing.error().find("nope.hlsli") != std::string::npos);
}

// --- Clean up graph (auto layout) ---------------------------------------------------------
namespace {
const LayoutPos& pos_of(const std::vector<LayoutPos>& v, std::uint64_t id) {
    return *std::find_if(v.begin(), v.end(), [&](const LayoutPos& p) { return p.id == id; });
}
} // namespace

TEST_CASE("Auto layout puts every node right of its inputs and aligns a chain", "[graph][layout]") {
    // 1 -> 2 -> 4, 3 -> 4 (input 1), scattered start positions; 5 is not linked.
    std::vector<LayoutNode> nodes = {{1, 500, 300}, {2, -200, 40}, {3, 900, -100}, {4, 0, 0}, {5, 60, 700}};
    std::vector<LayoutLink> links = {{1, 2, 0}, {2, 4, 0}, {3, 4, 1}};
    LayoutOptions opt;
    const auto out = auto_layout(nodes, links, opt);
    REQUIRE(out.size() == 5);
    const auto &p1 = pos_of(out, 1), &p2 = pos_of(out, 2), &p3 = pos_of(out, 3), &p4 = pos_of(out, 4), &p5 = pos_of(out, 5);
    CHECK(p1.x < p2.x);
    CHECK(p2.x < p4.x);
    CHECK(p3.x < p4.x);
    CHECK(p3.x == p2.x); // pulled right, next to the node it feeds
    CHECK(p1.y == p2.y); // a straight chain: outputs level with input 0
    CHECK(p2.y == p4.y);
    CHECK(p3.y > p2.y);  // feeds input 1, so it sits below the node feeding input 0
    // no overlaps within a column
    CHECK(p3.y >= p2.y + 60 + opt.row_gap);
    // the unlinked node goes below the connected part
    CHECK(p5.y > p3.y);
    // the old top-left corner is kept
    float minx = 1e9f, miny = 1e9f;
    for (const auto& p : out) minx = std::min(minx, p.x), miny = std::min(miny, p.y);
    CHECK(minx == -200.0f);
    CHECK(miny == -100.0f);
}

TEST_CASE("Auto layout survives cycles, unknown ids and is stable", "[graph][layout]") {
    std::vector<LayoutNode> nodes = {{1, 0, 0}, {2, 200, 0}, {3, 400, 0}};
    std::vector<LayoutLink> links = {{1, 2, 0}, {2, 3, 0}, {3, 1, 0}, {9, 1, 0}, {2, 2, 0}};
    const auto a = auto_layout(nodes, links);
    REQUIRE(a.size() == 3);
    CHECK(pos_of(a, 1).x < pos_of(a, 2).x);
    CHECK(pos_of(a, 2).x < pos_of(a, 3).x);
    // running it again on its own result changes nothing
    std::vector<LayoutNode> again = nodes;
    for (auto& nd : again) nd.x = pos_of(a, nd.id).x, nd.y = pos_of(a, nd.id).y;
    const auto b = auto_layout(again, links);
    for (const auto& p : a) {
        CHECK(pos_of(b, p.id).x == p.x);
        CHECK(pos_of(b, p.id).y == p.y);
    }
    CHECK(auto_layout({}, {}).empty());
}

TEST_CASE("Auto layout orders a column to avoid crossings", "[graph][layout]") {
    // Two chains into a mixer: A -> mix.in0, B -> mix.in1, but A starts below B.
    std::vector<LayoutNode> nodes = {{10, 0, 400}, {11, 0, 0}, {12, 300, 100}};
    std::vector<LayoutLink> links = {{10, 12, 0}, {11, 12, 1}};
    const auto out = auto_layout(nodes, links);
    CHECK(pos_of(out, 10).y < pos_of(out, 11).y);
}
