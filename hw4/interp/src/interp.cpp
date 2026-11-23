#include "interp/interp.hpp"

#include <unordered_map>

namespace funny::interp {

namespace {

std::int64_t wrap32(std::int64_t v) {
    std::uint64_t u = static_cast<std::uint64_t>(v) & 0xFFFFFFFFull;
    if (u >= 0x80000000ull) return static_cast<std::int64_t>(u) - 0x100000000ll;
    return static_cast<std::int64_t>(u);
}

struct Machine {
    const ir::Module& module;
    std::uint64_t steps_left;
    std::size_t depth_left;
    std::string error;

    bool tick() {
        if (steps_left == 0) {
            error = "runtime error: step limit exceeded";
            return false;
        }
        --steps_left;
        return true;
    }

    RunResult call(const ir::Function& fn, const std::vector<Value>& args) {
        if (args.size() != fn.params.size())
            return RunResult::failure("runtime error: arity mismatch in call to '" + fn.name + "'");
        if (depth_left == 0) return RunResult::failure("runtime error: call depth exceeded");

        std::unordered_map<std::string, Value> env;
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            const ir::VarDecl& p = fn.params[i];
            const Value& a = args[i];
            if ((p.kind == ir::ValueKind::Array) != a.is_array())
                return RunResult::failure("runtime error: argument kind mismatch for '" + p.name +
                                          "' of '" + fn.name + "'");
            env[p.name] = a;
        }

        std::unordered_map<std::string, std::size_t> labels;
        for (std::size_t i = 0; i < fn.instrs.size(); ++i)
            if (const auto* l = std::get_if<ir::Label>(&fn.instrs[i])) labels[l->name] = i;

        auto read = [&](const std::string& name, Value& out) -> bool {
            const auto it = env.find(name);
            if (it == env.end()) {
                error = "runtime error: read of undefined value '" + name + "' in '" + fn.name + "'";
                return false;
            }
            out = it->second;
            return true;
        };
        auto read_int = [&](const std::string& name, std::int64_t& out) -> bool {
            Value v;
            if (!read(name, v)) return false;
            if (!v.is_int()) {
                error = "runtime error: expected int value in '" + name + "'";
                return false;
            }
            out = v.int_value;
            return true;
        };
        auto read_array = [&](const std::string& name,
                              std::shared_ptr<std::vector<std::int32_t>>& out) -> bool {
            Value v;
            if (!read(name, v)) return false;
            if (!v.is_array()) {
                error = "runtime error: expected array value in '" + name + "'";
                return false;
            }
            out = v.array;
            return true;
        };

        std::vector<Value> rets;
        std::size_t pc = 0;
        while (pc < fn.instrs.size()) {
            if (!tick()) return RunResult::failure(error);
            const ir::Instr& instr = fn.instrs[pc];

            bool ok = true;
            bool returned = false;
            std::size_t next = pc + 1;

            std::visit(
                funny::ast::Overloaded{
                    [&](const ir::Label&) {},
                    [&](const ir::Const& i) {
                        env[i.dst] = i.is_bool ? Value::make_int(i.value ? 1 : 0)
                                               : Value::make_int(wrap32(i.value));
                    },
                    [&](const ir::Copy& i) {
                        Value v;
                        if (!read(i.src, v)) ok = false;
                        else env[i.dst] = v;
                    },
                    [&](const ir::Bin& i) {
                        std::int64_t a = 0, b = 0;
                        if (!read_int(i.lhs, a) || !read_int(i.rhs, b)) {
                            ok = false;
                            return;
                        }
                        std::int64_t r = 0;
                        switch (i.op) {
                            case ir::BinOp::Add: r = wrap32(a + b); break;
                            case ir::BinOp::Sub: r = wrap32(a - b); break;
                            case ir::BinOp::Mul: r = wrap32(a * b); break;
                            case ir::BinOp::Div:
                                if (b == 0) {
                                    error = "runtime error: division by zero";
                                    ok = false;
                                    return;
                                }
                                r = wrap32(a / b);
                                break;
                            case ir::BinOp::Eq: r = a == b; break;
                            case ir::BinOp::Ne: r = a != b; break;
                            case ir::BinOp::Lt: r = a < b; break;
                            case ir::BinOp::Le: r = a <= b; break;
                            case ir::BinOp::Gt: r = a > b; break;
                            case ir::BinOp::Ge: r = a >= b; break;
                            case ir::BinOp::And: r = (a != 0) && (b != 0); break;
                            case ir::BinOp::Or: r = (a != 0) || (b != 0); break;
                        }
                        env[i.dst] = Value::make_int(r);
                    },
                    [&](const ir::Un& i) {
                        std::int64_t a = 0;
                        if (!read_int(i.operand, a)) {
                            ok = false;
                            return;
                        }
                        env[i.dst] =
                            Value::make_int(i.op == ir::UnOp::Neg ? wrap32(-a) : (a == 0 ? 1 : 0));
                    },
                    [&](const ir::Load& i) {
                        std::shared_ptr<std::vector<std::int32_t>> arr;
                        std::int64_t idx = 0;
                        if (!read_array(i.base, arr) || !read_int(i.index, idx)) {
                            ok = false;
                            return;
                        }
                        if (idx < 0 || static_cast<std::uint64_t>(idx) >= arr->size()) {
                            error = "runtime error: array index out of bounds";
                            ok = false;
                            return;
                        }
                        env[i.dst] = Value::make_int((*arr)[static_cast<std::size_t>(idx)]);
                    },
                    [&](const ir::Update& i) {
                        std::shared_ptr<std::vector<std::int32_t>> arr;
                        std::int64_t idx = 0, val = 0;
                        if (!read_array(i.base, arr) || !read_int(i.index, idx) ||
                            !read_int(i.value, val)) {
                            ok = false;
                            return;
                        }
                        if (idx < 0 || static_cast<std::uint64_t>(idx) >= arr->size()) {
                            error = "runtime error: array index out of bounds";
                            ok = false;
                            return;
                        }
                        auto fresh = std::make_shared<std::vector<std::int32_t>>(*arr);
                        (*fresh)[static_cast<std::size_t>(idx)] = static_cast<std::int32_t>(val);
                        env[i.dst] = Value::make_array(std::move(*fresh));
                    },
                    [&](const ir::Goto& i) {
                        const auto it = labels.find(i.target);
                        if (it == labels.end()) {
                            error = "runtime error: unknown label '" + i.target + "'";
                            ok = false;
                            return;
                        }
                        next = it->second + 1;
                    },
                    [&](const ir::IfGoto& i) {
                        std::int64_t c = 0;
                        if (!read_int(i.cond, c)) {
                            ok = false;
                            return;
                        }
                        if (c != 0) {
                            const auto it = labels.find(i.target);
                            if (it == labels.end()) {
                                error = "runtime error: unknown label '" + i.target + "'";
                                ok = false;
                                return;
                            }
                            next = it->second + 1;
                        }
                    },
                    [&](const ir::Call& i) {
                        std::vector<Value> call_args;
                        for (const std::string& a : i.args) {
                            Value v;
                            if (!read(a, v)) {
                                ok = false;
                                return;
                            }
                            call_args.push_back(v);
                        }
                        if (i.callee == "length") {
                            if (call_args.size() != 1 || !call_args[0].is_array() ||
                                i.dsts.size() != 1) {
                                error = "runtime error: bad call of 'length'";
                                ok = false;
                                return;
                            }
                            env[i.dsts[0]] =
                                Value::make_int(static_cast<std::int64_t>(call_args[0].array->size()));
                            return;
                        }
                        const ir::Function* callee = module.find(i.callee);
                        if (!callee) {
                            error = "runtime error: unknown function '" + i.callee + "'";
                            ok = false;
                            return;
                        }
                        --depth_left;
                        RunResult sub = call(*callee, call_args);
                        ++depth_left;
                        if (!sub.ok) {
                            error = sub.error;
                            ok = false;
                            return;
                        }
                        if (sub.results.size() != i.dsts.size()) {
                            error =
                                "runtime error: result count mismatch in call to '" + i.callee + "'";
                            ok = false;
                            return;
                        }
                        for (std::size_t k = 0; k < i.dsts.size(); ++k)
                            env[i.dsts[k]] = sub.results[k];
                    },
                    [&](const ir::Ret& i) {
                        for (const std::string& v : i.values) {
                            Value out;
                            if (!read(v, out)) {
                                ok = false;
                                return;
                            }
                            rets.push_back(out);
                        }
                        if (rets.size() != fn.results.size()) {
                            error = "runtime error: return arity mismatch in '" + fn.name + "'";
                            ok = false;
                            return;
                        }
                        returned = true;
                    },
                },
                instr);

            if (!ok) return RunResult::failure(error);
            if (returned) return RunResult::success(std::move(rets));
            pc = next;
        }

        return RunResult::failure("runtime error: function '" + fn.name + "' ended without return");
    }
};

}

Value Value::make_int(std::int64_t v) {
    Value out;
    out.kind = Kind::Int;
    out.int_value = wrap32(v);
    return out;
}

Value Value::make_array(std::vector<std::int32_t> elements) {
    Value out;
    out.kind = Kind::Array;
    out.array = std::make_shared<std::vector<std::int32_t>>(std::move(elements));
    return out;
}

RunResult RunResult::success(std::vector<Value> results) {
    RunResult r;
    r.ok = true;
    r.results = std::move(results);
    return r;
}

RunResult RunResult::failure(std::string error) {
    RunResult r;
    r.ok = false;
    r.error = std::move(error);
    return r;
}

RunResult run(const ir::Module& module, const std::string& function, const std::vector<Value>& args,
              std::uint64_t max_steps, std::size_t max_depth) {
    const ir::Function* fn = module.find(function);
    if (!fn) return RunResult::failure("runtime error: unknown function '" + function + "'");
    Machine m{module, max_steps, max_depth, {}};
    return m.call(*fn, args);
}

}
