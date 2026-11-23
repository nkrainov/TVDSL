#pragma once

#include <string>

#include "ir/ir.hpp"

namespace funny::ir {

std::string to_string(const Instr& instr);
std::string to_string(const Function& fn);
std::string to_string(const Module& module);

}
