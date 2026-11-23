#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "interp/interp.hpp"
#include "ir/cfg.hpp"
#include "ir/ir.hpp"
#include "ir/print.hpp"
#include "lexer/lexer.hpp"
#include "opt/opt.hpp"
#include "parser/parser.hpp"
#include "regalloc/regalloc.hpp"
#include "sema/sema.hpp"
#include "token/tokentable.hpp"

namespace {

bool read_file(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool write_file(const std::string& path, const std::string& content) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f << content;
    return bool(f);
}

void usage() {
    std::cerr << "usage: main_ir <dfa-file> <source-file> [options]\n"
              << "options:\n"
              << "  --no-opt             disable all optimizations (enabled by default)\n"
              << "  --opt=<list>         enable only listed passes: const,simplify,cse,dce\n"
              << "  --no-ir-before       do not print IR before optimizations\n"
              << "  --no-ir-after        do not print IR after optimizations\n"
              << "  --metrics            print instruction/temp/block metrics before/after\n"
              << "  --cfg                print CFG (text) after optimizations\n"
              << "  --cfg-dot=<file>     write CFG in DOT format\n"
              << "  --liveness           print live in/out sets per block\n"
              << "  --igraph             print interference graph (text)\n"
              << "  --igraph-dot=<file>  write interference graph with coloring in DOT\n"
              << "  --coloring           print greedy register coloring\n"
              << "  --run <func> <args>  run function before and after optimizations and\n"
              << "                       compare results; args: 5 or 1,2,3 or [] for arrays\n";
}

std::string format_value(const funny::interp::Value& v) {
    std::ostringstream out;
    if (v.is_array()) {
        out << "[";
        for (std::size_t i = 0; i < v.array->size(); ++i) {
            if (i) out << ", ";
            out << (*v.array)[i];
        }
        out << "]";
    } else {
        out << v.int_value;
    }
    return out.str();
}

std::string format_result(const funny::interp::RunResult& r) {
    if (!r.ok) return "error(" + r.error + ")";
    std::ostringstream out;
    out << "ok(";
    for (std::size_t i = 0; i < r.results.size(); ++i) {
        if (i) out << ", ";
        out << format_value(r.results[i]);
    }
    out << ")";
    return out.str();
}

bool parse_int(const std::string& text, long long& out) {
    try {
        std::size_t used = 0;
        out = std::stoll(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

std::vector<funny::interp::Value> parse_args(const funny::ir::Function& fn,
                                             const std::vector<std::string>& raw) {
    std::vector<funny::interp::Value> args;
    if (raw.size() != fn.params.size()) {
        std::cerr << "error: function '" << fn.name << "' expects " << fn.params.size()
                  << " argument(s), got " << raw.size() << "\n";
        return args;
    }
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (fn.params[i].kind == funny::ir::ValueKind::Array) {
            std::vector<std::int32_t> elements;
            std::string token;
            std::istringstream stream(raw[i]);
            std::vector<std::string> parts;
            while (std::getline(stream, token, ',')) parts.push_back(token);
            if (raw[i] == "[]") parts.clear();
            bool ok = true;
            for (const std::string& p : parts) {
                long long v = 0;
                if (!parse_int(p, v)) {
                    ok = false;
                    break;
                }
                elements.push_back(static_cast<std::int32_t>(v));
            }
            if (!ok) {
                std::cerr << "error: cannot parse array argument '" << raw[i] << "'\n";
                return {};
            }
            args.push_back(funny::interp::Value::make_array(std::move(elements)));
        } else {
            long long v = 0;
            if (!parse_int(raw[i], v)) {
                std::cerr << "error: cannot parse integer argument '" << raw[i] << "'\n";
                return {};
            }
            args.push_back(funny::interp::Value::make_int(v));
        }
    }
    return args;
}

}  // namespace

int main(int argc, char** argv) {
    using namespace funny;

    std::string dfa_path, source_path;
    opt::Flags opt_flags;
    bool print_ir_before = true;
    bool print_ir_after = true;
    bool print_metrics = false;
    bool print_cfg = false;
    bool print_liveness = false;
    bool print_igraph = false;
    bool print_coloring = false;
    std::string cfg_dot_path, igraph_dot_path;
    std::string run_function;
    std::vector<std::string> run_args;
    bool opts_enabled = true;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--no-opt") opts_enabled = false;
        else if (a.rfind("--opt=", 0) == 0) {
            opts_enabled = true;
            opt_flags = {};
            std::string list = a.substr(6);
            std::string token;
            std::istringstream stream(list);
            while (std::getline(stream, token, ',')) {
                if (token == "const") opt_flags.constants = true;
                else if (token == "simplify") opt_flags.simplify = true;
                else if (token == "cse") opt_flags.cse = true;
                else if (token == "dce") opt_flags.dce = true;
                else {
                    std::cerr << "error: unknown pass '" << token << "'\n";
                    return 2;
                }
            }
        } else if (a == "--no-ir-before") print_ir_before = false;
        else if (a == "--no-ir-after") print_ir_after = false;
        else if (a == "--metrics") print_metrics = true;
        else if (a == "--cfg") print_cfg = true;
        else if (a.rfind("--cfg-dot=", 0) == 0) cfg_dot_path = a.substr(10);
        else if (a == "--liveness") print_liveness = true;
        else if (a == "--igraph") print_igraph = true;
        else if (a.rfind("--igraph-dot=", 0) == 0) igraph_dot_path = a.substr(13);
        else if (a == "--coloring") print_coloring = true;
        else if (a == "--run") {
            if (i + 1 >= argc) {
                usage();
                return 2;
            }
            run_function = argv[++i];
            while (i + 1 < argc && argv[i + 1][0] != '-') run_args.push_back(argv[++i]);
        } else if (dfa_path.empty()) dfa_path = a;
        else if (source_path.empty()) source_path = a;
        else {
            usage();
            return 2;
        }
    }
    if (dfa_path.empty() || source_path.empty()) {
        usage();
        return 2;
    }

    std::string dfa_text, source;
    if (!read_file(dfa_path, dfa_text)) {
        std::cerr << "error: cannot read " << dfa_path << "\n";
        return 2;
    }
    if (!read_file(source_path, source)) {
        std::cerr << "error: cannot read " << source_path << "\n";
        return 2;
    }

    try {
        const lexer::Lexer lexer = lexer::Lexer::from_text(dfa_text);
        const token::TokenTable table = token::TokenTable::from_rules(lexer.dfa().rules());
        const parser::Parser parser(table);

        const lexer::LexResult lexed = lexer.tokenize(source);
        if (!lexed.ok()) {
            const auto& e = *lexed.error;
            std::cerr << source_path << ":" << e.line << ":" << e.column << ": error: " << e.message << "\n";
            return 1;
        }
        parser::ParseResult parsed = parser.parse(lexed.tokens);
        for (const auto& d : parsed.errors)
            std::cerr << source_path << ":" << d.line << ":" << d.column << ": error: " << d.message << "\n";
        if (!parsed.ok()) return 1;

        const sema::Result checked = sema::analyze(*parsed.module);
        for (const auto& d : checked.errors)
            std::cerr << source_path << ":" << d.line << ":" << d.column << ": error: " << d.message << "\n";
        if (!checked.ok()) return 1;

        ir::Module ir = ir::lower(*parsed.module);

        // Значения аргументов --run проверяются по сигнатуре до оптимизаций.
        std::vector<interp::Value> run_values;
        if (!run_function.empty()) {
            const ir::Function* fn = ir.find(run_function);
            if (!fn) {
                std::cerr << "error: unknown function '" << run_function << "'\n";
                return 2;
            }
            run_values = parse_args(*fn, run_args);
            if (run_values.size() != fn->params.size()) return 2;
        }

        interp::RunResult before;
        if (!run_function.empty()) {
            before = interp::run(ir, run_function, run_values);
            std::cout << "before: " << format_result(before) << "\n";
        }

        if (print_ir_before && opts_enabled) {
            std::cout << "; ==== IR before optimizations ====\n" << ir::to_string(ir) << "\n";
        }

        std::vector<opt::FunctionMetrics> metrics_before;
        if (print_metrics)
            for (const auto& f : ir.functions) metrics_before.push_back(opt::measure(f));

        if (opts_enabled)
            for (auto& f : ir.functions) opt::optimize(f, opt_flags);

        if (!run_function.empty()) {
            interp::RunResult after = interp::run(ir, run_function, run_values);
            std::cout << "after:  " << format_result(after) << "\n";
            // Строгое сравнение результатов: наблюдаемый исход должен совпадать.
            bool equal = before.ok == after.ok && before.error == after.error &&
                         before.results.size() == after.results.size();
            if (equal)
                for (std::size_t i = 0; i < before.results.size() && equal; ++i) {
                    const auto& x = before.results[i];
                    const auto& y = after.results[i];
                    if (x.kind != y.kind) equal = false;
                    else if (x.is_int() && x.int_value != y.int_value) equal = false;
                    else if (x.is_array() && *x.array != *y.array) equal = false;
                }
            std::cout << "match:  " << (equal ? "yes" : "NO") << "\n";
            if (!equal) return 3;
        }

        if (opts_enabled ? print_ir_after : print_ir_before) {
            std::cout << "; ==== IR after optimizations ====\n" << ir::to_string(ir) << "\n";
        }

        if (print_metrics) {
            std::cout << "; ==== metrics (before -> after) ====\n";
            for (std::size_t i = 0; i < ir.functions.size(); ++i) {
                const opt::FunctionMetrics a =
                    metrics_before.empty() ? opt::measure(ir.functions[i]) : metrics_before[i];
                const opt::FunctionMetrics b = opt::measure(ir.functions[i]);
                const ir::Cfg cfg = ir::build_cfg(ir.functions[i]);
                const ir::Liveness live = ir::compute_liveness(ir.functions[i], cfg);
                const regalloc::Interference graph =
                    regalloc::build_interference(ir.functions[i], cfg, live);
                const regalloc::Coloring coloring = regalloc::greedy_color(graph);
                std::cout << "  " << ir.functions[i].name << ": instrs " << a.instrs << " -> "
                          << b.instrs << ", temps " << a.temps << " -> " << b.temps << ", blocks "
                          << a.blocks << " -> " << b.blocks
                          << ", colors " << coloring.num_colors << "\n";
            }
        }

        for (const auto& fn : ir.functions) {
            const ir::Cfg cfg = ir::build_cfg(fn);
            if (print_cfg) std::cout << ir::cfg_to_text(fn, cfg) << "\n";
            if (print_liveness) {
                const ir::Liveness live = ir::compute_liveness(fn, cfg);
                std::cout << ir::liveness_to_text(fn, cfg, live) << "\n";
            }
            if (print_igraph || print_coloring || !igraph_dot_path.empty()) {
                const ir::Liveness live = ir::compute_liveness(fn, cfg);
                const regalloc::Interference graph = regalloc::build_interference(fn, cfg, live);
                const regalloc::Coloring coloring = regalloc::greedy_color(graph);
                if (print_igraph) std::cout << regalloc::interference_to_text(graph) << "\n";
                if (print_coloring) std::cout << regalloc::coloring_to_text(coloring) << "\n";
                if (!igraph_dot_path.empty()) {
                    const std::string name =
                        igraph_dot_path + "." + fn.name + ".dot";
                    if (!write_file(name, regalloc::interference_to_dot(graph, coloring))) {
                        std::cerr << "error: cannot write " << name << "\n";
                        return 2;
                    }
                    std::cout << "; interference dot written to " << name << "\n";
                }
            }
            if (!cfg_dot_path.empty()) {
                const std::string name = cfg_dot_path + "." + fn.name + ".dot";
                if (!write_file(name, ir::cfg_to_dot(fn, cfg))) {
                    std::cerr << "error: cannot write " << name << "\n";
                    return 2;
                }
                std::cout << "; cfg dot written to " << name << "\n";
            }
        }

        return 0;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 2;
    }
}
