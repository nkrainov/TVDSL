#pragma once

#include <bitset>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace funny::lexspec {

inline constexpr std::size_t kAsciiSize = 128;
using CharSet = std::bitset<kAsciiSize>;

struct Node;
using NodePtr = std::unique_ptr<Node>;

struct Node {
    enum class Kind { Set, Concat, Alt, Star, Plus, Optional };

    Kind kind = Kind::Set;
    CharSet set;
    std::vector<NodePtr> children;
};

NodePtr make_set(const CharSet& set);
NodePtr make_char(unsigned char c);
NodePtr make_concat(std::vector<NodePtr> items);
NodePtr make_alt(std::vector<NodePtr> items);
NodePtr make_unary(Node::Kind kind, NodePtr child);

bool nullable(const Node& node);

std::string to_string(const Node& node);

}