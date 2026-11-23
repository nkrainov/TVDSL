#include "regalloc/regalloc.hpp"

#include <algorithm>
#include <sstream>

namespace funny::regalloc {

namespace {

void add_edge(Interference& g, const std::string& a, const std::string& b) {
    if (a == b) return;
    g.edges[a].insert(b);
    g.edges[b].insert(a);
}

}

bool Interference::connected(const std::string& a, const std::string& b) const {
    const auto it = edges.find(a);
    return it != edges.end() && it->second.count(b) > 0;
}

std::size_t Interference::degree(const std::string& node) const {
    const auto it = edges.find(node);
    return it == edges.end() ? 0 : it->second.size();
}

Interference build_interference(const ir::Function& fn, const ir::Cfg& cfg,
                                const ir::Liveness& live) {
    Interference g;

    std::set<std::string> names;
    for (const auto& group : {&fn.params, &fn.results, &fn.locals})
        for (const auto& v : *group) names.insert(v.name);
    for (const ir::Instr& instr : fn.instrs) {
        for (const std::string& d : ir::defs_of(instr)) names.insert(d);
        for (const std::string& u : ir::uses_of(instr)) names.insert(u);
    }
    g.nodes.assign(names.begin(), names.end());

    for (const ir::Cfg::Block& b : cfg.blocks) {

        std::set<std::string> live_now = live.out[static_cast<std::size_t>(b.id)];
        for (int i = b.end - 1; i >= b.begin; --i) {
            const ir::Instr& instr = fn.instrs[static_cast<std::size_t>(i)];
            const std::vector<std::string> defs = ir::defs_of(instr);

            const ir::Copy* copy = std::get_if<ir::Copy>(&instr);
            for (const std::string& d : defs) {
                for (const std::string& v : live_now) {
                    if (copy && v == copy->src) continue;
                    add_edge(g, d, v);
                }
            }

            for (std::size_t a = 0; a < defs.size(); ++a)
                for (std::size_t c = a + 1; c < defs.size(); ++c) add_edge(g, defs[a], defs[c]);

            for (const std::string& d : defs) live_now.erase(d);
            for (const std::string& u : ir::uses_of(instr)) live_now.insert(u);
        }
    }

    for (const std::string& n : g.nodes) g.edges[n];
    return g;
}

Coloring greedy_color(const Interference& graph) {
    Coloring out;
    out.nodes = graph.nodes;

    std::vector<std::string> order = graph.nodes;
    std::stable_sort(order.begin(), order.end(), [&](const std::string& a, const std::string& b) {
        const std::size_t da = graph.degree(a), db = graph.degree(b);
        if (da != db) return da > db;
        return a < b;
    });

    for (const std::string& node : order) {
        std::vector<bool> used(graph.nodes.size() + 1, false);
        const auto it = graph.edges.find(node);
        if (it != graph.edges.end())
            for (const std::string& nb : it->second) {
                const auto c = out.color.find(nb);
                if (c != out.color.end() && c->second >= 0)
                    used[static_cast<std::size_t>(c->second)] = true;
            }
        int color = 0;
        while (used[static_cast<std::size_t>(color)]) ++color;
        out.color[node] = color;
        out.num_colors = std::max(out.num_colors, color + 1);
    }
    return out;
}

std::string interference_to_text(const Interference& graph) {
    std::ostringstream out;
    out << "interference graph: " << graph.nodes.size() << " node(s)\n";
    for (const std::string& n : graph.nodes) {
        out << "  " << n << ":";
        const auto it = graph.edges.find(n);
        if (it != graph.edges.end() && !it->second.empty()) {
            for (const std::string& v : it->second) out << " " << v;
        } else {
            out << " -";
        }
        out << "\n";
    }
    return out.str();
}

std::string interference_to_dot(const Interference& graph, const Coloring& coloring) {
    std::ostringstream out;
    out << "graph interference {\n  node [fontname=monospace];\n";
    for (const std::string& n : graph.nodes) {
        const auto c = coloring.color.find(n);
        out << "  \"" << n << "\" [label=\"" << n
            << " : " << (c == coloring.color.end() ? -1 : c->second) << "\"];\n";
    }
    for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
        const auto it = graph.edges.find(graph.nodes[i]);
        if (it == graph.edges.end()) continue;
        for (std::size_t j = i + 1; j < graph.nodes.size(); ++j)
            if (it->second.count(graph.nodes[j])) out << "  \"" << graph.nodes[i] << "\" -- \""
                                                      << graph.nodes[j] << "\";\n";
    }
    out << "}\n";
    return out.str();
}

std::string coloring_to_text(const Coloring& coloring) {
    std::ostringstream out;
    out << "coloring: " << coloring.num_colors << " color(s)\n";
    for (const std::string& n : coloring.nodes) {
        const auto c = coloring.color.find(n);
        out << "  " << n << " -> r" << (c == coloring.color.end() ? -1 : c->second) << "\n";
    }
    return out.str();
}

}
