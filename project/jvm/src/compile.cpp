#include "jvm/codegen.hpp"

#include <stdexcept>

#include "internal.hpp"

namespace funny::jvm {

std::string method_descriptor(const ir::Function& fn) {
    std::string out = "(";
    for (const ir::VarDecl& p : fn.params) out += detail::kind_desc(p.kind);
    out += ")";
    if (fn.results.empty()) return out + "V";
    if (fn.results.size() == 1) return out + detail::kind_desc(fn.results[0].kind);
    return out + "[I";
}

Result compile(const ir::Module& module, const Options& options) {
    using namespace detail;
    Result out;
    if (!is_identifier(options.class_name)) {
        out.errors.push_back("invalid class name '" + options.class_name + "'");
        return out;
    }

    std::vector<MethodInfo> methods;
    try {
        for (const ir::Function& fn : module.functions) {
            if (!is_identifier(fn.name)) {
                out.errors.push_back("function name '" + fn.name + "' is not a valid JVM method name");
                continue;
            }
            methods.push_back(compile_function(module, fn, options.class_name, out.errors));
        }
    } catch (const std::exception& e) {
        out.errors.push_back(std::string("bytecode emission failed: ") + e.what());
    }
    if (!out.ok()) return out;

    std::string& text = out.jasmin;
    text += ".class public final " + options.class_name + "\n";
    text += ".super java/lang/Object\n\n";
    for (const MethodInfo& m : methods) text += emit_method(m) + "\n";
    return out;
}

}
