#include <algorithm>
#include <algorithm>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "driver/compiler.hpp"
#include "driver/toolchain.hpp"
#include "jvm/codegen.hpp"
#include "lexer/lexer.hpp"
#include "opt/opt.hpp"
#include "parser/parser.hpp"
#include "sema/sema.hpp"
#include "token/tokentable.hpp"

using namespace funny;

namespace {

namespace fs = std::filesystem;

int failures = 0;
int passed = 0;
int skipped = 0;
bool verbose = false;

void ok(const std::string& name) {
    ++passed;
    if (verbose) std::cout << "PASS " << name << "\n";
}

void fail(const std::string& name, const std::string& details) {
    ++failures;
    std::cout << "FAIL " << name << "\n" << details << "\n";
}

std::string read_file(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string shell_quote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
}


struct ProcessResult {
    int exit_code = -1;
    std::string out;
    std::string err;
};

struct Case {
    std::string name;
    std::string source;  
    bool source_is_file = false;
    std::vector<std::string> more_sources;  
    std::vector<std::string> args;          
    std::string expect_out;
    int expect_code = 0;
    std::string expect_err;            
    std::string expect_compile_error;  
    bool expect_rejected = false;      
    bool check_jar = false;            

    Case(std::string n, std::string s, std::vector<std::string> a, std::string out, int code = 0,
         std::string err = {}, std::string compile_error = {})
        : name(std::move(n)), source(std::move(s)), args(std::move(a)), expect_out(std::move(out)),
          expect_code(code), expect_err(std::move(err)), expect_compile_error(std::move(compile_error)) {}

    Case(std::string n, std::string path, bool, std::vector<std::string> a, std::string out)
        : name(std::move(n)), source(std::move(path)), source_is_file(true), args(std::move(a)),
          expect_out(std::move(out)) {}

    Case(std::string n, std::vector<std::string> files, std::vector<std::string> a, std::string out, bool)
        : name(std::move(n)), args(std::move(a)), expect_out(std::move(out)), check_jar(true) {
        source = files.front();
        more_sources.assign(files.begin() + 1, files.end());
    }
};

int run_command(const std::string& cmd) {
    return std::system(cmd.c_str());
}

class Harness {
public:
    Harness(toolchain::Tools tools, fs::path workdir, std::string runner_jar, std::string runtime_jar)
        : tools_(std::move(tools)), workdir_(std::move(workdir)), runner_jar_(std::move(runner_jar)),
          runtime_jar_(std::move(runtime_jar)) {
        fs::create_directories(workdir_);
    }

    std::string compile(const std::vector<std::string>& sources, const std::string& class_name, bool optimize) {
        std::vector<SourceFile> files;
        for (std::size_t i = 0; i < sources.size(); ++i)
            files.push_back(SourceFile{"test" + std::to_string(i) + ".funny", sources[i]});
        CompileOptions options;
        options.class_name = class_name;
        if (!optimize) options.opt = opt::Flags{};
        result_ = ::funny::compile(files, options);
        if (!result_.ok()) return result_.errors.front().to_string();
        return {};
    }

    bool assemble(const std::string& class_name) {
        const fs::path source = workdir_ / (class_name + ".j");
        std::ofstream(source, std::ios::binary | std::ios::trunc) << result_.jasmin;
        std::string error;
        return toolchain::assemble(tools_, source, class_name, workdir_, error);
    }

    bool build_jar(const std::string& class_name) {
        std::string error;
        return toolchain::build_jar(tools_, workdir_ / (class_name + ".j"), workdir_ / (class_name + ".jar"),
                                    class_name, error);
    }

    ProcessResult run(const std::string& classpath, const std::string& class_name, const std::string& function,
                      const std::vector<std::string>& args) {
        const fs::path out_file = workdir_ / "stdout.txt";
        const fs::path err_file = workdir_ / "stderr.txt";
        const int saved_out = dup(STDOUT_FILENO);
        const int saved_err = dup(STDERR_FILENO);
        const int out_fd = open(out_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        const int err_fd = open(err_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        dup2(out_fd, STDOUT_FILENO);
        dup2(err_fd, STDERR_FILENO);
        std::string cmd = shell_quote(tools_.java) + " -cp " +
                          shell_quote(classpath + ":" + runner_jar_ + ":" + runtime_jar_) + " FunnyRunner " +
                          shell_quote(class_name) + " " + shell_quote(function);
        for (const std::string& a : args) cmd += " " + shell_quote(a);
        const int code = run_command(cmd);
        fflush(stdout);
        fflush(stderr);
        dup2(saved_out, STDOUT_FILENO);
        dup2(saved_err, STDERR_FILENO);
        close(out_fd);
        close(err_fd);
        close(saved_out);
        close(saved_err);
        ProcessResult r;
#ifdef _WIN32
        r.exit_code = code;
#else
        r.exit_code = WIFEXITED(code) ? WEXITSTATUS(code) : -1;
#endif
        r.out = read_file(out_file);
        r.err = read_file(err_file);
        return r;
    }

    static std::string describe(const Case& c, const ProcessResult& r) {
        std::ostringstream details;
        details << "exit code: expected " << c.expect_code << ", got " << r.exit_code << "\n--- expected stdout ---\n"
                << c.expect_out << "--- actual stdout ---\n" << r.out;
        if (!c.expect_err.empty())
            details << "--- expected stderr to contain ---\n" << c.expect_err << "--- actual stderr ---\n"
                    << r.err;
        return details.str();
    }

    void check(const Case& c) {
        const std::string source = c.source_is_file ? read_file(c.source) : c.source;
        if (source.empty()) {
            ++skipped;
            return;
        }
        std::vector<std::string> sources{source};
        sources.insert(sources.end(), c.more_sources.begin(), c.more_sources.end());

        if (c.expect_rejected || !c.expect_compile_error.empty()) {
            const std::string error = compile(sources, "Main", true);
            const std::string wanted = c.expect_rejected ? std::string() : " containing '" + c.expect_compile_error + "'";
            const bool good = !error.empty() && (c.expect_rejected || error.find(c.expect_compile_error) != std::string::npos);
            if (good) ok(c.name);
            else fail(c.name, "expected a compile error" + wanted + ", got:\n" + error);
            return;
        }

        const std::string function = c.args.empty() ? "main" : c.args.front();
        const std::vector<std::string> call_args = c.args.empty()
                                                       ? std::vector<std::string>()
                                                       : std::vector<std::string>(c.args.begin() + 1, c.args.end());

        for (const bool optimize : {true, false}) {
            const std::string name = c.name + (optimize ? " [opt]" : " [no-opt]");
            const std::string error = compile(sources, "Main", optimize);
            if (!error.empty()) {
                fail(name, "unexpected compile error: " + error);
                continue;
            }
            if (!assemble("Main")) {
                fail(name, "jasmin rejected the generated source:\n" + read_file(workdir_ / "Main.j"));
                continue;
            }
            const ProcessResult r = run(workdir_.string(), "Main", function, call_args);
            bool good = r.exit_code == c.expect_code && r.out == c.expect_out;
            if (!c.expect_err.empty()) good = good && r.err.find(c.expect_err) != std::string::npos;
            if (!good) {
                fail(name, describe(c, r));
                continue;
            }
            ok(name);

            if (!c.check_jar) continue;
            const std::string jar_name = name + " [jar]";
            if (!build_jar("Main")) {
                fail(jar_name, "cannot build Main.jar");
                continue;
            }
            const fs::path listing_file = workdir_ / "listing.txt";
            const std::string jar = (workdir_ / "Main.jar").string();
            run_command("unzip -Z1 " + shell_quote(jar) + " > " + shell_quote(listing_file.string()) +
                        " 2> /dev/null");
            std::string listing = read_file(listing_file);
            std::replace(listing.begin(), listing.end(), '\r', ' ');
            const ProcessResult from_jar = run(jar, "Main", function, call_args);
            const bool only_class = listing.find("Main.class") != std::string::npos &&
                                    listing.find("ImmutableIntArray") == std::string::npos;
            if (only_class && from_jar.exit_code == c.expect_code && from_jar.out == c.expect_out) ok(jar_name);
            else fail(jar_name, "jar listing:\n" + listing + describe(c, from_jar));
        }
    }

private:
    toolchain::Tools tools_;
    fs::path workdir_;
    std::string runner_jar_;
    std::string runtime_jar_;
    CompileResult result_;
};

std::vector<Case> own_cases() {
    const std::string choose =
        "choose(x:int, y:int) returns r:int {\n"
        "    if (x > y) if (x > 0) r = x; else r = y;\n"
        "    else r = y;\n"
        "}\n";
    const std::string abs_ =
        "abs(x:int) returns r:int {\n"
        "    if (x < 0) r = -x; else r = x;\n"
        "}\n";
    const std::string cls =
        "cls(x:int) returns r:int {\n"
        "    if (x >= 0 and x < 10) r = 1;\n"
        "    else if (not (x < 0) or x == -5) r = 2;\n"
        "    else r = 3;\n"
        "}\n";
    const std::string sum =
        "sum(a:int[]) requires length(a) >= 0 returns r:int uses i:int {\n"
        "    r = 0;\n"
        "    i = 0;\n"
        "    while (i < length(a)) {\n"
        "        r = r + a[i];\n"
        "        i = i + 1;\n"
        "    }\n"
        "}\n";
    const std::string grow =
        "grow() returns a:int[] {\n"
        "    a[0] = 42;\n"
        "    a[3] = 17;\n"
        "}\n";
    return {
        {"basic arithmetic", "main() returns r:int { r = 1 + 2 * 3; }", {}, "7\n"},
        // Локальные без uses, кириллица в комментариях, стрелка импликации U+2192 в формуле.
        {"implicit locals",
         "// комментарий\nmain() returns r:int uses nothing:int { i = 0; r = 0; while (i < 5) { r = r + i; i = i + 1; } }\n",
         {}, "10\n"},
        {"implicit array local",
         "main() returns r:int { a[0] = 2; a[1] = 3; r = a[0] * a[1]; }", {}, "6\n"},
        {"unicode arrow in formula",
         "nonneg(x:int) => (x >= 0 and x < 100) \xe2\x86\x92 x < 100;\n"
         "check(x:int) requires nonneg(x) returns r:int { r = x; }\n"
         "main() returns r:int { r = check(4); }\n",
         {}, "4\n"},
        // Как step12: формула с квантором, стрелкой U+2192 и кириллицей в комментарии.
        {"formula with quantifier and unicode arrow",
         "// Формула: отсортирован на отрезке [l, r]\n"
         "is_sorted(a:int[], l:int, r:int) =>\n"
         "    forall (k:int | (l <= k and k + 1 <= r) \xe2\x86\x92 a[k] <= a[k + 1]);\n"
         "check_sorted(a:int[]) requires length(a) > 1 returns ok:int {\n"
         "    ok = 1;\n"
         "    i = 1;\n"
         "    while (i < length(a)) {\n"
         "        if (a[i - 1] > a[i]) ok = 0;\n"
         "        i = i + 1;\n"
         "    }\n"
         "    assert is_sorted(a, 0, length(a) - 1);\n"
         "}\n",
         {"check_sorted", "3,1,2"}, "0\n"},
        {"sorted array passes the check",
         "is_sorted(a:int[], l:int, r:int) => forall (k:int | (l <= k and k + 1 <= r) -> a[k] <= a[k + 1]);\n"
         "check_sorted(a:int[]) requires length(a) > 1 returns ok:int {\n"
         "    ok = 1;\n"
         "    i = 1;\n"
         "    while (i < length(a)) {\n"
         "        if (a[i - 1] > a[i]) ok = 0;\n"
         "        i = i + 1;\n"
         "    }\n"
         "    assert is_sorted(a, 0, length(a) - 1);\n"
         "}\n",
         {"check_sorted", "1,2,3"}, "1\n"},
        {"parentheses", "main() returns r:int { r = (1 + 2) * (3 - 4); }", {}, "-3\n"},
        {"unary minus", "main() returns r:int { r = -1 + 2; }", {}, "1\n"},
        {"division truncates toward zero", "main() returns r:int { r = (0 - 7) / 2; }", {}, "-3\n"},
        {"int is 32-bit on JVM", "main() returns r:int { r = 2147483647 + 1; }", {}, "-2147483648\n"},
        {"large constants", "main() returns r:int { r = 1000000 * 3 - 70000; }", {}, "2930000\n"},
        {"nested calls",
         "add(a:int, b:int) returns r:int { r = a + b; }\ninc(x:int) returns y:int { y = x + 1; }\n"
         "main() returns r:int { r = inc(add(3, 4)); }",
         {}, "8\n"},
        {"multiple returns",
         "swap(a:int, b:int) returns x:int, y:int { x = b; y = a; }\n"
         "main() returns r:int uses u:int, v:int { u, v = swap(1, 2); r = u - v; }",
         {}, "1\n"},
        {"chained tuple calls",
         "split(x:int) returns a:int, b:int { a = x / 2; b = x - a; }\n"
         "addpair(p:int, q:int) returns s:int { s = p + q; }\n"
         "main() returns r:int uses p:int, q:int { p, q = split(9); r = addpair(p, q); }",
         {}, "9\n"},
        {"nested if", choose, {"choose", "3", "-1"}, "3\n"},
        {"nested if else", choose, {"choose", "-1", "3"}, "3\n"},
        {"while", "sum(n:int) returns r:int uses k:int { k = n; r = 0; while (k > 0) { r = r + k; k = k - 1; } }",
         {"sum", "5"}, "15\n"},
        {"nested while",
         "count(n:int) returns r:int uses k:int {\n"
         "    k = n;\n"
         "    r = 0;\n"
         "    while (k > 0) {\n"
         "        while (k > 2) { k = k - 1; }\n"
         "        r = r + 1;\n"
         "        k = k - 1;\n"
         "    }\n"
         "}",
         {"count", "5"}, "2\n"},
        {"recursion", "fact(n:int) returns r:int { if (n == 0) r = 1; else r = n * fact(n - 1); }", {"fact", "5"},
         "120\n"},
        {"conditions: and", cls, {"cls", "5"}, "1\n"},
        {"conditions: or", cls, {"cls", "15"}, "2\n"},
        {"conditions: not", cls, {"cls", "-5"}, "2\n"},
        {"conditions: else chain", cls, {"cls", "-7"}, "3\n"},
        {"array read", "head(a:int[]) returns h:int { h = a[0]; }", {"head", "3,1,4"}, "3\n"},
        {"array copy and update", "setfirst(a:int[]) returns b:int[] { b = a; b[0] = 42; }", {"setfirst", "1,2"},
         "[42, 2]\n"},
        {"array update grows", grow, {"grow"}, "[42, 0, 0, 17]\n"},
        {"array update in Funny main", "main() returns a:int[] { a[0] = 42; a[3] = 17; }", {}, "[42, 0, 0, 17]\n"},
        {"array element depends on previous update",
         "setdiag(a:int[]) returns b:int[] { b = a; b[0] = 1; b[1] = b[0] + 2; }", {"setdiag", "5,6"}, "[1, 3]\n"},
        {"length and loop over array", sum, {"sum", "1,2,3"}, "6\n"},
        {"length of empty array", sum, {"sum", "[]"}, "0\n"},
        {"array literal parsing with spaces", "head(a:int[]) returns h:int { h = a[0]; }", {"head", " 7 , 8 "}, "7\n"},
        {"caller array is not modified by callee",
         "touch(a:int[]) returns r:int uses b:int[] { b = a; b[0] = 99; r = 0; }\n"
         "main() returns r:int uses x:int[], k:int { x[0] = 1; x[1] = 2; k = touch(x); r = x[0] * 10 + x[1]; }",
         {}, "12\n"},
        {"main with several results", "main() returns a:int, b:int { a = 1; b = 2; }", {}, "1\n2\n"},
        {"main returning array", "main() returns a:int[] { a[1] = 5; }", {}, "[0, 5]\n"},
        {"dispatch to tuple function", "swap(a:int, b:int) returns x:int, y:int { x = b; y = a; }",
         {"swap", "1", "2"}, "2\n1\n"},
        {"abs via dispatch", abs_, {"abs", "-5"}, "5\n"},
        {"division by zero throws", "main() returns r:int { r = 1 / 0; }", {}, "", 1, "java.lang.ArithmeticException"},
        {"index out of bounds throws", "main() returns r:int uses a:int[] { a[0] = 1; r = a[5]; }", {}, "", 1,
         "ArrayIndexOutOfBoundsException"},
        {"negative index on write throws", "main() returns a:int[] { a[-1] = 1; }", {}, "", 1,
         "ArrayIndexOutOfBoundsException"},
        {"negative index on read throws", "main() returns r:int uses a:int[] { a[0] = 1; r = a[0 - 1]; }", {}, "", 1,
         "ArrayIndexOutOfBoundsException"},
        {"wrong argument count", abs_, {"abs"}, "", 2, "unknown function 'abs' in Main (abs(int) -> int)"},
        {"unknown function", abs_, {"nope"}, "", 2, "unknown function 'nope'"},
        {"no main to call", "id(x:int) returns r:int { r = x; }", {}, "", 2, "unknown function 'main'"},
        {"malformed integer argument", abs_, {"abs", "abc"}, "", 1, "NumberFormatException"},
        {"several array results are rejected by the int[] ABI",
         "two() returns a:int[], b:int[] { a[0] = 1; b[0] = 2; }\n"
         "main() returns r:int uses x:int[], y:int[] { x, y = two(); r = 0; }",
         {}, "", 0, "", "int[] tuple ABI"},
    };
}

// Позитивные примеры: (файл, аргументы запуска, ожидаемый stdout).
std::vector<Case> project_cases(const fs::path& dir) {
    const auto file = [&](const char* rel) { return (dir / rel).string(); };
    std::vector<Case> cases;
    const auto add = [&](std::string name, const char* rel, std::vector<std::string> args, std::string out) {
        cases.push_back(Case(std::move(name), file(rel), true, std::move(args), std::move(out)));
    };
    add("step01 basic", "step01/good_basic.funny", {}, "7\n");
    add("step01 parentheses", "step01/good_parentheses.funny", {}, "-3\n");
    add("step01 precedence", "step01/good_precedence.funny", {}, "3\n");
    add("step01 unary", "step01/good_unary.funny", {}, "1\n");
    add("step02 single calls", "step02/good_calls_single.funny", {}, "5\n");
    add("step02 nested calls", "step02/good_nested_calls.funny", {}, "8\n");
    add("step03 multiple returns", "step03/good_multi_return.funny", {}, "1\n");
    add("step03 chained tuples", "step03/good_chain_multi.funny", {}, "9\n");
    add("step04 if", "step04/good_if_basic.funny", {"abs", "-5"}, "5\n");
    add("step04 nested if", "step04/good_nested_if.funny", {"choose", "3", "-1"}, "3\n");
    add("step05 while", "step05/good_while_basic.funny", {"sum", "5"}, "10\n");
    add("step06 head", "step06/good_array_head.funny", {"head", "7,8"}, "7\n");
    add("step06 array copy", "step06/good_arrays_read_copy.funny", {"head", "3,1,4"}, "3\n");
    add("step07 nested update", "step07/good_array_update_nested.funny", {"setdiag", "5,6"}, "[1, 3]\n");
    add("step07 update sugar", "step07/good_array_update_sugar.funny", {"setfirst", "5,6"}, "[42, 6]\n");
    add("step07 growarray", "step07/growarray.funny", {"growarray"}, "[42, 0, 0, 17]\n");
    add("step08 length bounds", "step08/good_length_bounds.funny", {"getlast", "1,2,3"}, "3\n");
    add("step08 length sum", "step08/good_length_sum.funny", {"sum2", "1,2,3"}, "4\n");
    add("step09 requires/ensures", "step09/good_requires_ensures.funny", {"incpos", "4"}, "5\n");
    add("step10 invariant", "step10/good_invariant_sum.funny", {"sum", "5"}, "10\n");
    add("step11 assert/assume", "step11/good_assert_assume.funny", {"safe_div", "7", "2"}, "3\n");
    add("step12 formula sorted", "step12/good_formulas_sorted.funny", {"check_sorted", "1,2,3"}, "1\n");
    add("step12 formula unsorted", "step12/good_formulas_sorted.funny", {"check_sorted", "3,1,2"}, "0\n");
    add("step13 recursion", "step13/good_recursion_fact.funny", {"fact", "5"}, "120\n");
    add("step14 minmax normalize", "step14/good_minmax_normalize.funny", {"normalize", "4,1,3"}, "[1, 4, 3]\n");

    Case rejected("step05 while modifies a parameter", file("step05/good_while_nested.funny"), true, {}, "");
    rejected.expect_compile_error = "parameters are read-only";
    cases.push_back(rejected);

    if (dir.empty()) return cases;
    std::vector<std::string> negatives;
    for (const auto& entry : fs::recursive_directory_iterator(dir))
        if (entry.is_regular_file() && entry.path().filename().string().starts_with("bad_"))
            negatives.push_back(entry.path().string());
    std::sort(negatives.begin(), negatives.end());
    for (const std::string& path : negatives) {
        Case bad(fs::relative(path, dir).string(), path, true, {}, "");
        bad.expect_rejected = true;
        cases.push_back(bad);
    }
    return cases;
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "-v" || std::string(argv[i]) == "--verbose") verbose = true;

    // jvm_cases [-v] <workdir> <examples-dir> <funny-tests.jar> <funny-runtime.jar>
    toolchain::Tools tools;
    tools.java = "java";
    const fs::path workdir = argc > 1 ? argv[1] : "";
    const fs::path examples = argc > 2 ? argv[2] : "";
    const fs::path runner_jar = argc > 3 ? argv[3] : "";
    const fs::path runtime = argc > 4 ? argv[4] : "";
    tools.tools_classpath = FUNNY_TOOLS_CLASSPATH;
    if (workdir.empty() || runner_jar.empty() || runtime.empty() || tools.tools_classpath.empty()) {
        std::cerr << "usage: jvm_cases [-v] <workdir> <examples-dir> <funny-tests.jar> <funny-runtime.jar>\n";
        return 2;
    }
    if (run_command("java -version > /dev/null 2>&1") != 0 || run_command("unzip -v > /dev/null 2>&1") != 0) {
        std::cerr << "jvm_cases: java or unzip is not available\n";
        return 2;
    }

    Harness harness(tools, workdir, runner_jar.string(), runtime.string());
    const std::vector<Case> jar_cases = {
        Case("multi-file module",
             {"fact(n:int) returns r:int { if (n == 0) r = 1; else r = n * fact(n - 1); }",
              "sq(x:int) returns r:int { r = x * x; }",
              "main() returns r:int { r = sq(fact(4)); }"},
             {}, "576\n", true),
        Case("tuple call from jar", {"split(x:int) returns a:int, b:int { a = x / 2; b = x - a; }"},
             {"split", "9"}, "4\n5\n", true),
        Case("array result from jar", {"grow() returns a:int[] { a[0] = 42; a[3] = 17; }"}, {"grow"},
             "[42, 0, 0, 17]\n", true),
    };
    for (const Case& c : jar_cases) harness.check(c);
    for (const Case& c : own_cases()) harness.check(c);
    for (const Case& c : project_cases(examples)) harness.check(c);

    std::cout << "jvm_cases: " << passed << " passed, " << failures << " failed, " << skipped << " skipped\n";
    return failures == 0 ? 0 : 1;
}
