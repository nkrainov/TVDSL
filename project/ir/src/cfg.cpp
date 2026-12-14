#include "ir/cfg.hpp"

#include <map>
#include <sstream>

#include "ir/print.hpp"

namespace funny::ir {

namespace {

bool is_jump(const Instr& instr) {
    return std::holds_alternative<Goto>(instr) || std::holds_alternative<IfGoto>(instr) ||
           std::holds_alternative<Ret>(instr);
}

}

Cfg build_cfg(const Function& fn) {
    Cfg cfg;
    const std::vector<Instr>& is = fn.instrs;

    std::vector<bool> leader(is.size(), false);
    if (!is.empty()) leader[0] = true;
    std::map<std::string, int> label_at;
    for (std::size_t i = 0; i < is.size(); ++i) {
        if (const auto* l = std::get_if<Label>(&is[i])) label_at[l->name] = static_cast<int>(i);
    }
    for (std::size_t i = 0; i < is.size(); ++i) {
        std::string target;
        if (const auto* g = std::get_if<Goto>(&is[i])) target = g->target;
        else if (const auto* f = std::get_if<IfGoto>(&is[i])) target = f->target;
        if (!target.empty()) {
            const auto it = label_at.find(target);
            if (it != label_at.end()) leader[static_cast<std::size_t>(it->second)] = true;
        }
        if (is_jump(is[i]) && i + 1 < is.size()) {

            const bool if_goto_pair = std::holds_alternative<IfGoto>(is[i]) &&
                                      std::holds_alternative<Goto>(is[i + 1]);
            if (!if_goto_pair) leader[i + 1] = true;
        }
    }

    std::map<std::string, int> label_block;
    for (std::size_t i = 0; i < is.size();) {
        if (!leader[i]) {
            ++i;
            continue;
        }
        Cfg::Block b;
        b.begin = static_cast<int>(i);
        b.id = static_cast<int>(cfg.blocks.size());
        if (const auto* l = std::get_if<Label>(&is[i])) b.label = l->name;
        std::size_t j = i + 1;
        while (j < is.size() && !leader[j]) ++j;
        b.end = static_cast<int>(j);
        for (int k = b.begin; k < b.end; ++k)
            if (const auto* l = std::get_if<Label>(&is[static_cast<std::size_t>(k)]))
                label_block[l->name] = b.id;
        cfg.blocks.push_back(std::move(b));
        i = j;
    }

    for (std::size_t bi = 0; bi < cfg.blocks.size(); ++bi) {
        Cfg::Block& b = cfg.blocks[bi];
        if (b.begin >= b.end) continue;
        const Instr& last = is[static_cast<std::size_t>(b.end - 1)];
        auto add_edge = [&](int succ) {
            if (succ < 0 || succ >= static_cast<int>(cfg.blocks.size())) return;
            b.succs.push_back(succ);
            cfg.blocks[static_cast<std::size_t>(succ)].preds.push_back(static_cast<int>(bi));
        };
        auto block_with_label = [&](const std::string& name) {
            const auto it = label_block.find(name);
            return it == label_block.end() ? -1 : it->second;
        };
        bool handled = false;
        if (const auto* g = std::get_if<Goto>(&last)) {

            if (b.end - 2 >= b.begin) {
                const Instr& prev = is[static_cast<std::size_t>(b.end - 2)];
                if (const auto* f = std::get_if<IfGoto>(&prev)) {
                    add_edge(block_with_label(f->target));
                    add_edge(block_with_label(g->target));
                    handled = true;
                }
            }
            if (!handled) add_edge(block_with_label(g->target));
        } else if (const auto* f = std::get_if<IfGoto>(&last)) {
            add_edge(block_with_label(f->target));
            add_edge(b.id + 1);
        } else if (std::holds_alternative<Ret>(last)) {

        } else {
            add_edge(b.id + 1);
        }
        (void)handled;
    }

    return cfg;
}

Liveness compute_liveness(const Function& fn, const Cfg& cfg) {
    const std::size_t n = cfg.blocks.size();
    Liveness live;
    live.use.assign(n, {});
    live.def.assign(n, {});
    live.in.assign(n, {});
    live.out.assign(n, {});

    for (std::size_t b = 0; b < n; ++b) {
        for (int i = cfg.blocks[b].begin; i < cfg.blocks[b].end; ++i) {
            const Instr& instr = fn.instrs[static_cast<std::size_t>(i)];
            for (const std::string& u : uses_of(instr))
                if (!live.def[b].count(u)) live.use[b].insert(u);
            for (const std::string& d : defs_of(instr)) live.def[b].insert(d);
        }
    }

    bool changed = true;
    while (changed) {
        changed = false;
        for (std::size_t k = n; k-- > 0;) {
            std::set<std::string> out;
            for (int s : cfg.blocks[k].succs) {
                for (const std::string& v : live.in[static_cast<std::size_t>(s)]) out.insert(v);
            }
            std::set<std::string> in = live.use[k];
            for (const std::string& v : out)
                if (!live.def[k].count(v)) in.insert(v);
            if (out != live.out[k] || in != live.in[k]) {
                live.out[k] = std::move(out);
                live.in[k] = std::move(in);
                changed = true;
            }
        }
    }
    return live;
}

namespace {

std::string block_header(const Cfg::Block& b) {
    std::ostringstream out;
    out << "B" << b.id;
    if (!b.label.empty()) out << " [" << b.label << "]";
    return out.str();
}

std::string join(const std::vector<int>& ids) {
    std::ostringstream out;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (i) out << ", ";
        out << "B" << ids[i];
    }
    return out.str();
}

}

std::string cfg_to_text(const Function& fn, const Cfg& cfg) {
    std::ostringstream out;
    out << "cfg for " << fn.name << ": " << cfg.blocks.size() << " block(s)\n";
    for (const Cfg::Block& b : cfg.blocks) {
        out << block_header(b) << ":";
        if (!b.preds.empty()) out << "  preds = " << join(b.preds);
        if (!b.succs.empty()) out << "  succs = " << join(b.succs);
        out << "\n";
        for (int i = b.begin; i < b.end; ++i) out << to_string(fn.instrs[static_cast<std::size_t>(i)]) << "\n";
    }
    return out.str();
}

std::string cfg_to_dot(const Function& fn, const Cfg& cfg) {
    std::ostringstream out;
    out << "digraph cfg_" << fn.name << " {\n  node [shape=box fontname=monospace];\n";
    for (const Cfg::Block& b : cfg.blocks) {
        std::string body;
        for (int i = b.begin; i < b.end; ++i) {
            std::string line = to_string(fn.instrs[static_cast<std::size_t>(i)]);
            for (char& c : line)
                if (c == '"' || c == '<' || c == '>') c = '\'';
            body += line + "\\l";
        }
        out << "  B" << b.id << " [label=\"" << block_header(b) << "\\n" << body << "\"];\n";
    }
    for (const Cfg::Block& b : cfg.blocks) {
        const Instr& last = fn.instrs[static_cast<std::size_t>(b.end - 1)];
        const bool branch = std::holds_alternative<IfGoto>(last);
        for (std::size_t k = 0; k < b.succs.size(); ++k) {
            out << "  B" << b.id << " -> B" << b.succs[k];
            if (branch) out << " [label=\"" << (k == 0 ? "true" : "false") << "\"]";
            out << ";\n";
        }
    }
    out << "}\n";
    return out.str();
}

std::string liveness_to_text(const Function& fn, const Cfg& cfg, const Liveness& live) {
    std::ostringstream out;
    out << "liveness for " << fn.name << ":\n";
    auto set_str = [](const std::set<std::string>& s) {
        std::ostringstream o;
        o << "{";
        bool first = true;
        for (const std::string& v : s) {
            if (!first) o << ", ";
            first = false;
            o << v;
        }
        o << "}";
        return o.str();
    };
    for (std::size_t b = 0; b < cfg.blocks.size(); ++b) {
        out << "  " << block_header(cfg.blocks[b]) << ": in = " << set_str(live.in[b])
            << ", out = " << set_str(live.out[b]) << "\n";
    }
    (void)fn;
    return out.str();
}

}
