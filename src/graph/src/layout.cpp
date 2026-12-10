#include "vjjjj/graph/layout.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <unordered_map>

namespace vjjjj::graph {

namespace {

struct Edge {
    int from, to, pin;
};

// Order-preserving placement on a line: each item wants to start at desired[i] (weight w[i]) and
// items may not overlap (item i occupies [y, y + size[i]), then gap). Pool-adjacent-violators
// gives the least-squares solution.
std::vector<float> pack(const std::vector<float>& desired, const std::vector<float>& weight, const std::vector<float>& size, float gap) {
    const std::size_t n = desired.size();
    // offset of item i inside its block (sum of the sizes and gaps before it in the block)
    struct Block {
        std::size_t first, last;
        float wsum, wpos; // sum of weights, sum of weight * (desired - offset)
        float length;     // total length of the block including inner gaps
        float pos() const { return wsum > 0 ? wpos / wsum : 0.0f; }
    };
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < n; ++i) {
        blocks.push_back({i, i, weight[i], weight[i] * desired[i], size[i]});
        while (blocks.size() >= 2) {
            Block& b = blocks.back();
            Block& a = blocks[blocks.size() - 2];
            if (a.pos() + a.length + gap <= b.pos()) break;
            // merge: b's items start after a's items
            const float shift = a.length + gap;
            a.wpos += b.wpos - b.wsum * shift;
            a.wsum += b.wsum;
            a.length += gap + b.length;
            a.last = b.last;
            blocks.pop_back();
        }
    }
    std::vector<float> out(n);
    for (const Block& b : blocks) {
        float y = b.pos();
        for (std::size_t i = b.first; i <= b.last; ++i) {
            out[i] = y;
            y += size[i] + gap;
        }
    }
    return out;
}

float snap(float v, float grid) { return grid > 0 ? std::round(v / grid) * grid : v; }

} // namespace

std::vector<LayoutPos> auto_layout(const std::vector<LayoutNode>& nodes, const std::vector<LayoutLink>& links, const LayoutOptions& opt) {
    const int n = static_cast<int>(nodes.size());
    std::vector<LayoutPos> out;
    if (n == 0) return out;
    std::unordered_map<std::uint64_t, int> index;
    for (int i = 0; i < n; ++i) index.emplace(nodes[static_cast<std::size_t>(i)].id, i);

    // --- links between known nodes; drop self-links and back edges of cycles ---
    std::vector<Edge> all;
    for (const LayoutLink& l : links) {
        auto a = index.find(l.from), b = index.find(l.to);
        if (a == index.end() || b == index.end() || a->second == b->second) continue;
        all.push_back({a->second, b->second, std::max(0, l.to_input)});
    }
    std::vector<std::vector<int>> out_edges(static_cast<std::size_t>(n));
    for (int e = 0; e < static_cast<int>(all.size()); ++e) out_edges[static_cast<std::size_t>(all[static_cast<std::size_t>(e)].from)].push_back(e);
    std::vector<char> ignored(all.size(), 0);
    {
        // iterative DFS, left-most nodes first, so cycles break at the edge pointing back left
        std::vector<int> order(static_cast<std::size_t>(n));
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return nodes[static_cast<std::size_t>(a)].x < nodes[static_cast<std::size_t>(b)].x; });
        std::vector<char> state(static_cast<std::size_t>(n), 0); // 0 new, 1 on stack, 2 done
        std::vector<std::pair<int, std::size_t>> stack;
        for (int root : order) {
            if (state[static_cast<std::size_t>(root)]) continue;
            stack.push_back({root, 0});
            state[static_cast<std::size_t>(root)] = 1;
            while (!stack.empty()) {
                auto& [v, k] = stack.back();
                const auto& es = out_edges[static_cast<std::size_t>(v)];
                if (k == es.size()) {
                    state[static_cast<std::size_t>(v)] = 2;
                    stack.pop_back();
                    continue;
                }
                const int e = es[k++];
                const int w = all[static_cast<std::size_t>(e)].to;
                if (state[static_cast<std::size_t>(w)] == 1) ignored[static_cast<std::size_t>(e)] = 1;
                else if (state[static_cast<std::size_t>(w)] == 0) {
                    state[static_cast<std::size_t>(w)] = 1;
                    stack.push_back({w, 0});
                }
            }
        }
    }
    std::vector<Edge> edges;
    for (std::size_t e = 0; e < all.size(); ++e)
        if (!ignored[e]) edges.push_back(all[e]);
    std::vector<std::vector<int>> succ(static_cast<std::size_t>(n)), pred(static_cast<std::size_t>(n));
    for (int e = 0; e < static_cast<int>(edges.size()); ++e) {
        succ[static_cast<std::size_t>(edges[static_cast<std::size_t>(e)].from)].push_back(e);
        pred[static_cast<std::size_t>(edges[static_cast<std::size_t>(e)].to)].push_back(e);
    }

    // --- connected components (union-find) ---
    std::vector<int> parent(static_cast<std::size_t>(n));
    std::iota(parent.begin(), parent.end(), 0);
    auto find = [&](int v) {
        while (parent[static_cast<std::size_t>(v)] != v) v = parent[static_cast<std::size_t>(v)] = parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(v)])];
        return v;
    };
    for (const Edge& e : all) parent[static_cast<std::size_t>(find(e.from))] = find(e.to);
    std::unordered_map<int, std::vector<int>> comp_map;
    std::vector<int> loose;
    for (int i = 0; i < n; ++i) {
        bool linked = false;
        for (const Edge& e : all) linked |= e.from == i || e.to == i;
        if (linked) comp_map[find(i)].push_back(i);
        else loose.push_back(i);
    }
    std::vector<std::vector<int>> comps;
    for (auto& [root, members] : comp_map) comps.push_back(std::move(members));
    auto top_of = [&](const std::vector<int>& c) {
        float t = std::numeric_limits<float>::max();
        for (int v : c) t = std::min(t, nodes[static_cast<std::size_t>(v)].y);
        return t;
    };
    std::sort(comps.begin(), comps.end(), [&](const auto& a, const auto& b) { return top_of(a) < top_of(b); });

    std::vector<float> px(static_cast<std::size_t>(n), 0.0f), py(static_cast<std::size_t>(n), 0.0f);
    std::vector<int> rank(static_cast<std::size_t>(n), 0);
    float cursor_y = 0.0f, max_width = 0.0f;

    for (const std::vector<int>& comp : comps) {
        // topological order (Kahn), ties by current position for stable results
        std::vector<int> indeg(static_cast<std::size_t>(n), 0);
        for (int v : comp) indeg[static_cast<std::size_t>(v)] = static_cast<int>(pred[static_cast<std::size_t>(v)].size());
        std::vector<int> ready, topo;
        for (int v : comp)
            if (indeg[static_cast<std::size_t>(v)] == 0) ready.push_back(v);
        while (!ready.empty()) {
            const int v = ready.back();
            ready.pop_back();
            topo.push_back(v);
            for (int e : succ[static_cast<std::size_t>(v)]) {
                const int w = edges[static_cast<std::size_t>(e)].to;
                if (--indeg[static_cast<std::size_t>(w)] == 0) ready.push_back(w);
            }
        }
        // longest path from the sources, then pull every node right next to its nearest consumer
        for (int v : topo) {
            int r = 0;
            for (int e : pred[static_cast<std::size_t>(v)]) r = std::max(r, rank[static_cast<std::size_t>(edges[static_cast<std::size_t>(e)].from)] + 1);
            rank[static_cast<std::size_t>(v)] = r;
        }
        for (auto it = topo.rbegin(); it != topo.rend(); ++it) {
            const int v = *it;
            if (succ[static_cast<std::size_t>(v)].empty()) continue;
            int r = std::numeric_limits<int>::max();
            for (int e : succ[static_cast<std::size_t>(v)]) r = std::min(r, rank[static_cast<std::size_t>(edges[static_cast<std::size_t>(e)].to)] - 1);
            rank[static_cast<std::size_t>(v)] = r;
        }
        int columns = 0;
        for (int v : comp) columns = std::max(columns, rank[static_cast<std::size_t>(v)] + 1);
        std::vector<std::vector<int>> col(static_cast<std::size_t>(columns));
        for (int v : comp) col[static_cast<std::size_t>(rank[static_cast<std::size_t>(v)])].push_back(v);
        for (auto& c : col)
            std::stable_sort(c.begin(), c.end(), [&](int a, int b) { return nodes[static_cast<std::size_t>(a)].y < nodes[static_cast<std::size_t>(b)].y; });

        // crossing reduction: barycentre sweeps, starting from the output side
        std::vector<float> order(static_cast<std::size_t>(n), 0.0f);
        auto renumber = [&](const std::vector<int>& c) {
            for (std::size_t i = 0; i < c.size(); ++i) order[static_cast<std::size_t>(c[i])] = static_cast<float>(i);
        };
        for (const auto& c : col) renumber(c);
        for (int pass = 0; pass < 8; ++pass) {
            const bool backward = pass % 2 == 0;
            for (int k = 0; k < columns; ++k) {
                const int ci = backward ? columns - 1 - k : k;
                auto& c = col[static_cast<std::size_t>(ci)];
                std::vector<std::pair<float, int>> keyed;
                for (int v : c) {
                    float sum = 0.0f;
                    int cnt = 0;
                    if (backward) {
                        for (int e : succ[static_cast<std::size_t>(v)]) {
                            const Edge& ed = edges[static_cast<std::size_t>(e)];
                            sum += order[static_cast<std::size_t>(ed.to)] + 0.01f * static_cast<float>(ed.pin);
                            ++cnt;
                        }
                    } else {
                        for (int e : pred[static_cast<std::size_t>(v)]) {
                            sum += order[static_cast<std::size_t>(edges[static_cast<std::size_t>(e)].from)];
                            ++cnt;
                        }
                    }
                    keyed.push_back({cnt ? sum / static_cast<float>(cnt) : order[static_cast<std::size_t>(v)], v});
                }
                std::stable_sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (std::size_t i = 0; i < c.size(); ++i) c[i] = keyed[i].second;
                renumber(c);
            }
        }

        // x: columns left to right, each as wide as its widest node
        float x = 0.0f;
        for (const auto& c : col) {
            float w = 0.0f;
            for (int v : c) {
                px[static_cast<std::size_t>(v)] = x;
                w = std::max(w, nodes[static_cast<std::size_t>(v)].w);
            }
            x += w + opt.column_gap;
        }
        max_width = std::max(max_width, x - opt.column_gap);

        // y: the last column is stacked; every other column is centred on the inputs it feeds
        // (output pin level with the input pin: input i sits i pin rows below the node's top)
        std::vector<char> placed(static_cast<std::size_t>(n), 0);
        for (int ci = columns - 1; ci >= 0; --ci) {
            const auto& c = col[static_cast<std::size_t>(ci)];
            std::vector<float> desired, weight, size;
            float prev = 0.0f;
            for (int v : c) {
                // A node feeding input 0 continues its consumer's main line, so it pulls much
                // harder than side inputs (Resolve keeps the main chain straight).
                float sum = 0.0f, wsum = 0.0f;
                for (int e : succ[static_cast<std::size_t>(v)]) {
                    const Edge& ed = edges[static_cast<std::size_t>(e)];
                    if (!placed[static_cast<std::size_t>(ed.to)]) continue;
                    const float w = ed.pin == 0 ? 1000.0f : 1.0f;
                    sum += w * (py[static_cast<std::size_t>(ed.to)] + opt.pin_pitch * static_cast<float>(ed.pin));
                    wsum += w;
                }
                const float h = nodes[static_cast<std::size_t>(v)].h;
                const float want = wsum > 0 ? sum / wsum : prev;
                desired.push_back(want);
                weight.push_back(wsum > 0 ? wsum : 0.001f);
                size.push_back(h);
                prev = want + h + opt.row_gap;
            }
            const std::vector<float> ys = pack(desired, weight, size, opt.row_gap);
            for (std::size_t i = 0; i < c.size(); ++i) {
                py[static_cast<std::size_t>(c[i])] = ys[i];
                placed[static_cast<std::size_t>(c[i])] = 1;
            }
        }
        // a dead end left of the last column is placed by its inputs instead (second pass)
        for (int ci = 0; ci < columns - 1; ++ci) {
            const auto& c = col[static_cast<std::size_t>(ci)];
            bool any = false;
            std::vector<float> desired, weight, size;
            for (int v : c) {
                float sum = 0.0f;
                int cnt = 0;
                if (succ[static_cast<std::size_t>(v)].empty())
                    for (int e : pred[static_cast<std::size_t>(v)]) {
                        sum += py[static_cast<std::size_t>(edges[static_cast<std::size_t>(e)].from)];
                        ++cnt;
                    }
                any |= cnt > 0;
                desired.push_back(cnt ? sum / static_cast<float>(cnt) : py[static_cast<std::size_t>(v)]);
                weight.push_back(1.0f);
                size.push_back(nodes[static_cast<std::size_t>(v)].h);
            }
            if (!any) continue;
            const std::vector<float> ys = pack(desired, weight, size, opt.row_gap);
            for (std::size_t i = 0; i < c.size(); ++i) py[static_cast<std::size_t>(c[i])] = ys[i];
        }

        // move the component to (0, cursor_y)
        float top = std::numeric_limits<float>::max(), bottom = std::numeric_limits<float>::lowest();
        for (int v : comp) {
            top = std::min(top, py[static_cast<std::size_t>(v)]);
            bottom = std::max(bottom, py[static_cast<std::size_t>(v)] + nodes[static_cast<std::size_t>(v)].h);
        }
        for (int v : comp) py[static_cast<std::size_t>(v)] += cursor_y - top;
        cursor_y += bottom - top + opt.component_gap;
    }

    // nodes without links: rows at the bottom, in their old left-to-right order
    std::stable_sort(loose.begin(), loose.end(), [&](int a, int b) { return nodes[static_cast<std::size_t>(a)].x < nodes[static_cast<std::size_t>(b)].x; });
    {
        const float row_width = std::max(max_width, 800.0f);
        float x = 0.0f, row_h = 0.0f;
        for (int v : loose) {
            const LayoutNode& nd = nodes[static_cast<std::size_t>(v)];
            if (x > 0.0f && x + nd.w > row_width) {
                x = 0.0f;
                cursor_y += row_h + opt.row_gap;
                row_h = 0.0f;
            }
            px[static_cast<std::size_t>(v)] = x;
            py[static_cast<std::size_t>(v)] = cursor_y;
            x += nd.w + opt.column_gap;
            row_h = std::max(row_h, nd.h);
        }
    }

    // keep the old top-left corner, snap to the grid
    float ox = std::numeric_limits<float>::max(), oy = std::numeric_limits<float>::max();
    for (const LayoutNode& nd : nodes) {
        ox = std::min(ox, nd.x);
        oy = std::min(oy, nd.y);
    }
    ox = snap(ox, opt.grid);
    oy = snap(oy, opt.grid);
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        out.push_back({nodes[static_cast<std::size_t>(i)].id, ox + snap(px[static_cast<std::size_t>(i)], opt.grid), oy + std::round(py[static_cast<std::size_t>(i)])});
    return out;
}

} // namespace vjjjj::graph
