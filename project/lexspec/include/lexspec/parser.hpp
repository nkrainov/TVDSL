#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "lexspec/ast.hpp"

namespace funny::lexspec {

class RegexError : public std::runtime_error {
public:
    RegexError(std::size_t line, std::size_t column, std::string message);

    std::size_t line() const { return line_; }
    std::size_t column() const { return column_; }
    const std::string& message() const { return message_; }

private:
    std::size_t line_;
    std::size_t column_;
    std::string message_;
};

struct TokenSpec {
    std::string name;
    bool skip = false;
    NodePtr regex;
};

NodePtr parse_regex(std::string_view text);

std::vector<TokenSpec> parse_token_file(std::string_view text);

}