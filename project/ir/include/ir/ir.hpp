#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ast/ast.hpp"

namespace funny::ir {

enum class BinOp { Add, Sub, Mul, Div, Eq, Ne, Lt, Le, Gt, Ge, And, Or };
enum class UnOp { Neg, Not };

const char* to_symbol(BinOp op);
const char* to_symbol(UnOp op);

bool is_comparison(BinOp op);

enum class ValueKind { Int, Array };

struct VarDecl {
    std::string name;
    ValueKind kind = ValueKind::Int;
};

struct Const {
    std::string dst;
    std::int64_t value = 0;
    bool is_bool = false;
};
struct Copy {
    std::string dst;
    std::string src;
};
struct Bin {
    std::string dst;
    BinOp op = BinOp::Add;
    std::string lhs;
    std::string rhs;
};
struct Un {
    std::string dst;
    UnOp op = UnOp::Neg;
    std::string operand;
};
struct Load {
    std::string dst;
    std::string base;
    std::string index;
};
struct Update {
    std::string dst;
    std::string base;
    std::string index;
    std::string value;
};
struct Goto {
    std::string target;
};
struct IfGoto {
    std::string cond;
    std::string target;
};
struct Call {
    std::vector<std::string> dsts;
    std::string callee;
    std::vector<std::string> args;
};
struct Ret {
    std::vector<std::string> values;
};
struct Label {
    std::string name;
};

using Instr = std::variant<Const, Copy, Bin, Un, Load, Update, Goto, IfGoto, Call, Ret, Label>;

struct Function {
    std::string name;
    std::vector<VarDecl> params;
    std::vector<VarDecl> results;
    std::vector<VarDecl> locals;
    std::vector<Instr> instrs;
};

struct Module {
    std::vector<Function> functions;

    const Function* find(const std::string& name) const;
};

Module lower(const ast::Module& module);

void canonicalize(std::vector<Instr>& instrs);

bool is_pure(const Instr& instr);
bool is_may_fail(const Instr& instr);
std::vector<std::string> defs_of(const Instr& instr);
std::vector<std::string> uses_of(const Instr& instr);

}
