#pragma once

#include <string>
#include <vector>

#include "ir/ir.hpp"

namespace funny::jvm {

struct Options {
    std::string class_name = "Main";
};

struct Result {
    std::string jasmin;
    std::vector<std::string> errors;
    bool ok() const { return errors.empty(); }
};

std::string method_descriptor(const ir::Function& fn);

Result compile(const ir::Module& module, const Options& options);

}
