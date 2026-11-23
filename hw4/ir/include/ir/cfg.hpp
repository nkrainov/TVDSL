#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "ir/ir.hpp"

namespace funny::ir {

struct Cfg {
    struct Block {
        int id = 0;
        std::string label;
        int begin = 0;
        int end = 0;
        std::vector<int> preds;
        std::vector<int> succs;
    };

    std::vector<Block> blocks;
};

Cfg build_cfg(const Function& fn);

struct Liveness {
    std::vector<std::set<std::string>> use;
    std::vector<std::set<std::string>> def;
    std::vector<std::set<std::string>> in;
    std::vector<std::set<std::string>> out;
};

Liveness compute_liveness(const Function& fn, const Cfg& cfg);

std::string cfg_to_text(const Function& fn, const Cfg& cfg);
std::string cfg_to_dot(const Function& fn, const Cfg& cfg);
std::string liveness_to_text(const Function& fn, const Cfg& cfg, const Liveness& live);

}
