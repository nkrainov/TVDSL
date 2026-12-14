#include "ir/ir.hpp"

#include <map>
#include <set>

#include "ast/ast.hpp"

namespace funny::ir {

const char* to_symbol(BinOp op) {
    switch (op) {
        case BinOp::Add: return "+";
        case BinOp::Sub: return "-";
        case BinOp::Mul: return "*";
        case BinOp::Div: return "/";
        case BinOp::Eq: return "==";
        case BinOp::Ne: return "!=";
        case BinOp::Lt: return "<";
        case BinOp::Le: return "<=";
        case BinOp::Gt: return ">";
        case BinOp::Ge: return ">=";
        case BinOp::And: return "and";
        case BinOp::Or: return "or";
    }
    return "?";
}

const char* to_symbol(UnOp op) { return op == UnOp::Neg ? "-" : "not"; }

bool is_comparison(BinOp op) {
    switch (op) {
        case BinOp::Eq:
        case BinOp::Ne:
        case BinOp::Lt:
        case BinOp::Le:
        case BinOp::Gt:
        case BinOp::Ge: return true;
        default: return false;
    }
}

const Function* Module::find(const std::string& name) const {
    for (const Function& f : functions)
        if (f.name == name) return &f;
    return nullptr;
}

bool is_pure(const Instr& instr) {
    return std::visit(
        ast::Overloaded{
            [](const Const&) { return true; },
            [](const Copy&) { return true; },
            [](const Bin& b) { return b.op != BinOp::Div; },
            [](const Un&) { return true; },
            [](const Load&) { return false; },
            [](const Update&) { return false; },
            [](const Goto&) { return false; },
            [](const IfGoto&) { return false; },
            [](const Call&) { return false; },
            [](const Ret&) { return false; },
            [](const Label&) { return false; },
        },
        instr);
}

bool is_may_fail(const Instr& instr) {
    return std::visit(
        ast::Overloaded{
            [](const Bin& b) { return b.op == BinOp::Div; },
            [](const Load&) { return true; },
            [](const Update&) { return true; },
            [](const Call&) { return true; },
            [](const auto&) { return false; },
        },
        instr);
}

std::vector<std::string> defs_of(const Instr& instr) {
    std::vector<std::string> out;
    std::visit(
        ast::Overloaded{
            [&](const Const& i) { out.push_back(i.dst); },
            [&](const Copy& i) { out.push_back(i.dst); },
            [&](const Bin& i) { out.push_back(i.dst); },
            [&](const Un& i) { out.push_back(i.dst); },
            [&](const Load& i) { out.push_back(i.dst); },
            [&](const Update& i) { out.push_back(i.dst); },
            [&](const Call& i) { for (const auto& d : i.dsts) out.push_back(d); },
            [](const auto&) {},
        },
        instr);
    return out;
}

std::vector<std::string> uses_of(const Instr& instr) {
    std::vector<std::string> out;
    std::visit(
        ast::Overloaded{
            [&](const Copy& i) { out.push_back(i.src); },
            [&](const Bin& i) { out.push_back(i.lhs); out.push_back(i.rhs); },
            [&](const Un& i) { out.push_back(i.operand); },
            [&](const Load& i) { out.push_back(i.base); out.push_back(i.index); },
            [&](const Update& i) { out.push_back(i.base); out.push_back(i.index); out.push_back(i.value); },
            [&](const IfGoto& i) { out.push_back(i.cond); },
            [&](const Call& i) { for (const auto& a : i.args) out.push_back(a); },
            [&](const Ret& i) { for (const auto& v : i.values) out.push_back(v); },
            [](const auto&) {},
        },
        instr);
    return out;
}

namespace {

ValueKind kind_of(const ast::Module& m, ast::SymbolId id) {
    if (id == ast::kNoSymbol) return ValueKind::Int;
    return m.symbols[id].type == ast::ExprType::IntArray ? ValueKind::Array : ValueKind::Int;
}

class Lowerer {
public:
    Lowerer(const ast::Module& m) : m_(m) {}

    Function lower_function(const ast::Function& f) {
        Function out;
        out.name = f.name;
        temp_no_ = 0;
        label_counts_.clear();

        for (const ast::Param& p : f.params)
            out.params.push_back({p.name, kind_of(m_, p.symbol)});
        for (const ast::Param& r : f.results)
            out.results.push_back({r.name, kind_of(m_, r.symbol)});
        for (const ast::LocalVar& l : f.locals)
            out.locals.push_back({l.name, kind_of(m_, l.symbol)});

        if (f.body) stmt(*f.body, out.instrs);

        std::vector<std::string> rets;
        for (const ast::Param& r : f.results) rets.push_back(r.name);
        if (!rets.empty()) emit(out.instrs, Ret{std::move(rets)});
        canonicalize(out.instrs);
        return out;
    }

private:
    const ast::Module& m_;
    int temp_no_ = 0;
    std::map<std::string, int> label_counts_;

    std::string fresh_temp() { return "t" + std::to_string(++temp_no_); }
    std::string fresh_label(const std::string& stem) {
        const int n = ++label_counts_[stem];
        return n == 1 ? stem : stem + std::to_string(n);
    }

    void emit(std::vector<Instr>& out, Instr instr) { out.push_back(std::move(instr)); }

    std::string eval(const ast::Expr& e, std::vector<Instr>& out) {
        return std::visit(
            ast::Overloaded{
                [&](const ast::IntLit& lit) -> std::string {
                    const std::string t = fresh_temp();
                    emit(out, Const{t, lit.value, false});
                    return t;
                },
                [&](const ast::BoolLit& lit) -> std::string {
                    const std::string t = fresh_temp();
                    emit(out, Const{t, lit.value ? 1 : 0, true});
                    return t;
                },
                [&](const ast::Var& v) -> std::string { return v.name; },
                [&](const ast::Index& i) -> std::string {
                    const std::string base = eval(*i.base, out);
                    const std::string idx = eval(*i.index, out);
                    const std::string t = fresh_temp();
                    emit(out, Load{t, base, idx});
                    return t;
                },
                [&](const ast::Call& c) -> std::string {
                    std::vector<std::string> args;
                    for (const auto& a : c.args) args.push_back(eval(*a, out));
                    const std::string t = fresh_temp();
                    emit(out, Call{{t}, c.name, std::move(args)});
                    return t;
                },
                [&](const ast::Unary& u) -> std::string {
                    if (u.op == ast::UnaryOp::Neg) {
                        if (const auto* lit = std::get_if<ast::IntLit>(&u.operand->node)) {
                            const std::string t = fresh_temp();
                            emit(out, Const{t, -lit->value, false});
                            return t;
                        }
                    }
                    const std::string v = eval(*u.operand, out);
                    const std::string t = fresh_temp();
                    emit(out, Un{t, u.op == ast::UnaryOp::Neg ? UnOp::Neg : UnOp::Not, v});
                    return t;
                },
                [&](const ast::Binary& b) -> std::string {
                    const std::string l = eval(*b.lhs, out);
                    const std::string r = eval(*b.rhs, out);
                    const std::string t = fresh_temp();
                    emit(out, Bin{t, static_cast<BinOp>(b.op), l, r});
                    return t;
                },
                [](const auto&) -> std::string { return "?"; },
            },
            e.node);
    }

    void eval_into(const ast::Expr& e, const std::string& target, std::vector<Instr>& out) {
        if (const auto* lit = std::get_if<ast::IntLit>(&e.node)) {
            emit(out, Const{target, lit->value, false});
            return;
        }
        if (const auto* lit = std::get_if<ast::BoolLit>(&e.node)) {
            emit(out, Const{target, lit->value ? 1 : 0, true});
            return;
        }
        if (const auto* u = std::get_if<ast::Unary>(&e.node); u && u->op == ast::UnaryOp::Neg) {
            if (const auto* lit = std::get_if<ast::IntLit>(&u->operand->node)) {
                emit(out, Const{target, -lit->value, false});
                return;
            }
        }
        const std::string v = eval(e, out);
        if (v != target) emit(out, Copy{target, v});
    }

    void emit_cond(const ast::Expr& e, const std::string& l_true, const std::string& l_false,
                   std::vector<Instr>& out) {
        if (const auto* lit = std::get_if<ast::BoolLit>(&e.node)) {
            emit(out, Goto{lit->value ? l_true : l_false});
            return;
        }
        if (const auto* u = std::get_if<ast::Unary>(&e.node); u && u->op == ast::UnaryOp::Not) {
            emit_cond(*u->operand, l_false, l_true, out);
            return;
        }
        if (const auto* b = std::get_if<ast::Binary>(&e.node)) {
            if (b->op == ast::BinaryOp::And) {
                const std::string mid = fresh_label("L_and");
                emit_cond(*b->lhs, mid, l_false, out);
                emit(out, Label{mid});
                emit_cond(*b->rhs, l_true, l_false, out);
                return;
            }
            if (b->op == ast::BinaryOp::Or) {
                const std::string mid = fresh_label("L_or");
                emit_cond(*b->lhs, l_true, mid, out);
                emit(out, Label{mid});
                emit_cond(*b->rhs, l_true, l_false, out);
                return;
            }
            if (b->op == ast::BinaryOp::Implies) {

                const std::string mid = fresh_label("L_impl");
                emit_cond(*b->lhs, l_true, mid, out);
                emit(out, Label{mid});
                emit_cond(*b->rhs, l_true, l_false, out);
                return;
            }
        }
        const std::string t = eval(e, out);
        emit(out, IfGoto{t, l_true});
        emit(out, Goto{l_false});
    }

    void stmt(const ast::Stmt& s, std::vector<Instr>& out) {
        std::visit(
            ast::Overloaded{
                [&](const ast::Assign& a) {
                    if (a.target.indices.empty()) {
                        eval_into(*a.value, a.target.name, out);
                        return;
                    }

                    const std::string idx = eval(*a.target.indices[0], out);
                    const std::string val = eval(*a.value, out);
                    const std::string t = fresh_temp();
                    emit(out, Update{t, a.target.name, idx, val});
                    emit(out, Copy{a.target.name, t});
                },
                [&](const ast::CallAssign& a) {
                    std::vector<std::string> args;
                    for (const auto& arg : a.call.args) args.push_back(eval(*arg, out));
                    std::vector<std::string> dsts;
                    for (const auto& t : a.targets) dsts.push_back(t.name);
                    emit(out, Call{std::move(dsts), a.call.name, std::move(args)});
                },
                [&](const ast::If& i) {
                    const std::string l_then = fresh_label("L_then");
                    const std::string l_else = fresh_label("L_else");
                    const std::string l_end = fresh_label("L_end");
                    const std::string else_target = i.else_branch ? l_else : l_end;
                    emit_cond(*i.cond, l_then, else_target, out);
                    emit(out, Label{l_then});
                    if (i.then_branch) stmt(*i.then_branch, out);
                    emit(out, Goto{l_end});
                    if (i.else_branch) {
                        emit(out, Label{l_else});
                        stmt(*i.else_branch, out);
                    }
                    emit(out, Label{l_end});
                },
                [&](const ast::While& w) {
                    const std::string l_cond = fresh_label("L_cond");
                    const std::string l_body = fresh_label("L_body");
                    const std::string l_exit = fresh_label("L_exit");
                    emit(out, Label{l_cond});
                    emit_cond(*w.cond, l_body, l_exit, out);
                    emit(out, Label{l_body});
                    if (w.body) stmt(*w.body, out);
                    emit(out, Goto{l_cond});
                    emit(out, Label{l_exit});
                },
                [&](const ast::Block& b) {
                    for (const auto& child : b.stmts)
                        if (child) stmt(*child, out);
                },
                [&](const ast::Assert&) {},
                [&](const ast::Assume&) {},
                [&](const ast::ErrorStmt&) {},
            },
            s.node);
    }

};

}

void canonicalize(std::vector<Instr>& instrs) {
    for (int iter = 0; iter < 8; ++iter) {
        bool changed = false;

        std::map<std::string, std::size_t> label_at;
        for (std::size_t i = 0; i < instrs.size(); ++i)
            if (const auto* l = std::get_if<Label>(&instrs[i])) label_at[l->name] = i;

        auto thread_target = [&](const std::string& target) -> std::string {
            const auto it = label_at.find(target);
            if (it == label_at.end()) return target;
            std::size_t j = it->second + 1;
            if (j < instrs.size()) {
                if (const auto* g = std::get_if<Goto>(&instrs[j])) {
                    if (g->target != target) return g->target;
                }
            }
            return target;
        };
        for (auto& instr : instrs) {
            if (auto* g = std::get_if<Goto>(&instr)) {
                const std::string t = thread_target(g->target);
                if (t != g->target) {
                    g->target = t;
                    changed = true;
                }
            } else if (auto* f = std::get_if<IfGoto>(&instr)) {
                const std::string t = thread_target(f->target);
                if (t != f->target) {
                    f->target = t;
                    changed = true;
                }
            }
        }
        if (changed) continue;

        std::vector<Instr> kept;
        kept.reserve(instrs.size());
        for (std::size_t i = 0; i < instrs.size(); ++i) {
            if (const auto* g = std::get_if<Goto>(&instrs[i])) {
                if (i + 1 < instrs.size()) {
                    if (const auto* l = std::get_if<Label>(&instrs[i + 1]); l && l->name == g->target) {
                        changed = true;
                        continue;
                    }
                }
            }
            kept.push_back(std::move(instrs[i]));
        }
        instrs = std::move(kept);
        if (changed) continue;

        std::set<std::string> referenced;
        for (const auto& instr : instrs) {
            if (const auto* g = std::get_if<Goto>(&instr)) referenced.insert(g->target);
            else if (const auto* f = std::get_if<IfGoto>(&instr)) referenced.insert(f->target);
        }
        std::vector<Instr> kept2;
        kept2.reserve(instrs.size());
        for (auto& instr : instrs) {
            if (const auto* l = std::get_if<Label>(&instr)) {
                if (!referenced.count(l->name)) {
                    changed = true;
                    continue;
                }
            }
            kept2.push_back(std::move(instr));
        }
        instrs = std::move(kept2);
        if (!changed) break;
    }
}

Module lower(const ast::Module& module) {
    Lowerer lowerer(module);
    Module out;
    for (const auto& def : module.definitions) {
        if (const auto* f = std::get_if<ast::Function>(&def)) out.functions.push_back(lowerer.lower_function(*f));
    }
    return out;
}

}
