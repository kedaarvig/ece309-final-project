// src/skills/dep_graph.cpp — YOU IMPLEMENT. Spec §6.2.

#include "skills/dep_graph.h"

#include <algorithm>
#include <cstddef>
#include <unordered_set>

bool DepGraph::add_node(const std::string& name) {
    return requires_.emplace(name, std::vector<std::string>{}).second;
}

bool DepGraph::add_edge(const std::string& from, const std::string& to) {
    auto it = requires_.find(from);
    if (it == requires_.end()) return false;
    std::vector<std::string>& reqs = it->second;
    if (std::find(reqs.begin(), reqs.end(), to) != reqs.end()) return false;
    reqs.push_back(to);
    required_by_[to].push_back(from);
    return true;
}

bool DepGraph::has_node(const std::string& name) const {
    return requires_.find(name) != requires_.end();
}

std::size_t DepGraph::node_count() const noexcept { return requires_.size(); }

const std::vector<std::string>& DepGraph::requirements(const std::string& name) const {
    static const std::vector<std::string> kNone;
    auto it = requires_.find(name);
    return it == requires_.end() ? kNone : it->second;
}

namespace {

enum class Color { White, Gray, Black };

// a node on the DFS path and which requirement to look at next
struct Frame {
    const std::string*              node;
    const std::vector<std::string>* reqs;
    std::size_t                     next;
};

}  // namespace

bool DepGraph::order_from(const std::string& root, std::vector<std::string>* out,
                          std::string* error) const {
    auto root_it = requires_.find(root);
    if (root_it == requires_.end()) {
        *error = "unknown: " + root;
        return false;
    }
    out->clear();

    // not in the map = white
    std::unordered_map<std::string, Color> color;

    // done with a loop so long chains can't blow the call stack;
    // the stack itself is the current path
    std::vector<Frame> stack;
    color[root] = Color::Gray;
    stack.push_back({&root_it->first, &root_it->second, 0});

    while (!stack.empty()) {
        Frame& top = stack.back();
        if (top.next == top.reqs->size()) {
            // all requirements done, so it goes in the output now (post-order)
            color[*top.node] = Color::Black;
            out->push_back(*top.node);
            stack.pop_back();
            continue;
        }

        const std::string& x = (*top.reqs)[top.next++];
        auto x_it = requires_.find(x);

        if (x_it == requires_.end()) {
            *error = "missing: " + x + " (required by " + *top.node + ")";
            return false;
        }

        auto c = color.find(x);
        const Color xc = (c == color.end()) ? Color::White : c->second;

        // gray means it's on the path, so we looped back
        if (xc == Color::Gray) {
            std::size_t start = 0;
            while (*stack[start].node != x) ++start;
            std::string msg = "cycle: ";
            for (std::size_t i = start; i < stack.size(); ++i) msg += *stack[i].node + " -> ";
            msg += x;
            *error = msg;
            return false;
        }

        // black is fine (diamonds hit the same node twice), just skip it
        if (xc == Color::White) {
            color[x] = Color::Gray;
            stack.push_back({&x_it->first, &x_it->second, 0});
        }
    }
    return true;
}

std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    std::vector<std::string> result;
    std::unordered_set<std::string> seen{name};

    // BFS one level at a time; sorting each level gives (distance, name) order
    std::vector<std::string> level{name};
    while (!level.empty()) {
        std::vector<std::string> next;
        for (const std::string& node : level) {
            auto it = required_by_.find(node);
            if (it == required_by_.end()) continue;
            for (const std::string& dep : it->second) {
                if (seen.insert(dep).second) next.push_back(dep);
            }
        }
        std::sort(next.begin(), next.end());
        result.insert(result.end(), next.begin(), next.end());
        level.swap(next);
    }
    return result;
}
