#pragma once

#include <cstddef>
#include <string>

#include "ir/ir.hpp"

namespace funny::opt {

struct Flags {
    bool constants = true;
    bool simplify = true;
    bool cse = true;
    bool dce = true;
};

struct FunctionMetrics {
    std::size_t instrs = 0;
    std::size_t temps = 0;
    std::size_t blocks = 0;
};

FunctionMetrics measure(const ir::Function& fn);

void optimize(ir::Function& fn, const Flags& flags);

}
