#include "ir/print.hpp"

#include <sstream>

namespace funny::ir {

namespace {

void print_instr(const Instr& instr, std::ostringstream& out) {
    std::visit(
        ast::Overloaded{
            [&](const Label& i) { out << i.name << ":"; },
            [&](const Const& i) {
                if (i.is_bool) out << "  " << i.dst << " := " << (i.value ? "true" : "false");
                else out << "  " << i.dst << " := " << i.value;
            },
            [&](const Copy& i) { out << "  " << i.dst << " := " << i.src; },
            [&](const Bin& i) {
                out << "  " << i.dst << " := " << i.lhs << " " << to_symbol(i.op) << " " << i.rhs;
            },
            [&](const Un& i) {
                if (i.op == UnOp::Neg) out << "  " << i.dst << " := -" << i.operand;
                else out << "  " << i.dst << " := not " << i.operand;
            },
            [&](const Load& i) { out << "  " << i.dst << " := load " << i.base << "[" << i.index << "]"; },
            [&](const Update& i) {
                out << "  " << i.dst << " := update(" << i.base << ", " << i.index << ", " << i.value
                    << ")";
            },
            [&](const Goto& i) { out << "  goto " << i.target; },
            [&](const IfGoto& i) { out << "  if " << i.cond << " goto " << i.target; },
            [&](const Call& i) {
                out << "  ";
                for (std::size_t k = 0; k < i.dsts.size(); ++k) {
                    if (k) out << ", ";
                    out << i.dsts[k];
                }
                out << " := call " << i.callee << "(";
                for (std::size_t k = 0; k < i.args.size(); ++k) {
                    if (k) out << ", ";
                    out << i.args[k];
                }
                out << ")";
            },
            [&](const Ret& i) {
                out << "  return";
                for (std::size_t k = 0; k < i.values.size(); ++k) {
                    out << (k ? ", " : " ");
                    out << i.values[k];
                }
            },
        },
        instr);
}

}

const char* kind_word(ValueKind kind) { return kind == ValueKind::Array ? "int[]" : "int"; }

std::string to_string(const Instr& instr) {
    std::ostringstream out;
    print_instr(instr, out);
    return out.str();
}

std::string to_string(const Function& fn) {
    std::ostringstream out;
    out << "function " << fn.name << "(";
    for (std::size_t i = 0; i < fn.params.size(); ++i) {
        if (i) out << ", ";
        out << fn.params[i].name << ": " << kind_word(fn.params[i].kind);
    }
    out << ") returns (";
    for (std::size_t i = 0; i < fn.results.size(); ++i) {
        if (i) out << ", ";
        out << fn.results[i].name << ": " << kind_word(fn.results[i].kind);
    }
    out << ")";
    if (!fn.locals.empty()) {
        out << " uses ";
        for (std::size_t i = 0; i < fn.locals.size(); ++i) {
            if (i) out << ", ";
            out << fn.locals[i].name << ": " << kind_word(fn.locals[i].kind);
        }
    }
    out << "\n";
    for (const auto& instr : fn.instrs) {
        print_instr(instr, out);
        out << "\n";
    }
    return out.str();
}

std::string to_string(const Module& module) {
    std::ostringstream out;
    for (std::size_t i = 0; i < module.functions.size(); ++i) {
        if (i) out << "\n";
        out << to_string(module.functions[i]);
    }
    return out.str();
}

}
