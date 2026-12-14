#include "jvm/jasmin.hpp"

#include <stdexcept>

namespace funny::jvm {

std::string method_ref(const std::string& owner, const std::string& name, const std::string& desc) {
    return owner + "/" + name + desc;
}

std::string field_ref(const std::string& owner, const std::string& name, const std::string& desc) {
    return owner + "/" + name + " " + desc;
}

void MethodBuilder::place_label(const std::string& name) {
    if (!placed_.insert(name).second) throw std::runtime_error("duplicate label '" + name + "'");
    body_ << name << ":\n";
}

void MethodBuilder::branch(const std::string& opcode, const std::string& target) {
    referenced_.insert(target);
    raw(opcode + " " + target);
}

void MethodBuilder::push_int(std::int32_t value) {
    if (value == -1) raw("iconst_m1");
    else if (value >= 0 && value <= 5) raw("iconst_" + std::to_string(value));
    else if (value >= -128 && value <= 127) raw("bipush " + std::to_string(value));
    else if (value >= -32768 && value <= 32767) raw("sipush " + std::to_string(value));
    else raw("ldc " + std::to_string(value));
}

std::string MethodBuilder::finish() {
    for (const std::string& label : referenced_)
        if (!placed_.count(label)) throw std::runtime_error("undefined label '" + label + "'");
    return body_.str();
}

}
