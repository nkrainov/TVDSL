#include "sema/sema.hpp"

#include <algorithm>
#include <functional>
#include <unordered_map>

namespace funny::sema {

std::string to_string(const Diagnostic& d) {
    return std::to_string(d.line) + ":" + std::to_string(d.column) + ": " + d.message;
}

namespace {

using ast::ExprType;
using ast::kNoSymbol;
using ast::Position;
using ast::SymbolId;
using ast::SymbolKind;

struct Ty {
    enum class Kind { Error, Int, IntArray, Pred, Var };
    Kind kind = Kind::Error;
    int var = -1;
};

Ty error_ty() { return Ty{Ty::Kind::Error, -1}; }

Ty concrete(ExprType t) {
    switch (t) {
        case ExprType::Int: return Ty{Ty::Kind::Int, -1};
        case ExprType::IntArray: return Ty{Ty::Kind::IntArray, -1};
        case ExprType::Pred: return Ty{Ty::Kind::Pred, -1};
        default: return error_ty();
    }
}

ExprType to_expr(Ty::Kind k) {
    switch (k) {
        case Ty::Kind::Int: return ExprType::Int;
        case Ty::Kind::IntArray: return ExprType::IntArray;
        case Ty::Kind::Pred: return ExprType::Pred;
        default: return ExprType::Error;
    }
}

ExprType to_expr(ast::Type t) { return t == ast::Type::Int ? ExprType::Int : ExprType::IntArray; }

const char* kind_word(SymbolKind k) {
    switch (k) {
        case SymbolKind::Builtin: return "a built-in function";
        case SymbolKind::Function: return "a function";
        case SymbolKind::Formula: return "a formula";
        case SymbolKind::Param: return "a parameter";
        case SymbolKind::Result: return "a return value";
        case SymbolKind::Local: return "a local variable";
        case SymbolKind::QuantVar: return "a quantifier variable";
    }
    return "a name";
}

std::string at_str(Position p) { return std::to_string(p.line) + ":" + std::to_string(p.column); }

enum class Want { Value, Pred };
enum class Ctx { Requires, Ensures, Body, Formula };

class Analyzer {
public:
    explicit Analyzer(ast::Module& m) : m_(m) {}

    Result run() {
        m_.symbols.clear();
        m_.analyzed = false;

        collect_signatures();

        for (ast::Definition& def : m_.definitions)
            std::visit(ast::Overloaded{[&](ast::Function& f) { check_function(f); },
                                       [&](ast::Formula& f) { check_formula(f); }},
                       def);

        std::stable_sort(errors_.begin(), errors_.end(), [](const Diagnostic& a, const Diagnostic& b) {
            return a.line != b.line ? a.line < b.line : a.column < b.column;
        });
        Result r;
        r.errors = std::move(errors_);
        m_.analyzed = r.ok();
        return r;
    }

private:
    ast::Module& m_;
    std::vector<Diagnostic> errors_;
    std::unordered_map<std::string, SymbolId> module_names_;
    ast::Function* function_ = nullptr;

    struct QuantScope {
        std::string name;
        SymbolId id;
    };
    std::unordered_map<std::string, SymbolId> vars_;
    std::vector<QuantScope> quant_;
    Ctx ctx_ = Ctx::Body;

    std::unordered_map<SymbolId, int> local_var_;
    std::vector<int> parent_;
    std::vector<ExprType> bound_;
    std::vector<std::function<void()>> finalizers_;

    void report(Position pos, std::string message) {
        for (const Diagnostic& d : errors_)
            if (d.line == pos.line && d.column == pos.column && d.message == message) return;
        errors_.push_back(Diagnostic{pos.line, pos.column, std::move(message)});
    }

    SymbolId add_symbol(ast::Symbol s) {
        m_.symbols.push_back(std::move(s));
        return static_cast<SymbolId>(m_.symbols.size() - 1);
    }

    void collect_signatures() {
        ast::Symbol length;
        length.name = "length";
        length.kind = SymbolKind::Builtin;
        length.params = {ExprType::IntArray};
        length.results = {ExprType::Int};
        module_names_["length"] = add_symbol(std::move(length));

        for (ast::Definition& def : m_.definitions)
            std::visit(ast::Overloaded{
                           [&](ast::Function& f) {
                               f.symbol = declare_callable(f.name, f.pos, SymbolKind::Function, f.params, &f.results);
                           },
                           [&](ast::Formula& f) {
                               f.symbol = declare_callable(f.name, f.pos, SymbolKind::Formula, f.params, nullptr);
                           }},
                       def);
    }

    SymbolId declare_callable(const std::string& name, Position pos, SymbolKind kind,
                              const std::vector<ast::Param>& params, const std::vector<ast::Param>* results) {
        ast::Symbol s;
        s.name = name;
        s.kind = kind;
        s.pos = pos;
        for (const ast::Param& p : params) s.params.push_back(to_expr(p.type));
        if (results)
            for (const ast::Param& r : *results) s.results.push_back(to_expr(r.type));
        const SymbolId id = add_symbol(std::move(s));

        if (name == "length") {
            report(pos, "'length' is reserved for the built-in function and cannot be declared");
            return id;
        }
        const auto [it, inserted] = module_names_.emplace(name, id);
        if (!inserted) {
            const ast::Symbol& prev = m_.symbols[it->second];
            report(pos, "'" + name + "' is already declared as " + kind_word(prev.kind) + " at " + at_str(prev.pos));
        }
        return id;
    }

    SymbolId declare_var(const std::string& name, Position pos, SymbolKind kind, ExprType type, bool inferred) {
        ast::Symbol s;
        s.name = name;
        s.kind = kind;
        s.pos = pos;
        s.writable = kind == SymbolKind::Result || kind == SymbolKind::Local;
        s.type = type;
        s.inferred = inferred;
        const SymbolId id = add_symbol(std::move(s));
        if (inferred) local_var_[id] = new_var();

        const auto [it, inserted] = vars_.emplace(name, id);
        if (!inserted) {
            const ast::Symbol& prev = m_.symbols[it->second];
            report(pos, "'" + name + "' is already declared as " + kind_word(prev.kind) + " at " + at_str(prev.pos));
        }
        return id;
    }

    bool visible(SymbolKind kind) const {
        switch (ctx_) {
            case Ctx::Requires: return kind == SymbolKind::Param;
            case Ctx::Ensures: return kind == SymbolKind::Param || kind == SymbolKind::Result;
            case Ctx::Body: return kind == SymbolKind::Param || kind == SymbolKind::Result || kind == SymbolKind::Local;
            case Ctx::Formula: return kind == SymbolKind::Param;
        }
        return false;
    }

    SymbolId declare_quant(const ast::Param& var) {
        ast::Symbol s;
        s.name = var.name;
        s.kind = SymbolKind::QuantVar;
        s.pos = var.pos;
        s.type = to_expr(var.type);

        bool clash = false;
        for (const QuantScope& q : quant_) {
            if (q.name == var.name && !clash) {
                report(var.pos, "quantifier variable '" + var.name + "' hides the quantifier variable declared at " +
                                    at_str(m_.symbols[q.id].pos));
                clash = true;
            }
        }
        const auto it = vars_.find(var.name);
        if (!clash && it != vars_.end() && visible(m_.symbols[it->second].kind)) {
            const ast::Symbol& prev = m_.symbols[it->second];
            report(var.pos, "quantifier variable '" + var.name + "' hides " + kind_word(prev.kind) + " of the same name declared at " +
                                at_str(prev.pos));
        }
        return add_symbol(std::move(s));
    }

    // Цель присваивания в теле функции: неизвестное имя объявляется локальной переменной,
    // её тип выводится из первого присваивания (секция uses необязательна).
    SymbolId assignment_target(const std::string& name, Position pos) {
        const bool known = quant_.empty() ? false : [&] {
            for (const QuantScope& q : quant_)
                if (q.name == name) return true;
            return false;
        }();
        if (ctx_ == Ctx::Body && function_ && !known && !vars_.count(name) && !module_names_.count(name)) {
            ast::LocalVar local;
            local.name = name;
            local.pos = pos;
            local.symbol = declare_var(name, pos, SymbolKind::Local, ExprType::Unknown, true);
            function_->locals.push_back(std::move(local));
            return function_->locals.back().symbol;
        }
        return lookup_name(name, pos);
    }

    SymbolId lookup_name(const std::string& name, Position pos) {
        for (auto it = quant_.rbegin(); it != quant_.rend(); ++it)
            if (it->name == name) return it->id;

        const auto v = vars_.find(name);
        if (v != vars_.end()) {
            const SymbolKind kind = m_.symbols[v->second].kind;
            if (visible(kind)) return v->second;
            const bool requires_ctx = ctx_ == Ctx::Requires;
            report(pos, "'" + name + "' is " + kind_word(kind) + " and is not visible in " +
                            (requires_ctx ? "requires: only parameters" : "ensures: only parameters and return values") +
                            " can be used there");
            return kNoSymbol;
        }
        const auto f = module_names_.find(name);
        if (f != module_names_.end()) {
            report(pos, "'" + name + "' is " + kind_word(m_.symbols[f->second].kind) + ", not a variable");
            return kNoSymbol;
        }
        report(pos, "unknown name '" + name + "'");
        return kNoSymbol;
    }

    int new_var() {
        parent_.push_back(static_cast<int>(parent_.size()));
        bound_.push_back(ExprType::Unknown);
        return static_cast<int>(parent_.size() - 1);
    }
    int find(int v) {
        while (parent_[static_cast<std::size_t>(v)] != v) {
            parent_[static_cast<std::size_t>(v)] = parent_[static_cast<std::size_t>(parent_[static_cast<std::size_t>(v)])];
            v = parent_[static_cast<std::size_t>(v)];
        }
        return v;
    }
    Ty resolve(Ty t) {
        if (t.kind != Ty::Kind::Var) return t;
        const int root = find(t.var);
        if (bound_[static_cast<std::size_t>(root)] != ExprType::Unknown) return concrete(bound_[static_cast<std::size_t>(root)]);
        return Ty{Ty::Kind::Var, root};
    }
    bool unify(Ty a, Ty b) {
        a = resolve(a);
        b = resolve(b);
        if (a.kind == Ty::Kind::Error || b.kind == Ty::Kind::Error) return true;
        if (a.kind == Ty::Kind::Var && b.kind == Ty::Kind::Var) {
            if (a.var != b.var) parent_[static_cast<std::size_t>(a.var)] = b.var;
            return true;
        }
        if (a.kind == Ty::Kind::Var) return bind(a.var, b);
        if (b.kind == Ty::Kind::Var) return bind(b.var, a);
        return a.kind == b.kind;
    }
    bool bind(int root, Ty t) {
        if (t.kind != Ty::Kind::Int && t.kind != Ty::Kind::IntArray) return false;
        bound_[static_cast<std::size_t>(root)] = to_expr(t.kind);
        return true;
    }

    std::string name_of(Ty t) {
        switch (resolve(t).kind) {
            case Ty::Kind::Int: return "int";
            case Ty::Kind::IntArray: return "int[]";
            case Ty::Kind::Pred: return "a condition";
            case Ty::Kind::Var: return "int or int[]";
            case Ty::Kind::Error: return "an invalid value";
        }
        return "?";
    }

    Ty symbol_ty(SymbolId id) {
        const auto it = local_var_.find(id);
        if (it != local_var_.end()) return Ty{Ty::Kind::Var, it->second};
        return concrete(m_.symbols[id].type);
    }

    void expect(Ty actual, Ty expected, Position pos, const std::string& context) {
        if (!unify(actual, expected))
            report(pos, "type mismatch in " + context + ": expected " + name_of(expected) + ", got " + name_of(actual));
    }

    void annotate(ExprType& slot, Ty t) {
        t = resolve(t);
        if (t.kind != Ty::Kind::Var) {
            slot = to_expr(t.kind);
            return;
        }
        slot = ExprType::Unknown;
        const int v = t.var;
        finalizers_.push_back([this, &slot, v] {
            const Ty r = resolve(Ty{Ty::Kind::Var, v});
            slot = to_expr(r.kind);
        });
    }

    Ty infer(ast::Expr& e, Want want) {
        const Ty t = infer_node(e, want);
        annotate(e.type, t);
        return t;
    }

    void expect_int(const ast::ExprPtr& p, const std::string& context) {
        if (!p) return;
        expect(infer(*p, Want::Value), concrete(ExprType::Int), p->pos, context);
    }
    void expect_pred(const ast::ExprPtr& p, const std::string& context) {
        if (!p) return;
        expect(infer(*p, Want::Pred), concrete(ExprType::Pred), p->pos, context);
    }

    Ty infer_node(ast::Expr& e, Want want) {
        return std::visit(
            ast::Overloaded{
                [&](ast::IntLit&) -> Ty { return concrete(ExprType::Int); },
                [&](ast::BoolLit&) -> Ty { return concrete(ExprType::Pred); },
                [&](ast::ErrorExpr&) -> Ty { return error_ty(); },
                [&](ast::Var& v) -> Ty {
                    const SymbolId id = lookup_name(v.name, e.pos);
                    if (id == kNoSymbol) return error_ty();
                    v.symbol = id;
                    return symbol_ty(id);
                },
                [&](ast::Index& i) -> Ty {
                    const Ty base = i.base ? infer(*i.base, Want::Value) : error_ty();
                    expect_int(i.index, "array index");
                    require_array(base, e.pos);
                    return concrete(ExprType::Int);
                },
                [&](ast::Call& c) -> Ty { return infer_call(c, e.pos, want); },
                [&](ast::Unary& u) -> Ty {
                    if (u.op == ast::UnaryOp::Neg) {
                        expect_int(u.operand, "operand of unary '-'");
                        return concrete(ExprType::Int);
                    }
                    expect_pred(u.operand, "operand of 'not'");
                    return concrete(ExprType::Pred);
                },
                [&](ast::Binary& b) -> Ty {
                    const std::string ctx = std::string("operand of '") + ast::to_string(b.op) + "'";
                    switch (b.op) {
                        case ast::BinaryOp::Add:
                        case ast::BinaryOp::Sub:
                        case ast::BinaryOp::Mul:
                        case ast::BinaryOp::Div:
                            expect_int(b.lhs, ctx);
                            expect_int(b.rhs, ctx);
                            return concrete(ExprType::Int);
                        case ast::BinaryOp::Eq:
                        case ast::BinaryOp::Ne:
                        case ast::BinaryOp::Lt:
                        case ast::BinaryOp::Le:
                        case ast::BinaryOp::Gt:
                        case ast::BinaryOp::Ge:
                            expect_int(b.lhs, ctx);
                            expect_int(b.rhs, ctx);
                            return concrete(ExprType::Pred);
                        case ast::BinaryOp::And:
                        case ast::BinaryOp::Or:
                        case ast::BinaryOp::Implies:
                            expect_pred(b.lhs, ctx);
                            expect_pred(b.rhs, ctx);
                            return concrete(ExprType::Pred);
                    }
                    return error_ty();
                },
                [&](ast::Quantifier& q) -> Ty {
                    const SymbolId id = declare_quant(q.var);
                    q.symbol = id;
                    q.var.symbol = id;
                    quant_.push_back(QuantScope{q.var.name, id});
                    expect_pred(q.body, "body of the quantifier");
                    quant_.pop_back();
                    return concrete(ExprType::Pred);
                },
            },
            e.node);
    }

    void require_array(Ty base, Position pos) {
        const Ty r = resolve(base);
        switch (r.kind) {
            case Ty::Kind::Error:
            case Ty::Kind::IntArray: return;
            case Ty::Kind::Var: unify(r, concrete(ExprType::IntArray)); return;
            case Ty::Kind::Int: report(pos, "cannot index a value of type int (only int[] values can be indexed)"); return;
            case Ty::Kind::Pred: report(pos, "cannot index a condition"); return;
        }
    }

    SymbolId resolve_callee(const std::string& name, Position pos, Want want) {
        const auto it = module_names_.find(name);
        if (it == module_names_.end()) {
            if (vars_.count(name) != 0) report(pos, "'" + name + "' is a variable, not a function");
            else report(pos, std::string(want == Want::Pred ? "unknown formula '" : "unknown function '") + name + "'");
            return kNoSymbol;
        }
        const SymbolKind kind = m_.symbols[it->second].kind;
        if (want == Want::Pred && kind != SymbolKind::Formula) {
            report(pos, "'" + name + "' is a function, not a formula: only formulas can be used as predicates");
            return kNoSymbol;
        }
        if (want == Want::Value && kind == SymbolKind::Formula) {
            report(pos, "'" + name + "' is a formula: formulas can only be used in predicates");
            return kNoSymbol;
        }
        return it->second;
    }

    void check_args(ast::Call& c, SymbolId callee, Position pos) {
        const std::vector<ExprType> params = m_.symbols[callee].params;
        const char* what = m_.symbols[callee].kind == SymbolKind::Formula ? "formula" : "function";
        if (c.args.size() != params.size()) {
            report(pos, std::string(what) + " '" + c.name + "' expects " + std::to_string(params.size()) +
                            " argument(s), got " + std::to_string(c.args.size()));
            for (auto& a : c.args)
                if (a) infer(*a, Want::Value);
            return;
        }
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (!c.args[i]) continue;
            const Ty a = infer(*c.args[i], Want::Value);
            expect(a, concrete(params[i]), c.args[i]->pos, "argument " + std::to_string(i + 1) + " of '" + c.name + "'");
        }
    }

    Ty infer_call(ast::Call& c, Position pos, Want want) {
        const SymbolId callee = resolve_callee(c.name, pos, want);
        if (callee == kNoSymbol) {
            for (auto& a : c.args)
                if (a) infer(*a, Want::Value);
            return error_ty();
        }
        c.callee = callee;
        check_args(c, callee, pos);
        if (want == Want::Pred) return concrete(ExprType::Pred);

        const std::vector<ExprType> results = m_.symbols[callee].results;
        if (results.size() != 1) {
            report(pos, "function '" + c.name + "' returns " + std::to_string(results.size()) +
                            " values and cannot be used in an expression: use a tuple assignment");
            return error_ty();
        }
        return concrete(results[0]);
    }

    void check_stmt(ast::Stmt& s) {
        std::visit(
            ast::Overloaded{
                [&](ast::Assign& a) { check_assign(a); },
                [&](ast::CallAssign& a) { check_call_assign(a, s.pos); },
                [&](ast::If& i) {
                    expect_pred(i.cond, "condition of 'if'");
                    if (i.then_branch) check_stmt(*i.then_branch);
                    if (i.else_branch) check_stmt(*i.else_branch);
                },
                [&](ast::While& w) {
                    expect_pred(w.cond, "condition of 'while'");
                    expect_pred(w.invariant, "'invariant'");
                    if (w.body) check_stmt(*w.body);
                },
                [&](ast::Block& b) {
                    for (auto& child : b.stmts)
                        if (child) check_stmt(*child);
                },
                [&](ast::Assert& a) { expect_pred(a.predicate, "'assert'"); },
                [&](ast::Assume& a) { expect_pred(a.predicate, "'assume'"); },
                [&](ast::ErrorStmt&) {},
            },
            s.node);
    }

    void check_assign(ast::Assign& a) {
        ast::LValue& lv = a.target;
        const SymbolId id = assignment_target(lv.name, lv.pos);
        const Ty value = a.value ? infer(*a.value, Want::Value) : error_ty();
        for (auto& idx : lv.indices) expect_int(idx, "array index");
        if (id == kNoSymbol) return;
        lv.symbol = id;

        const bool writable = m_.symbols[id].writable;
        if (!writable)
            report(lv.pos, std::string("cannot assign to ") + (lv.indices.empty() ? "" : "an element of ") +
                               "parameter '" + lv.name + "': parameters are read-only");

        const Position value_pos = a.value ? a.value->pos : lv.pos;
        if (lv.indices.empty()) {
            const Ty target = symbol_ty(id);
            expect(value, target, value_pos, "assignment to '" + lv.name + "'");
            annotate(lv.type, target);
            return;
        }
        require_array(symbol_ty(id), lv.pos);
        if (lv.indices.size() > 1)
            report(lv.indices[1] ? lv.indices[1]->pos : lv.pos,
                   "cannot index a value of type int (only int[] values can be indexed)");
        expect(value, concrete(ExprType::Int), value_pos, "assignment to an element of '" + lv.name + "'");
        lv.type = ExprType::Int;
    }

    void check_call_assign(ast::CallAssign& s, Position pos) {
        const SymbolId callee = resolve_callee(s.call.name, pos, Want::Value);

        std::vector<SymbolId> ids;
        for (const ast::Target& t : s.targets) ids.push_back(assignment_target(t.name, t.pos));

        if (callee == kNoSymbol) {
            for (auto& a : s.call.args)
                if (a) infer(*a, Want::Value);
            return;
        }
        s.call.callee = callee;
        check_args(s.call, callee, pos);

        const std::vector<ExprType> results = m_.symbols[callee].results;
        if (results.size() != s.targets.size())
            report(pos, "function '" + s.call.name + "' returns " + std::to_string(results.size()) +
                            " value(s), but " + std::to_string(s.targets.size()) + " target(s) given");

        for (std::size_t i = 0; i < s.targets.size(); ++i) {
            ast::Target& t = s.targets[i];
            if (ids[i] == kNoSymbol) continue;
            t.symbol = ids[i];
            if (!m_.symbols[ids[i]].writable)
                report(t.pos, "cannot assign to parameter '" + t.name + "': parameters are read-only");
            const Ty target = symbol_ty(ids[i]);
            if (i < results.size() && results.size() == s.targets.size())
                expect(concrete(results[i]), target, t.pos, "assignment to '" + t.name + "'");
            annotate(t.type, target);
        }
    }

    void begin_scope() {
        vars_.clear();
        quant_.clear();
        local_var_.clear();
        parent_.clear();
        bound_.clear();
        finalizers_.clear();
    }

    void finish(const std::vector<ast::LocalVar>& locals, std::size_t errors_before) {
        const bool function_has_errors = errors_.size() > errors_before;
        for (const ast::LocalVar& l : locals) {
            const auto it = local_var_.find(l.symbol);
            if (it == local_var_.end()) continue;
            const Ty t = resolve(Ty{Ty::Kind::Var, it->second});
            if (t.kind == Ty::Kind::Var) {
                if (!function_has_errors) report(l.pos, "cannot infer the type of local variable '" + l.name + "'");
                m_.symbols[l.symbol].type = ExprType::Error;
            } else {
                m_.symbols[l.symbol].type = to_expr(t.kind);
            }
        }
        for (const auto& f : finalizers_) f();
    }

    void check_function(ast::Function& f) {
        const std::size_t errors_before = errors_.size();
        function_ = &f;
        begin_scope();
        ctx_ = Ctx::Body;
        for (ast::Param& p : f.params) p.symbol = declare_var(p.name, p.pos, SymbolKind::Param, to_expr(p.type), false);
        for (ast::Param& r : f.results) r.symbol = declare_var(r.name, r.pos, SymbolKind::Result, to_expr(r.type), false);
        for (ast::LocalVar& l : f.locals)
            l.symbol = declare_var(l.name, l.pos, SymbolKind::Local, l.type ? to_expr(*l.type) : ExprType::Unknown,
                                   !l.type.has_value());

        ctx_ = Ctx::Requires;
        expect_pred(f.requires_clause, "'requires'");
        ctx_ = Ctx::Ensures;
        expect_pred(f.ensures_clause, "'ensures'");
        ctx_ = Ctx::Body;
        if (f.body) check_stmt(*f.body);

        finish(f.locals, errors_before);
    }

    void check_formula(ast::Formula& f) {
        const std::size_t errors_before = errors_.size();
        begin_scope();
        ctx_ = Ctx::Formula;
        for (ast::Param& p : f.params) p.symbol = declare_var(p.name, p.pos, SymbolKind::Param, to_expr(p.type), false);
        expect_pred(f.body, "body of formula '" + f.name + "'");
        finish({}, errors_before);
    }
};

}

Result analyze(ast::Module& module) {
    return Analyzer(module).run();
}

}