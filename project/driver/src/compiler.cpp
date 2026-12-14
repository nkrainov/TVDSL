#include "driver/compiler.hpp"

#include <algorithm>

#include "jvm/codegen.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "sema/sema.hpp"
#include "token/tokentable.hpp"
#include "token/token.hpp"

namespace funny {


std::string Diagnostic::to_string() const {
    return file + ":" + std::to_string(line) + ":" + std::to_string(column) + ": error: " + message;
}

namespace {

// Собирает файлы в один текст и запоминает, с какой строки начинается каждый.
std::string concatenate(const std::vector<SourceFile>& sources, std::vector<std::size_t>& start_lines) {
    std::string text;
    std::size_t line = 1;
    for (const SourceFile& s : sources) {
        start_lines.push_back(line);
        text += s.text;
        line += std::count(text.begin(), text.end(), '\n');
        if (!text.empty() && text.back() != '\n') {
            text += '\n';
            ++line;
        }
    }
    return text;
}

}  // namespace

CompileResult compile(const std::vector<SourceFile>& sources, const CompileOptions& options) {
    CompileResult out;
    if (sources.empty()) {
        out.errors.push_back(Diagnostic{"<command line>", 0, 0, "no input files"});
        return out;
    }

    std::vector<std::size_t> start_lines;
    const std::string text = concatenate(sources, start_lines);
    auto locate = [&](std::size_t line, Diagnostic& d) {
        std::size_t i = 0;
        for (std::size_t k = sources.size(); k-- > 0;)
            if (line >= start_lines[k]) {
                i = k;
                break;
            }
        d.file = sources[i].path;
        d.line = line - start_lines[i] + 1;
    };
    auto add = [&](std::size_t line, std::size_t column, std::string message) {
        out.errors.push_back(Diagnostic{});
        locate(line, out.errors.back());
        out.errors.back().column = column;
        out.errors.back().message = std::move(message);
    };

    const lexer::Lexer lexer = lexer::Lexer::from_text(embedded_dfa());
    const token::TokenTable table = token::TokenTable::from_rules(lexer.dfa().rules());
    const parser::Parser parser(table);

    const lexer::LexResult lexed = lexer.tokenize(text);
    if (!lexed.ok()) {
        const auto& e = *lexed.error;
        add(e.line, e.column, e.message);
        return out;
    }
    parser::ParseResult parsed = parser.parse(lexed.tokens);
    if (!parsed.ok()) {
        for (const auto& d : parsed.errors) add(d.line, d.column, d.message);
        return out;
    }
    const sema::Result checked = sema::analyze(*parsed.module);
    if (!checked.ok()) {
        for (const auto& d : checked.errors) add(d.line, d.column, d.message);
        return out;
    }

    out.ast = std::move(parsed.module);
    out.ir = ir::lower(*out.ast);
    for (auto& f : out.ir.functions) opt::optimize(f, options.opt);

    const jvm::Result generated = jvm::compile(out.ir, {options.class_name});
    for (const std::string& e : generated.errors)
        out.errors.push_back(Diagnostic{sources.front().path, 0, 0, e});
    out.jasmin = generated.jasmin;
    return out;
}

}
