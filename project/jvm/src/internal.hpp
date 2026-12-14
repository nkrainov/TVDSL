#pragma once

#include <string>
#include <vector>

#include "ir/ir.hpp"
#include "jvm/codegen.hpp"
#include "jvm/jasmin.hpp"

namespace funny::jvm::detail {

using ir::ValueKind;

constexpr const char* kArrayClass = "ImmutableIntArray";
constexpr const char* kArrayType = "LImmutableIntArray;";
constexpr const char* kLabelPrefix = "j_";

const char* kind_desc(ValueKind kind);
bool is_identifier(const std::string& name);

std::string internal_label(int no);

struct MethodInfo {
    std::string header;
    std::string body;
};

MethodInfo make_method(const std::string& access, const std::string& name, const std::string& desc,
                       MethodBuilder& mb, int max_locals, int max_stack);
std::string emit_method(const MethodInfo& m);
std::string array_of();

MethodInfo compile_function(const ir::Module& module, const ir::Function& fn, const std::string& class_name,
                            std::vector<std::string>& errors);


}
