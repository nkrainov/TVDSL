#include <fstream>
#include <iostream>
#include <memory>
#include <set>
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

using namespace funny;

namespace {

int failures = 0;
bool verbose = false;

void fail(const std::string& name, const std::string& details) {
    ++failures;
    std::cout << "FAIL " << name << "\n" << details << "\n";
}

void ok(const std::string& name) {
    if (verbose) std::cout << "PASS " << name << "\n";
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

struct Lowered {
    std::unique_ptr<ast::Module> ast;
    ir::Module ir;
    bool ok = false;
};

Lowered lower_source(const std::string& dfa_text, const std::string& source) {
    Lowered out;
    const lexer::Lexer lexer = lexer::Lexer::from_text(dfa_text);
    const token::TokenTable table = token::TokenTable::from_rules(lexer.dfa().rules());
    const parser::Parser parser(table);

    const lexer::LexResult lexed = lexer.tokenize(source);
    if (!lexed.ok()) return out;
    parser::ParseResult parsed = parser.parse(lexed.tokens);
    if (!parsed.ok()) return out;
    const sema::Result checked = sema::analyze(*parsed.module);
    if (!checked.ok()) return out;

    out.ast = std::move(parsed.module);
    out.ir = ir::lower(*out.ast);
    out.ok = true;
    return out;
}

bool expect_eq(const std::string& name, const std::string& actual, const std::string& expected) {
    if (actual == expected) {
        ok(name);
        return true;
    }
    fail(name, "--- expected ---\n" + expected + "\n--- actual ---\n" + actual);
    return false;
}

interp::RunResult run_before_after(Lowered& lowered, const std::string& fn,
                                   const std::vector<interp::Value>& args, bool optimize_first,
                                   opt::Flags flags = {}) {
    const interp::RunResult before = interp::run(lowered.ir, fn, args);
    if (optimize_first)
        for (auto& f : lowered.ir.functions) opt::optimize(f, flags);
    const interp::RunResult after = interp::run(lowered.ir, fn, args);
    if (before.ok != after.ok || before.error != after.error ||
        before.results.size() != after.results.size())
        return interp::RunResult::failure("MISMATCH before/after: '" + before.error + "' vs '" +
                                          after.error + "'");
    for (std::size_t i = 0; i < before.results.size(); ++i) {
        const auto& x = before.results[i];
        const auto& y = after.results[i];
        if (x.kind != y.kind) return interp::RunResult::failure("MISMATCH value kind");
        if (x.is_int() && x.int_value != y.int_value)
            return interp::RunResult::failure("MISMATCH int result");
        if (x.is_array() && *x.array != *y.array)
            return interp::RunResult::failure("MISMATCH array result");
    }
    return after;
}

std::string show(const interp::RunResult& r) {
    if (!r.ok) return "error: " + r.error;
    std::ostringstream out;
    for (std::size_t i = 0; i < r.results.size(); ++i) {
        if (i) out << ", ";
        if (r.results[i].is_array()) {
            out << "[";
            for (std::size_t k = 0; k < r.results[i].array->size(); ++k) {
                if (k) out << " ";
                out << (*r.results[i].array)[k];
            }
            out << "]";
        } else {
            out << r.results[i].int_value;
        }
    }
    return out.str();
}

const char* kGcd = R"fun(
function gcdIter(a: int, b: int) requires a > 0 and b > 0 returns g: int uses x, y {
    x = a;
    y = b;
    while (x != y) invariant x > 0 and y > 0 {
        if (x > y) { x = x - y; } else { y = y - x; }
    }
    g = x;
}
)fun";

const char* kGcdGolden = R"ir(function gcdIter(a: int, b: int) returns (g: int) uses x: int, y: int
  x := a
  y := b
L_cond:
  t1 := x != y
  if t1 goto L_body
  goto L_exit
L_body:
  t2 := x > y
  if t2 goto L_then
  goto L_else
L_then:
  t3 := x - y
  x := t3
  goto L_cond
L_else:
  t4 := y - x
  y := t4
  goto L_cond
L_exit:
  g := x
  return g
)ir";

const char* kFindFirst = R"fun(
function findFirst(a: int[], x: int) returns i: int uses k, n {
    i = -1;
    k = 0;
    n = length(a);
    while (k < n) {
        if (a[k] == x) {
            i = k;
            k = n;
        } else {
            k = k + 1;
        }
    }
}
)fun";

void test_gcd_golden(const std::string& dfa) {
    Lowered l = lower_source(dfa, kGcd);
    if (!l.ok) {
        fail("gcd_golden", "front-end failed");
        return;
    }
    expect_eq("gcd_golden", ir::to_string(*l.ir.find("gcdIter")), kGcdGolden);
}

void test_find_first(const std::string& dfa) {
    Lowered l = lower_source(dfa, kFindFirst);
    if (!l.ok) {
        fail("find_first_ir", "front-end failed");
        return;
    }

    auto arr = std::vector<std::int32_t>{3, 1, 4, 1, 5};
    interp::RunResult r = run_before_after(l, "findFirst",
                                           {interp::Value::make_array(arr), interp::Value::make_int(4)},
                                           true);
    if (!r.ok || r.results.size() != 1 || r.results[0].int_value != 2)
        fail("find_first_run", show(r));
    else
        ok("find_first_run");

    r = run_before_after(l, "findFirst",
                         {interp::Value::make_array(arr), interp::Value::make_int(9)}, true);
    if (!r.ok || r.results[0].int_value != -1) fail("find_first_absent", show(r));
    else ok("find_first_absent");
}

void test_cfg_gcd(const std::string& dfa) {
    Lowered l = lower_source(dfa, kGcd);
    if (!l.ok) {
        fail("cfg_gcd", "front-end failed");
        return;
    }
    const ir::Cfg cfg = ir::build_cfg(*l.ir.find("gcdIter"));
    if (cfg.blocks.size() != 6) {
        fail("cfg_gcd_blocks", "expected 6 blocks, got " + std::to_string(cfg.blocks.size()));
        return;
    }
    // B0 -> B1(L_cond); B1 -> B2(L_body), B5(L_exit); B2 -> B3(L_then), B4(L_else);
    // B3 -> B1; B4 -> B1; B5 без преемников.
    const std::vector<std::vector<int>> expected_succs = {{1}, {2, 5}, {3, 4}, {1}, {1}, {}};
    for (std::size_t b = 0; b < cfg.blocks.size(); ++b)
        if (cfg.blocks[b].succs != expected_succs[b]) {
            fail("cfg_gcd_edges", "block B" + std::to_string(b));
            return;
        }
    ok("cfg_gcd");

    const ir::Liveness live = ir::compute_liveness(*l.ir.find("gcdIter"), cfg);
    std::set<std::string> in_b1 = live.in[1];
    if (in_b1 != std::set<std::string>({"x", "y"}))
        fail("cfg_gcd_liveness", "LiveIn(L_cond)");
    else
        ok("cfg_gcd_liveness");
}

void test_e063(const std::string& dfa) {
    const char* src = R"fun(
function e063() returns x: int uses y, z {
    y = 2 + 3;
    z = y * 1;
    x = z - 0;
}
)fun";
    Lowered l = lower_source(dfa, src);
    if (!l.ok) {
        fail("e063", "front-end failed");
        return;
    }
    const opt::FunctionMetrics before = opt::measure(*l.ir.find("e063"));
    for (auto& f : l.ir.functions) opt::optimize(f, {});
    const opt::FunctionMetrics after = opt::measure(*l.ir.find("e063"));

    if (!(after.instrs < before.instrs)) {
        fail("e063_metrics", "instrs " + std::to_string(before.instrs) + " -> " +
                                 std::to_string(after.instrs));
    } else {
        ok("e063_metrics");
    }

    const std::string text = ir::to_string(*l.ir.find("e063"));
    if (text.find("5") == std::string::npos) fail("e063_fold", text);
    else ok("e063_fold");

    interp::RunResult r = run_before_after(l, "e063", {}, true);
    if (!r.ok || r.results[0].int_value != 5) fail("e063_run", show(r));
    else ok("e063_run");
}

void test_short_circuit(const std::string& dfa) {
    const char* src = R"fun(
function sc(a: int[]) returns r: int {
    r = 0;
    if (a[0] != 0 and 100 / a[0] > 5) r = 1;
}
)fun";
    Lowered l = lower_source(dfa, src);
    if (!l.ok) {
        fail("sc", "front-end failed");
        return;
    }
    // a[0] = 0: правый операнд не вычисляется, деления на ноль нет.
    interp::RunResult r = run_before_after(l, "sc", {interp::Value::make_array({0, 7})}, true);
    if (!r.ok || r.results[0].int_value != 0)
        fail("sc_zero", show(r));
    else
        ok("sc_zero");

    r = run_before_after(l, "sc", {interp::Value::make_array({2, 7})}, true);
    if (!r.ok || r.results[0].int_value != 1)
        fail("sc_true", show(r));
    else
        ok("sc_true");
}

void test_unreachable(const std::string& dfa) {
    const char* src = R"fun(
function ur() returns x: int {
    if (true) { x = 1; } else { x = 2; }
}
)fun";
    Lowered l = lower_source(dfa, src);
    if (!l.ok) {
        fail("unreachable", "front-end failed");
        return;
    }
    const std::string before = ir::to_string(*l.ir.find("ur"));
    if (before.find("2") == std::string::npos) {
        fail("unreachable_before", "else-branch must exist before optimizations:\n" + before);
        return;
    }
    for (auto& f : l.ir.functions) opt::optimize(f, {});
    const std::string after = ir::to_string(*l.ir.find("ur"));
    if (after.find("2") != std::string::npos) {
        fail("unreachable_after", "else-branch must be removed:\n" + after);
        return;
    }
    interp::RunResult r = run_before_after(l, "ur", {}, true);
    if (!r.ok || r.results[0].int_value != 1) fail("unreachable_run", show(r));
    else ok("unreachable");
}

void test_dce_failing_call(const std::string& dfa) {
    const char* src = R"fun(
function boom(a: int) returns r: int {
    r = 10 / a;
}
function safe(a: int) returns b: int uses t {
    t = boom(a);
    b = 1;
}
)fun";
    Lowered l = lower_source(dfa, src);
    if (!l.ok) {
        fail("dce_call", "front-end failed");
        return;
    }
    for (auto& f : l.ir.functions) opt::optimize(f, {});
    const std::string text = ir::to_string(*l.ir.find("safe"));
    if (text.find("call boom") == std::string::npos) {
        fail("dce_call_kept", "unused call must survive DCE:\n" + text);
        return;
    }
    // Ошибка выполнения наблюдаема и должна сохраниться после оптимизаций.
    Lowered fresh = lower_source(dfa, src);
    interp::RunResult r = run_before_after(fresh, "safe", {interp::Value::make_int(0)}, true);
    if (r.ok || r.error.find("division by zero") == std::string::npos)
        fail("dce_call_error", show(r));
    else
        ok("dce_call");
}

void test_div_by_zero_not_folded(const std::string& dfa) {
    const char* src = R"fun(
function dz() returns x: int uses y {
    y = 0;
    x = 7 / y;
}
)fun";
    Lowered l = lower_source(dfa, src);
    if (!l.ok) {
        fail("dz_fold", "front-end failed");
        return;
    }
    for (auto& f : l.ir.functions) opt::optimize(f, {});
    const std::string text = ir::to_string(*l.ir.find("dz"));
    if (text.find("/") == std::string::npos) {
        fail("dz_fold", "division by zero must not be folded:\n" + text);
        return;
    }
    interp::RunResult r = run_before_after(l, "dz", {}, true);
    if (r.ok || r.error.find("division by zero") == std::string::npos)
        fail("dz_run", show(r));
    else
        ok("dz_fold");
}

void test_value_semantics(const std::string& dfa) {
    const char* src = R"fun(
function valSem(a: int[]) returns r: int uses b {
    b = a;
    b[0] = 42;
    r = a[0];
}
)fun";
    Lowered l = lower_source(dfa, src);
    if (!l.ok) {
        fail("valsem", "front-end failed");
        return;
    }
    interp::RunResult r = run_before_after(l, "valSem", {interp::Value::make_array({1, 2})}, true);
    if (!r.ok || r.results[0].int_value != 1)
        fail("valsem_original_unchanged", show(r));
    else
        ok("valsem_original_unchanged");

    const char* src2 = R"fun(
function updated(a: int[]) returns b: int[] {
    b = a;
    b[1] = 42;
}
)fun";
    Lowered l2 = lower_source(dfa, src2);
    if (!l2.ok) {
        fail("updated", "front-end failed");
        return;
    }
    interp::RunResult r2 =
        run_before_after(l2, "updated", {interp::Value::make_array({1, 2, 3})}, true);
    if (!r2.ok || r2.results[0].array->size() != 3 || (*r2.results[0].array)[1] != 42)
        fail("updated_run", show(r2));
    else
        ok("updated_run");
}

void test_coloring_gcd(const std::string& dfa) {
    Lowered l = lower_source(dfa, kGcd);
    if (!l.ok) {
        fail("coloring_gcd", "front-end failed");
        return;
    }
    const ir::Function* fn = l.ir.find("gcdIter");
    const ir::Cfg cfg = ir::build_cfg(*fn);
    const ir::Liveness live = ir::compute_liveness(*fn, cfg);
    const regalloc::Interference graph = regalloc::build_interference(*fn, cfg, live);
    const regalloc::Coloring coloring = regalloc::greedy_color(graph);

    bool valid = true;
    for (const auto& [node, neighbours] : graph.edges)
        for (const std::string& nb : neighbours)
            if (coloring.color.at(node) == coloring.color.at(nb)) valid = false;
    if (!valid) {
        fail("coloring_gcd_valid", "adjacent nodes share a color");
        return;
    }
    if (coloring.num_colors < 2 ||
        static_cast<std::size_t>(coloring.num_colors) > graph.nodes.size()) {
        fail("coloring_gcd_colors", std::to_string(coloring.num_colors));
        return;
    }
    ok("coloring_gcd");
}

void test_flags_disable(const std::string& dfa) {
    // E06.3 без оптимизаций: инструкции сохраняются.
    const char* src = R"fun(
function raw() returns x: int uses y, z {
    y = 2 + 3;
    z = y * 1;
    x = z - 0;
}
)fun";
    Lowered l = lower_source(dfa, src);
    if (!l.ok) {
        fail("flags_off", "front-end failed");
        return;
    }
    const opt::FunctionMetrics before = opt::measure(*l.ir.find("raw"));
    opt::Flags off;
    off.constants = off.simplify = off.cse = off.dce = false;
    for (auto& f : l.ir.functions) opt::optimize(f, off);
    const opt::FunctionMetrics after = opt::measure(*l.ir.find("raw"));
    if (before.instrs != after.instrs) {
        fail("flags_off", "code changed with all passes disabled");
        return;
    }
    ok("flags_off");
}

void test_minmax(const std::string& dfa) {
    const char* src = R"fun(
function minmax(a: int[]) requires length(a) > 0 returns mn: int, mx: int uses i {
    mn = a[0];
    mx = a[0];
    i = 1;
    while (i < length(a)) {
        if (a[i] < mn) mn = a[i];
        if (a[i] > mx) mx = a[i];
        i = i + 1;
    }
}
)fun";
    Lowered l = lower_source(dfa, src);
    if (!l.ok) {
        fail("minmax", "front-end failed");
        return;
    }
    interp::RunResult r = run_before_after(l, "minmax", {interp::Value::make_array({3, 1, 2})}, true);
    if (!r.ok || r.results.size() != 2 || r.results[0].int_value != 1 || r.results[1].int_value != 3)
        fail("minmax_run", show(r));
    else
        ok("minmax_run");

    // Пустой массив: выход за границы — наблюдаемая ошибка до и после.
    Lowered fresh = lower_source(dfa, src);
    interp::RunResult err = run_before_after(fresh, "minmax", {interp::Value::make_array({})}, true);
    if (err.ok || err.error.find("out of bounds") == std::string::npos)
        fail("minmax_oob", show(err));
    else
        ok("minmax_oob");
}

void test_overflow_wrap(const std::string& dfa) {
    // Переполнение при исполнении — wrap по модулю 2^32; фолдить нельзя.
    const char* src = R"fun(
function wrap(a: int) returns x: int uses big {
    big = 2147483647;
    x = big + a;
}
)fun";
    Lowered l = lower_source(dfa, src);
    if (!l.ok) {
        fail("wrap", "front-end failed");
        return;
    }
    interp::RunResult r = run_before_after(l, "wrap", {interp::Value::make_int(1)}, true);
    if (!r.ok || r.results[0].int_value != -2147483648)
        fail("wrap_run", show(r));
    else
        ok("wrap_run");
}

}  // namespace

int main(int argc, char** argv) {
    std::string dfa_path;
    std::vector<std::string> rest;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "-v") verbose = true;
        else if (dfa_path.empty()) dfa_path = a;
        else rest.push_back(a);
    }
    if (dfa_path.empty()) {
        std::cerr << "usage: ir_cases [-v] <dfa-file>\n";
        return 2;
    }
    const std::string dfa = read_file(dfa_path);
    if (dfa.empty()) {
        std::cerr << "error: cannot read " << dfa_path << "\n";
        return 2;
    }

    test_gcd_golden(dfa);
    test_find_first(dfa);
    test_cfg_gcd(dfa);
    test_e063(dfa);
    test_short_circuit(dfa);
    test_unreachable(dfa);
    test_dce_failing_call(dfa);
    test_div_by_zero_not_folded(dfa);
    test_value_semantics(dfa);
    test_coloring_gcd(dfa);
    test_flags_disable(dfa);
    test_minmax(dfa);
    test_overflow_wrap(dfa);

    if (failures == 0) std::cout << "all IR tests passed\n";
    else std::cout << failures << " test(s) failed\n";
    return failures == 0 ? 0 : 1;
}
