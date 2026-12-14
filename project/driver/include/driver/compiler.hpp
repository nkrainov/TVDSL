#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "ast/ast.hpp"
#include "ir/ir.hpp"
#include "opt/opt.hpp"

namespace funny {

struct SourceFile {
    std::string path;
    std::string text;
};

struct Diagnostic {
    std::string file;
    std::size_t line = 0;
    std::size_t column = 0;
    std::string message;

    std::string to_string() const;
};

struct CompileOptions {
    std::string class_name = "Main";
    opt::Flags opt;
};

struct CompileResult {
    std::vector<Diagnostic> errors;
    std::unique_ptr<ast::Module> ast;
    ir::Module ir;
    std::string jasmin;

    bool ok() const { return errors.empty(); }
};

CompileResult compile(const std::vector<SourceFile>& sources, const CompileOptions& options);

std::string_view embedded_dfa();

}
