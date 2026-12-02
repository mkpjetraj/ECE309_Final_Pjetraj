// src/skills/dep_graph.cpp — YOU IMPLEMENT. Spec §6.2.

#include "skills/dep_graph.h"

#include <algorithm>

bool DepGraph::add_node(const std::string& name) {
    if (requires_.find(name) != requires_.end()) return false;   // already a node
    requires_[name];   // creates the node with an empty requirement list
    return true;
}

bool DepGraph::add_edge(const std::string& from, const std::string& to) {
    auto it = requires_.find(from);
    if (it == requires_.end()) return false;   // from has to be a node, to doesnt

    std::vector<std::string>& reqs = it->second;
    for (const std::string& r : reqs) {
        if (r == to) return false;   // same edge already there
    }
    reqs.push_back(to);
    required_by_[to].push_back(from);   // reversed edge for the BFS
    return true;
}

bool DepGraph::has_node(const std::string& name) const {
    return requires_.find(name) != requires_.end();
}

std::size_t DepGraph::node_count() const noexcept {
    return requires_.size();
}

const std::vector<std::string>& DepGraph::requirements(const std::string& name) const {
    // return the stored list; for an unknown name return a reference
    // to an empty vector that outlives the call (e.g. a function-local
    // static const).
    static const std::vector<std::string> kNone;
    auto it = requires_.find(name);
    if (it == requires_.end()) return kNone;
    return it->second;
}

bool DepGraph::order_from(const std::string& root, std::vector<std::string>* out,
                          std::string* error) const {
    // DFS with three colors (white / gray = on the current path /
    // black = finished). Spec §6.2 gives the exact error strings, and
    // Appendix D traces the diamond.
    // Clues:
    //  * Keep a vector<string> path of the gray nodes: push_back when a node
    //    turns gray, pop_back when it turns black. When an edge reaches a
    //    gray node x, the cycle is the part of path from x to the end, then
    //    x again. Check yourself with a>b, a>c, c>a: the answer is
    //    "cycle: a -> c -> a" (b is already finished and must not appear).
    //  * Append a node to *out when it turns BLACK (after its requirements),
    //    never when it turns gray.
    //  * Order of checks for each edge: missing node, then gray (cycle),
    //    then white (visit). Black: skip, that is not a cycle.
    //  * Separators are exactly " -> " (space, dash, greater-than, space).
    if (!has_node(root)) {
        *error = "unknown: " + root;
        return false;
    }
    out->clear();
    std::unordered_map<std::string, int> color;   // missing key = white
    std::vector<std::string> path;
    return dfs(root, color, path, out, error);
}

bool DepGraph::dfs(const std::string& node, std::unordered_map<std::string, int>& color,
                   std::vector<std::string>& path, std::vector<std::string>* out,
                   std::string* error) const {
    color[node] = 1;   // gray, on the path now
    path.push_back(node);

    for (const std::string& next : requirements(node)) {
        if (!has_node(next)) {
            *error = "missing: " + next + " (required by " + node + ")";
            return false;
        }
        int c = color[next];
        if (c == 1) {
            // next is on the path, so the cycle is path from next to the end, then next again
            std::size_t start = 0;
            while (path[start] != next) start++;
            std::string msg = "cycle: ";
            for (std::size_t i = start; i < path.size(); i++) msg += path[i] + " -> ";
            *error = msg + next;
            return false;
        }
        if (c == 0 && !dfs(next, color, path, out, error)) return false;
        // c == 2 (black) is already finished, skip it
    }

    color[node] = 2;   // black, all requirements done
    path.pop_back();
    out->push_back(node);   // post-order: added after everything it needs
    return true;
}

std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    // BFS over the reversed edges.
    // Clues:
    //  * Mark `name` itself as seen before you start, so a cycle can't add
    //    it to the result.
    //  * The order is by (distance, name). Easiest: sort each BFS level
    //    alphabetically before appending it. Sorting the whole result by
    //    name alone loses the nearest-first order.
    //  * std::queue<std::pair<std::string, int>> (node, distance) works, or
    //    process one level (a vector) at a time.
    std::vector<std::string> result;
    std::unordered_map<std::string, bool> seen;
    seen[name] = true;

    std::vector<std::string> level = {name};
    while (!level.empty()) {
        // everything one step further out than this level
        std::vector<std::string> next_level;
        for (const std::string& n : level) {
            auto it = required_by_.find(n);
            if (it == required_by_.end()) continue;
            for (const std::string& d : it->second) {
                if (seen[d]) continue;
                seen[d] = true;
                next_level.push_back(d);
            }
        }
        std::sort(next_level.begin(), next_level.end());   // alphabetical within a distance
        for (const std::string& d : next_level) result.push_back(d);
        level = next_level;
    }
    return result;
}
