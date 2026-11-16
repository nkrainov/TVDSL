#pragma once

#include <string>
#include <vector>

namespace funny::sema_tests {

// Положительный пример: программа должна пройти разбор и семантический анализ без ошибок.
struct PosCase {
    std::string name;
    std::string source;
};

// Отрицательный пример: разбор проходит, а анализ выдаёт ровно эти сообщения
// (в формате "строка:столбец: текст", в порядке возрастания позиции).
struct NegCase {
    std::string name;
    std::string source;
    std::vector<std::string> errors;
};

inline std::vector<PosCase> pos_cases() {
    return {
        {"minimal function",
         R"(function f(a: int) returns r: int {
    r = a;
}
)"},
        {"local types are inferred from the first assignment",
         R"(function f() returns r: int uses x, y {
    x = 1;
    y = x + 2;
    r = y;
}
)"},
        {"array update infers the array type",
         R"(function f(n: int) returns r: int uses a {
    a[0] = n;
    r = a[0];
}
)"},
        {"tuple assignment infers targets",
         R"(function g() returns a: int, b: int { a = 1; b = 2; }
function f() returns r: int uses x, y {
    x, y = g();
    r = x + y;
}
)"},
        {"formula with a quantifier, calls and length",
         R"(all_pos(a: int[]) => forall(i: int | a[i] > 0)
function f(a: int[]) returns r: int {
    assert all_pos(a);
    r = length(a);
}
)"},
        {"requires and ensures see parameters and results",
         R"(function f(a: int) requires a > 0 returns r: int ensures r >= a {
    r = a;
}
)"},
        {"explicit local type",
         R"(function f(a: int) returns r: int uses t: int {
    t = a + 1;
    r = t;
}
)"},
        {"minmax and normalize",
         R"(function minmax(a: int[]) requires length(a) > 0 returns mn: int, mx: int uses i {
    mn = a[0];
    mx = a[0];
    i = 1;
    while (i < length(a)) {
        if (a[i] < mn) mn = a[i];
        if (a[i] > mx) mx = a[i];
        i = i + 1;
    }
}
function normalize(a: int[]) requires length(a) >= 2 returns b: int[] uses mn, mx {
    b = a;
    mn, mx = minmax(b);
    if (mx != mn) { b[0] = mn; b[1] = mx; }
}
)"},
    };
}

inline std::vector<NegCase> neg_cases() {
    return {
        {"unknown name",
         R"(function f(a: int) returns r: int {
    r = nope;
}
)",
         {"2:9: unknown name 'nope'"}},
        {"unknown function",
         R"(function f() returns r: int {
    r = g(1);
}
)",
         {"2:9: unknown function 'g'"}},
        {"variable used as a function",
         R"(function f(a: int) returns r: int {
    r = a(1);
}
)",
         {"2:9: 'a' is a variable, not a function"}},
        {"duplicate parameter",
         R"(function f(a: int, a: int) returns r: int {
    r = a;
}
)",
         {"1:20: 'a' is already declared as a parameter at 1:12"}},
        {"duplicate local",
         R"(function f() returns r: int uses x: int, x: int {
    r = 0;
}
)",
         {"1:42: 'x' is already declared as a local variable at 1:34"}},
        {"duplicate function",
         R"(function f() returns r: int { r = 1; }
function f() returns s: int { s = 2; }
)",
         {"2:1: 'f' is already declared as a function at 1:1"}},
        {"type mismatch in assignment",
         R"(function f() returns b: int[] {
    b = 1;
}
)",
         {"2:9: type mismatch in assignment to 'b': expected int[], got int"}},
        {"type mismatch in argument",
         R"(function g(x: int[]) returns y: int { y = length(x); }
function f() returns r: int {
    r = g(5);
}
)",
         {"3:11: type mismatch in argument 1 of 'g': expected int[], got int"}},
        {"wrong number of arguments",
         R"(function g(x: int) returns y: int { y = x; }
function f() returns r: int {
    r = g(1, 2);
}
)",
         {"3:9: function 'g' expects 1 argument(s), got 2"}},
        {"assign to a parameter",
         R"(function f(a: int) returns r: int {
    a = 3;
    r = a;
}
)",
         {"2:5: cannot assign to parameter 'a': parameters are read-only"}},
        {"assign to an element of a parameter",
         R"(function f(a: int[]) returns r: int {
    a[0] = 5;
    r = 0;
}
)",
         {"2:5: cannot assign to an element of parameter 'a': parameters are read-only"}},
        {"indexing an int",
         R"(function f(a: int) returns r: int {
    r = a[0];
}
)",
         {"2:9: cannot index a value of type int (only int[] values can be indexed)"}},
        {"formula used as a value",
         R"(p(x: int) => x > 0
function f() returns r: int {
    r = p(1);
}
)",
         {"3:9: 'p' is a formula: formulas can only be used in predicates"}},
        {"function used as a predicate",
         R"(function g(x: int) returns y: int { y = x; }
function f() returns r: int {
    assert g(1);
    r = 0;
}
)",
         {"3:12: 'g' is a function, not a formula: only formulas can be used as predicates"}},
        {"cannot infer a local type",
         R"(function f() returns r: int uses x {
    r = 0;
}
)",
         {"1:34: cannot infer the type of local variable 'x'"}},
        {"multiple results used in an expression",
         R"(function g() returns a: int, b: int { a = 1; b = 2; }
function f() returns r: int {
    r = g();
}
)",
         {"3:9: function 'g' returns 2 values and cannot be used in an expression: use a tuple assignment"}},
        {"wrong number of tuple targets",
         R"(function g() returns a: int, b: int { a = 1; b = 2; }
function f() returns r: int uses x, y, z {
    x, y, z = g();
    r = x;
}
)",
         {"3:5: function 'g' returns 2 value(s), but 3 target(s) given"}},
        {"quantifier hides a parameter",
         R"(function f(a: int) returns r: int {
    assert forall(a: int | a > 0);
    r = 0;
}
)",
         {"2:19: quantifier variable 'a' hides a parameter of the same name declared at 1:12"}},
        {"local is not visible in requires",
         R"(function f(a: int) requires t > 0 returns r: int uses t: int {
    t = a;
    r = t;
}
)",
         {"1:29: 't' is a local variable and is not visible in requires: only parameters can be used there"}},
        {"contradictory inference",
         R"(function f(a: int[]) returns r: int uses x {
    x = 1;
    x = a;
    r = x;
}
)",
         {"3:9: type mismatch in assignment to 'x': expected int, got int[]"}},
        {"several errors are reported together",
         R"(function f(a: int) returns r: int {
    r = a + nope1;
    b = nope2;
}
)",
         {"2:13: unknown name 'nope1'", "3:5: unknown name 'b'", "3:9: unknown name 'nope2'"}},
    };
}

}  // namespace funny::sema_tests
