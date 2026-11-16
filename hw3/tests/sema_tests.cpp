#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "ast/ast.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "sema/sema.hpp"
#include "sema_cases.hpp"
#include "token/tokentable.hpp"

using namespace funny;
using namespace funny::sema_tests;

namespace {

int failures = 0;
bool verbose = false;

void fail(const std::string& name, const std::string& details) {
    ++failures;
    std::cout << "FAIL " << name << "\n" << details << "\n";
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

struct Run {
    std::unique_ptr<ast::Module> module;
    std::vector<std::string> errors;
    bool parsed = false;
};

Run run(const std::string& dfa_text, const std::string& source) {
    Run out;
    const lexer::Lexer lexer = lexer::Lexer::from_text(dfa_text);
    const token::TokenTable table = token::TokenTable::from_rules(lexer.dfa().rules());
    const parser::Parser parser(table);

    const lexer::LexResult lexed = lexer.tokenize(source);
    if (!lexed.ok()) {
        out.errors.push_back("lex error");
        return out;
    }
    parser::ParseResult parsed = parser.parse(lexed.tokens);
    if (!parsed.ok()) {
        for (const auto& e : parsed.errors) out.errors.push_back("parse: " + parser::to_string(e));
        return out;
    }
    out.parsed = true;

    const sema::Result checked = sema::analyze(*parsed.module);
    for (const auto& d : checked.errors) out.errors.push_back(sema::to_string(d));
    out.module = std::move(parsed.module);
    return out;
}

std::string join(const std::vector<std::string>& lines) {
    std::string s;
    for (const std::string& l : lines) s += "  " + l + "\n";
    if (s.empty()) s = "  (no errors)\n";
    return s;
}

void check_inference(const Run& r, const std::string& fn, const std::string& local, ast::ExprType expected) {
    for (const ast::Definition& d : r.module->definitions) {
        const auto* f = std::get_if<ast::Function>(&d);
        if (!f || f->name != fn) continue;
        for (const ast::LocalVar& l : f->locals) {
            if (l.name != local) continue;
            const ast::ExprType got = r.module->symbols[static_cast<std::size_t>(l.symbol)].type;
            if (got != expected)
                fail("inference " + fn + "." + local,
                     "expected " + std::string(ast::to_string(expected)) + ", got " +
                         std::string(ast::to_string(got)));
            else if (verbose)
                std::cout << "ok   inference " << fn << "." << local << "\n";
            return;
        }
        fail("inference " + fn + "." + local, "local not found");
        return;
    }
    fail("inference " + fn + "." + local, "function not found");
}

void run_positive(const std::string& dfa_text, const PosCase& c) {
    Run r = run(dfa_text, c.source);
    if (!r.parsed) return fail(c.name, "unexpected parse/lex errors:\n" + join(r.errors));
    if (!r.errors.empty()) return fail(c.name, "unexpected semantic errors:\n" + join(r.errors));
    if (!r.module->analyzed) return fail(c.name, "module is not marked as analyzed");
    if (verbose) std::cout << "ok   " << c.name << "\n";
}

void run_negative(const std::string& dfa_text, const NegCase& c) {
    Run r = run(dfa_text, c.source);
    if (!r.parsed) return fail(c.name, "unexpected parse/lex errors:\n" + join(r.errors));
    if (r.errors != c.errors)
        return fail(c.name, "expected errors:\n" + join(c.errors) + "got errors:\n" + join(r.errors));
    if (r.module->analyzed) return fail(c.name, "module must not be marked as analyzed after errors");
    if (verbose) std::cout << "ok   " << c.name << "\n";
}

}  // namespace

int main(int argc, char** argv) {
    int argi = 1;
    if (argi < argc && std::string(argv[argi]) == "-v") {
        verbose = true;
        ++argi;
    }
    const std::string dfa_path = argi < argc ? argv[argi] : "data/dfa_min.txt";

    const std::string dfa_text = read_file(dfa_path);
    if (dfa_text.empty()) {
        std::cerr << "error: cannot read DFA file '" << dfa_path << "'\n";
        return 2;
    }

    const auto pos = pos_cases();
    const auto neg = neg_cases();
    for (const auto& c : pos) run_positive(dfa_text, c);
    for (const auto& c : neg) run_negative(dfa_text, c);

    {
        Run r = run(dfa_text,
                    "function f() returns r: int uses x, y, a {\n"
                    "    x = 1;\n"
                    "    y = x + 2;\n"
                    "    a[0] = y;\n"
                    "    r = a[0];\n"
                    "}\n");
        if (r.parsed && r.errors.empty()) {
            check_inference(r, "f", "x", ast::ExprType::Int);
            check_inference(r, "f", "y", ast::ExprType::Int);
            check_inference(r, "f", "a", ast::ExprType::IntArray);
        } else {
            fail("inference program", "unexpected errors:\n" + join(r.errors));
        }
    }

    std::cout << pos.size() << " positive and " << neg.size() << " negative cases, "
              << (failures ? std::to_string(failures) + " failed" : "all passed") << "\n";
    return failures ? 1 : 0;
}
