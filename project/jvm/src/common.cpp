#include "internal.hpp"

#include <algorithm>
#include <cctype>

namespace funny::jvm::detail {

const char* kind_desc(ValueKind kind) { return kind == ValueKind::Array ? kArrayType : "I"; }

bool is_identifier(const std::string& name) {
    if (name.empty()) return false;
    const auto is_lead = [](unsigned char c) { return std::isalpha(c) || c == '_' || c == '$'; };
    const auto is_part = [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '$'; };
    if (!is_lead(static_cast<unsigned char>(name[0]))) return false;
    return std::all_of(name.begin(), name.end(), is_part);
}

std::string array_of() { return method_ref(kArrayClass, "of", "([I)" + std::string(kArrayType)); }

std::string internal_label(int no) { return kLabelPrefix + std::to_string(no); }

MethodInfo make_method(const std::string& access, const std::string& name, const std::string& desc,
                       MethodBuilder& mb, int max_locals, int max_stack) {
    MethodInfo info;
    info.header = ".method " + access + " " + name + desc;
    info.body = mb.finish();
    if (info.body.empty()) info.body = "    return\n";
    info.body += ".limit stack " + std::to_string(max_stack < 1 ? 1 : max_stack) + "\n";
    info.body += ".limit locals " + std::to_string(max_locals < 1 ? 1 : max_locals) + "\n";
    return info;
}

std::string emit_method(const MethodInfo& m) { return m.header + "\n" + m.body + ".end method\n"; }

}
