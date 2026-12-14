#include "opt/opt.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ir/cfg.hpp"

namespace funny::opt {

namespace {

constexpr std::int64_t kInt32Min = -2147483648ll;
constexpr std::int64_t kInt32Max = 2147483647ll;

bool fits_int32(std::int64_t v) { return v >= kInt32Min && v <= kInt32Max; }

bool is_temp(const std::string& name) {
    return name.size() >= 2 && name[0] == 't' &&
           std::all_of(name.begin() + 1, name.end(), [](char c) { return c >= '0' && c <= '9'; });
}

bool ends_block(const ir::Instr& instr) {
    return std::holds_alternative<ir::Label>(instr) || std::holds_alternative<ir::Goto>(instr) ||
           std::holds_alternative<ir::IfGoto>(instr) || std::holds_alternative<ir::Ret>(instr);
}

struct ConstVal {
    std::int64_t value = 0;
    bool is_bool = false;
};

std::optional<ConstVal> fold_bin(ir::BinOp op, ConstVal a, ConstVal b) {
    switch (op) {
        case ir::BinOp::Add:
            if (fits_int32(a.value + b.value)) return ConstVal{a.value + b.value, false};
            return std::nullopt;
        case ir::BinOp::Sub:
            if (fits_int32(a.value - b.value)) return ConstVal{a.value - b.value, false};
            return std::nullopt;
        case ir::BinOp::Mul:
            if (fits_int32(a.value * b.value)) return ConstVal{a.value * b.value, false};
            return std::nullopt;
        case ir::BinOp::Div:
            if (b.value == 0) return std::nullopt;
            if (a.value == kInt32Min && b.value == -1) return std::nullopt;
            return ConstVal{a.value / b.value, false};
        case ir::BinOp::Eq: return ConstVal{a.value == b.value, true};
        case ir::BinOp::Ne: return ConstVal{a.value != b.value, true};
        case ir::BinOp::Lt: return ConstVal{a.value < b.value, true};
        case ir::BinOp::Le: return ConstVal{a.value <= b.value, true};
        case ir::BinOp::Gt: return ConstVal{a.value > b.value, true};
        case ir::BinOp::Ge: return ConstVal{a.value >= b.value, true};
        case ir::BinOp::And: return ConstVal{(a.value != 0) && (b.value != 0), true};
        case ir::BinOp::Or: return ConstVal{(a.value != 0) || (b.value != 0), true};
    }
    return std::nullopt;
}

bool pass_constants(ir::Function& fn) {
    bool changed = false;
    std::vector<ir::Instr> out;
    out.reserve(fn.instrs.size());

    std::map<std::string, ConstVal> known;

    for (auto& holder : fn.instrs) {
        ir::Instr instr = std::move(holder);

        if (auto* c = std::get_if<ir::Const>(&instr)) {
            known[c->dst] = ConstVal{c->value, c->is_bool};
        } else if (auto* cp = std::get_if<ir::Copy>(&instr)) {
            const auto it = known.find(cp->src);
            if (it != known.end()) known[cp->dst] = it->second;
            else known.erase(cp->dst);
        } else if (auto* b = std::get_if<ir::Bin>(&instr)) {
            const auto la = known.find(b->lhs);
            const auto ra = known.find(b->rhs);
            if (la != known.end() && ra != known.end()) {
                const std::optional<ConstVal> v = fold_bin(b->op, la->second, ra->second);
                if (v) {
                    known[b->dst] = *v;
                    out.push_back(ir::Const{b->dst, v->value, v->is_bool});
                    changed = true;
                    continue;
                }
            }
            known.erase(b->dst);
        } else if (auto* u = std::get_if<ir::Un>(&instr)) {
            const auto it = known.find(u->operand);
            if (it != known.end()) {
                if (u->op == ir::UnOp::Neg && !it->second.is_bool && fits_int32(-it->second.value)) {
                    known[u->dst] = ConstVal{-it->second.value, false};
                    out.push_back(ir::Const{u->dst, -it->second.value, false});
                    changed = true;
                    continue;
                }
                if (u->op == ir::UnOp::Not && it->second.is_bool) {
                    const std::int64_t v = it->second.value ? 0 : 1;
                    known[u->dst] = ConstVal{v, true};
                    out.push_back(ir::Const{u->dst, v, true});
                    changed = true;
                    continue;
                }
            }
            known.erase(u->dst);
        } else if (auto* f = std::get_if<ir::IfGoto>(&instr)) {
            const auto it = known.find(f->cond);
            if (it != known.end()) {
                if (it->second.value != 0) out.push_back(ir::Goto{f->target});

                changed = true;
                known.clear();
                continue;
            }
        } else {

            for (const std::string& d : ir::defs_of(instr)) known.erase(d);
        }

        out.push_back(std::move(instr));
        if (ends_block(out.back())) known.clear();
    }

    fn.instrs = std::move(out);
    return changed;
}

bool pass_simplify(ir::Function& fn) {
    bool changed = false;
    std::vector<ir::Instr> out;
    out.reserve(fn.instrs.size());

    std::map<std::string, std::size_t> last_def;

    auto value_known = [&](const std::string& name, std::int64_t value) {
        const auto it = last_def.find(name);
        if (it == last_def.end()) return false;
        if (const auto* c = std::get_if<ir::Const>(&out[it->second]))
            return !c->is_bool && c->value == value;
        return false;
    };
    auto replace_with = [&](ir::Instr replacement) {
        out.push_back(std::move(replacement));
        changed = true;
    };

    for (auto& holder : fn.instrs) {
        ir::Instr instr = std::move(holder);

        if (auto* b = std::get_if<ir::Bin>(&instr)) {
            const bool cmp = ir::is_comparison(b->op);
            if ((b->op == ir::BinOp::Add || b->op == ir::BinOp::Sub) && value_known(b->rhs, 0)) {
                replace_with(ir::Copy{b->dst, b->lhs});
            } else if (b->op == ir::BinOp::Add && value_known(b->lhs, 0)) {
                replace_with(ir::Copy{b->dst, b->rhs});
            } else if (b->op == ir::BinOp::Mul &&
                       (value_known(b->lhs, 1) || value_known(b->rhs, 1))) {
                replace_with(ir::Copy{b->dst, value_known(b->lhs, 1) ? b->rhs : b->lhs});
            } else if (b->op == ir::BinOp::Mul &&
                       (value_known(b->lhs, 0) || value_known(b->rhs, 0))) {
                replace_with(ir::Const{b->dst, 0, false});
            } else if (b->op == ir::BinOp::Div && value_known(b->rhs, 1)) {
                replace_with(ir::Copy{b->dst, b->lhs});
            } else if (b->lhs == b->rhs) {
                switch (b->op) {
                    case ir::BinOp::Sub: replace_with(ir::Const{b->dst, 0, false}); break;
                    case ir::BinOp::Eq: replace_with(ir::Const{b->dst, 1, true}); break;
                    case ir::BinOp::Ne: replace_with(ir::Const{b->dst, 0, true}); break;
                    case ir::BinOp::Lt: replace_with(ir::Const{b->dst, 0, true}); break;
                    case ir::BinOp::Le: replace_with(ir::Const{b->dst, 1, true}); break;
                    case ir::BinOp::Gt: replace_with(ir::Const{b->dst, 0, true}); break;
                    case ir::BinOp::Ge: replace_with(ir::Const{b->dst, 1, true}); break;
                    default: out.push_back(std::move(instr)); break;
                }
            } else {
                out.push_back(std::move(instr));
            }
            (void)cmp;
        } else if (auto* u = std::get_if<ir::Un>(&instr)) {
            const auto it = last_def.find(u->operand);
            const ir::Un* inner =
                it != last_def.end() ? std::get_if<ir::Un>(&out[it->second]) : nullptr;
            if (inner && inner->op == u->op) {
                replace_with(ir::Copy{u->dst, inner->operand});
            } else {
                out.push_back(std::move(instr));
            }
        } else {
            out.push_back(std::move(instr));
        }

        for (const std::string& d : ir::defs_of(out.back())) last_def[d] = out.size() - 1;
        if (ends_block(out.back())) last_def.clear();
    }

    fn.instrs = std::move(out);
    return changed;
}

bool pass_cse(ir::Function& fn) {
    struct AvailEntry {
        std::string dst;
        std::vector<std::string> operands;
    };

    bool changed = false;
    std::vector<ir::Instr> out;
    out.reserve(fn.instrs.size());
    std::map<std::string, AvailEntry> available;

    auto cse_key = [](const ir::Instr& instr, std::vector<std::string>& operands) -> std::string {
        if (const auto* b = std::get_if<ir::Bin>(&instr)) {
            if (b->op == ir::BinOp::Div) return {};
            std::string l = b->lhs, r = b->rhs;
            const bool commutative = b->op == ir::BinOp::Add || b->op == ir::BinOp::Mul ||
                                     b->op == ir::BinOp::Eq || b->op == ir::BinOp::Ne;
            if (commutative && l > r) std::swap(l, r);
            operands = {l, r};
            return std::string("bin ") + ir::to_symbol(b->op) + " (" + l + ") (" + r + ")";
        }
        if (const auto* u = std::get_if<ir::Un>(&instr)) {
            operands = {u->operand};
            return std::string("un ") + ir::to_symbol(u->op) + " (" + u->operand + ")";
        }
        return {};
    };

    auto kill = [&](const std::string& def) {
        for (auto it = available.begin(); it != available.end();) {
            const bool uses_def = std::find(it->second.operands.begin(), it->second.operands.end(),
                                            def) != it->second.operands.end();
            if (uses_def || it->second.dst == def) it = available.erase(it);
            else ++it;
        }
    };

    for (auto& holder : fn.instrs) {
        ir::Instr instr = std::move(holder);

        if (std::holds_alternative<ir::Call>(instr) || std::holds_alternative<ir::Load>(instr) ||
            std::holds_alternative<ir::Update>(instr) || ends_block(instr)) {

            out.push_back(std::move(instr));
            available.clear();
            continue;
        }

        std::vector<std::string> operands;
        const std::string key = cse_key(instr, operands);
        if (!key.empty()) {
            const auto it = available.find(key);
            const std::string dst = ir::defs_of(instr).front();
            if (it != available.end() && it->second.dst != dst) {
                out.push_back(ir::Copy{dst, it->second.dst});
                changed = true;
                continue;
            }
            out.push_back(std::move(instr));
            available[key] = AvailEntry{dst, operands};
            continue;
        }

        out.push_back(std::move(instr));
        for (const std::string& d : ir::defs_of(out.back())) kill(d);
    }

    fn.instrs = std::move(out);
    return changed;
}

bool pass_dce(ir::Function& fn) {
    const ir::Cfg cfg = ir::build_cfg(fn);
    const ir::Liveness live = ir::compute_liveness(fn, cfg);

    std::vector<bool> removed(fn.instrs.size(), false);
    bool changed = false;

    for (const ir::Cfg::Block& b : cfg.blocks) {
        std::set<std::string> used_after = live.out[static_cast<std::size_t>(b.id)];
        for (int i = b.end - 1; i >= b.begin; --i) {
            const std::size_t idx = static_cast<std::size_t>(i);
            const ir::Instr& instr = fn.instrs[idx];
            const std::vector<std::string> defs = ir::defs_of(instr);
            bool removable = !defs.empty() && ir::is_pure(instr);
            for (const std::string& d : defs)
                if (used_after.count(d)) removable = false;
            if (removable) {
                removed[idx] = true;
                changed = true;
                continue;
            }
            for (const std::string& d : defs) used_after.erase(d);
            for (const std::string& u : ir::uses_of(instr)) used_after.insert(u);
        }
    }

    if (!changed) return false;

    std::vector<ir::Instr> out;
    out.reserve(fn.instrs.size());
    for (std::size_t i = 0; i < fn.instrs.size(); ++i)
        if (!removed[i]) out.push_back(std::move(fn.instrs[i]));
    fn.instrs = std::move(out);
    return changed;
}

bool remove_unreachable(ir::Function& fn) {
    const ir::Cfg cfg = ir::build_cfg(fn);
    if (cfg.blocks.empty()) return false;

    std::vector<bool> reachable(cfg.blocks.size(), false);
    std::vector<int> stack{0};
    reachable[0] = true;
    while (!stack.empty()) {
        const int b = stack.back();
        stack.pop_back();
        for (int s : cfg.blocks[static_cast<std::size_t>(b)].succs)
            if (!reachable[static_cast<std::size_t>(s)]) {
                reachable[static_cast<std::size_t>(s)] = true;
                stack.push_back(s);
            }
    }

    bool any_unreachable = false;
    for (std::size_t b = 0; b < cfg.blocks.size(); ++b)
        if (!reachable[b]) any_unreachable = true;
    if (!any_unreachable) return false;

    std::vector<ir::Instr> out;
    out.reserve(fn.instrs.size());
    for (std::size_t b = 0; b < cfg.blocks.size(); ++b) {
        if (!reachable[b]) continue;
        for (int i = cfg.blocks[b].begin; i < cfg.blocks[b].end; ++i)
            out.push_back(std::move(fn.instrs[static_cast<std::size_t>(i)]));
    }
    fn.instrs = std::move(out);
    return true;
}

}

FunctionMetrics measure(const ir::Function& fn) {
    FunctionMetrics m;
    std::set<std::string> temps;
    for (const ir::Instr& instr : fn.instrs) {
        if (!std::holds_alternative<ir::Label>(instr)) ++m.instrs;
        for (const std::string& d : ir::defs_of(instr))
            if (is_temp(d)) temps.insert(d);
    }
    m.temps = temps.size();
    m.blocks = ir::build_cfg(fn).blocks.size();
    return m;
}

void optimize(ir::Function& fn, const Flags& flags) {
    for (int iter = 0; iter < 16; ++iter) {
        bool changed = false;
        if (flags.constants) changed |= pass_constants(fn);
        if (flags.simplify) changed |= pass_simplify(fn);
        if (flags.cse) changed |= pass_cse(fn);
        if (flags.dce) changed |= pass_dce(fn);
        if (flags.constants) changed |= remove_unreachable(fn);
        if (!changed) break;
    }
    ir::canonicalize(fn.instrs);
}

}
