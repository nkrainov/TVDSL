#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "ast/ast.hpp"

namespace funny::sema {

struct Diagnostic {
    std::size_t line = 0;
    std::size_t column = 0;
    std::string message;
};

std::string to_string(const Diagnostic& d);

struct Result {
    std::vector<Diagnostic> errors;
    bool ok() const { return errors.empty(); }
};

Result analyze(ast::Module& module);

}