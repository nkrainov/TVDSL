#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ir/ir.hpp"

namespace funny::interp {

struct Value {
    enum class Kind { Int, Array };
    Kind kind = Kind::Int;
    std::int64_t int_value = 0;
    std::shared_ptr<std::vector<std::int32_t>> array;

    static Value make_int(std::int64_t v);
    static Value make_array(std::vector<std::int32_t> elements);
    bool is_int() const { return kind == Kind::Int; }
    bool is_array() const { return kind == Kind::Array; }
};

struct RunResult {
    bool ok = true;
    std::string error;
    std::vector<Value> results;

    static RunResult success(std::vector<Value> results);
    static RunResult failure(std::string error);
};

RunResult run(const ir::Module& module, const std::string& function, const std::vector<Value>& args,
              std::uint64_t max_steps = 100000000, std::size_t max_depth = 10000);

}
