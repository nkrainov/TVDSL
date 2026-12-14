#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>

namespace funny::jvm {

// Ссылка на метод в синтаксисе Jasmin: owner/name/desc.
std::string method_ref(const std::string& owner, const std::string& name, const std::string& desc);

// Ссылка на поле в синтаксисе Jasmin: owner/name desc.
std::string field_ref(const std::string& owner, const std::string& name, const std::string& desc);

// Собирает текст одного метода на Jasmin: инструкции пишутся построчно, метки
// проверяются при finish().
class MethodBuilder {
public:
    explicit MethodBuilder(std::string header) : header_(std::move(header)) {}

    const std::string& header() const { return header_; }

    void place_label(const std::string& name);
    void branch(const std::string& opcode, const std::string& target);

    void raw(const std::string& instruction) { body_ << "    " << instruction << "\n"; }
    void iload(int slot) { local("iload", slot); }
    void istore(int slot) { local("istore", slot); }
    void aload(int slot) { local("aload", slot); }
    void astore(int slot) { local("astore", slot); }

    void push_int(std::int32_t value);
    void new_int_array() { raw("newarray int"); }

    void invoke_static(const std::string& ref) { raw("invokestatic " + ref); }
    void invoke_virtual(const std::string& ref) { raw("invokevirtual " + ref); }

    std::string finish();

private:
    void local(const std::string& opcode, int slot) {
        if (slot < 0) throw std::runtime_error("invalid local slot");
        raw(opcode + " " + std::to_string(slot));
    }

    std::string header_;
    std::ostringstream body_;
    std::set<std::string> referenced_;
    std::set<std::string> placed_;
};

}
