#include "ast/ast.hpp"

namespace funny::ast {

const char* to_string(ExprType type) {
    switch (type) {
        case ExprType::Error: return "error";
        case ExprType::Unknown: return "unknown";
        case ExprType::Int: return "int";
        case ExprType::IntArray: return "int[]";
        case ExprType::Pred: return "pred";
    }
    return "?";
}

const char* to_string(SymbolKind kind) {
    switch (kind) {
        case SymbolKind::Builtin: return "builtin";
        case SymbolKind::Function: return "function";
        case SymbolKind::Formula: return "formula";
        case SymbolKind::Param: return "parameter";
        case SymbolKind::Result: return "result";
        case SymbolKind::Local: return "local";
        case SymbolKind::QuantVar: return "quantifier";
    }
    return "?";
}

const char* to_string(Type type) {
    switch (type) {
        case Type::Int: return "int";
        case Type::IntArray: return "int[]";
    }
    return "?";
}

const char* to_string(UnaryOp op) {
    switch (op) {
        case UnaryOp::Neg: return "neg";
        case UnaryOp::Not: return "not";
    }
    return "?";
}

const char* to_string(BinaryOp op) {
    switch (op) {
        case BinaryOp::Add: return "+";
        case BinaryOp::Sub: return "-";
        case BinaryOp::Mul: return "*";
        case BinaryOp::Div: return "/";
        case BinaryOp::Eq: return "==";
        case BinaryOp::Ne: return "!=";
        case BinaryOp::Lt: return "<";
        case BinaryOp::Le: return "<=";
        case BinaryOp::Gt: return ">";
        case BinaryOp::Ge: return ">=";
        case BinaryOp::And: return "and";
        case BinaryOp::Or: return "or";
        case BinaryOp::Implies: return "->";
    }
    return "?";
}

const char* to_string(QuantifierKind kind) {
    switch (kind) {
        case QuantifierKind::Forall: return "forall";
        case QuantifierKind::Exists: return "exists";
    }
    return "?";
}

}