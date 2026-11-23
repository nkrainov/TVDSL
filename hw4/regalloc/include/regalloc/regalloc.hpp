#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "ir/cfg.hpp"
#include "ir/ir.hpp"

namespace funny::regalloc {

struct Interference {
    std::vector<std::string> nodes;
    std::map<std::string, std::set<std::string>> edges;

    bool connected(const std::string& a, const std::string& b) const;
    std::size_t degree(const std::string& node) const;
};

Interference build_interference(const ir::Function& fn, const ir::Cfg& cfg,
                                const ir::Liveness& live);

struct Coloring {
    std::vector<std::string> nodes;
    std::map<std::string, int> color;
    int num_colors = 0;
};

Coloring greedy_color(const Interference& graph);

std::string interference_to_text(const Interference& graph);
std::string interference_to_dot(const Interference& graph, const Coloring& coloring);
std::string coloring_to_text(const Coloring& coloring);

}
