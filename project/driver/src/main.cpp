#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "driver/compiler.hpp"
#include "driver/toolchain.hpp"

#ifndef _WIN32
#include <unistd.h>
#endif

namespace {

namespace fs = std::filesystem;

void usage() {
    std::cerr << "usage: funnyc [options] <file.funny>...\n"
              << "  Все файлы образуют один модуль -> <Class>.class -> <Class>.jar (библиотека).\n"
              << "options:\n"
              << "  -o, --output <file.jar>  output jar (default: <Class>.jar)\n"
              << "  -c, --class <Name>       class name (default: from the first file: prog.funny -> Prog)\n"
              << "  -S                       assembly only: write <Class>.j, no class or jar\n"
              << "                           (-o is then the output file or directory)\n"
              << "  --emit-j                 also save <Class>.j next to the jar\n"
              << "  --java <path>            java executable (default: java)\n"
              << "  --no-opt                 disable all optimizations (enabled by default)\n"
              << "  --opt=<list>             enable only listed passes: const,simplify,cse,dce\n"
              << "  -h, --help               this message\n"
              << "\n"
              << "The jar is a library: every Funny function is a public static method of <Class>.\n"
              << "exit codes: 0 ok, 1 compile error, 2 usage or missing tools.\n";
}

bool read_file(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}




std::string default_tools() {
    if (const char* env = std::getenv("FUNNY_TOOLS_CLASSPATH"); env && *env) return env;
    return FUNNY_TOOLS_CLASSPATH;
}


std::string make_temp_dir() {
    const std::string pattern = (fs::temp_directory_path() / "funnyc-XXXXXX").string();
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    if (char* dir = mkdtemp(buffer.data())) return std::string(dir);
    return {};
}

}  // namespace

int main(int argc, char** argv) {
    using namespace funny;

    std::vector<std::string> inputs;
    std::string output, class_name, java = "java";
    bool assembly_only = false;
    bool emit_j = false;
    opt::Flags opt_flags;
    bool opts_enabled = true;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "-h" || a == "--help") {
            usage();
            return 0;
        } else if (a == "-S" || a == "--assembly") assembly_only = true;
        else if (a == "--emit-j") emit_j = true;
        else if (a == "--no-opt") opts_enabled = false;
        else if (a.rfind("--opt=", 0) == 0) {
            opts_enabled = true;
            opt_flags = {};
            std::string token;
            std::istringstream stream(a.substr(6));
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
        } else if ((a == "-o" || a == "--output") && i + 1 < argc) output = argv[++i];
        else if ((a == "-c" || a == "--class") && i + 1 < argc) class_name = argv[++i];
        else if (a == "--java" && i + 1 < argc) java = argv[++i];
        else if (!a.empty() && a[0] == '-') {
            std::cerr << "error: unknown option '" << a << "'\n";
            usage();
            return 2;
        } else inputs.push_back(a);
    }
    // По умолчанию имя класса и jar берётся из первого файла: prog.funny -> Prog, Prog.jar.
    if (inputs.empty()) {
        usage();
        return 2;
    }
    {
        std::string stem = fs::path(inputs.front()).stem().string();
        if (!stem.empty() && (std::isalpha(static_cast<unsigned char>(stem[0])) || stem[0] == '_'))
            stem[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(stem[0])));
        else
            stem = "Main";
        for (char c : stem)
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '$') {
                stem = "Main";
                break;
            }
        if (class_name.empty()) class_name = stem;
        if (output.empty()) output = class_name + ".jar";
    }

    std::vector<SourceFile> sources;
    for (const std::string& path : inputs) {
        std::string text;
        if (!read_file(path, text)) {
            std::cerr << "error: cannot read " << path << "\n";
            return 2;
        }
        sources.push_back(SourceFile{path, std::move(text)});
    }

    try {
        CompileOptions options;
        options.class_name = class_name;
        options.opt = opts_enabled ? opt_flags : opt::Flags{};
        const CompileResult compiled = compile(sources, options);
        for (const Diagnostic& d : compiled.errors) std::cerr << d.to_string() << "\n";
        if (!compiled.ok()) return 1;

        toolchain::Tools tools;
        tools.java = java;
                tools.tools_classpath = default_tools();

        fs::path j_target;
        if (assembly_only || emit_j) {
            j_target = output;
            const bool is_dir = output.back() == '/' || output.back() == '\\' || fs::is_directory(j_target);
            if (is_dir) j_target /= class_name + ".j";
            else j_target.replace_extension("j");
        }

        const std::string stage = make_temp_dir();
        if (stage.empty()) {
            std::cerr << "error: cannot create temporary directory\n";
            return 2;
        }
        const fs::path source = j_target.empty() ? fs::path(stage) / (class_name + ".j") : j_target;
        std::error_code ec;
        if (source.has_parent_path()) fs::create_directories(source.parent_path(), ec);
        {
            std::ofstream f(source, std::ios::binary | std::ios::trunc);
            f << compiled.jasmin;
            if (!f) {
                std::cerr << "error: cannot write " << source.string() << "\n";
                return 2;
            }
        }
        if (assembly_only) {
            std::cerr << "wrote " << source.string() << "\n";
            return 0;
        }

        std::string error;
        if (!toolchain::build_jar(tools, source, output, class_name, error)) {
            std::cerr << "error: " << error << "\n";
            return error.find("not found") != std::string::npos || error.find("not available") != std::string::npos
                       ? 2
                       : 1;
        }
        fs::remove_all(stage, ec);
        std::cerr << "wrote " << fs::absolute(output, ec).string() << "\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 2;
    }
}
