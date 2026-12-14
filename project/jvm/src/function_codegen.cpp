#include "internal.hpp"

#include <map>
#include <set>
#include <stdexcept>

namespace funny::jvm::detail {

namespace {

constexpr const char* kRetVar = "\x01ret";  // синтетическая переменная под кортеж возврата

// Одна функция Funny -> один public static метод; каждая переменная IR получает свой слот.
class FunctionCodegen {
public:
    FunctionCodegen(const ir::Module& module, const ir::Function& fn, const std::string& class_name,
                    std::vector<std::string>& errors)
        : module_(module), fn_(fn), class_name_(class_name),
          mb_(".method public static " + fn.name + method_descriptor(fn)), errors_(errors) {}

    MethodInfo build() {
        infer_types();
        assign_slots();

        // В начале вызова все переменные, кроме параметров, инициализируются:
        // массивные — пустым ImmutableIntArray, int — нулём.
        for (std::size_t s = fn_.params.size(); s < slot_kinds_.size(); ++s) {
            if (slot_kinds_[s] == ValueKind::Array) {
                mb_.push_int(0);
                mb_.new_int_array();
                mb_.invoke_static(array_of());
                mb_.astore(static_cast<int>(s));
            } else {
                mb_.push_int(0);
                mb_.istore(static_cast<int>(s));
            }
        }

        for (const ir::Instr& instr : fn_.instrs) emit(instr);
        if (!ends_with_return()) {
            std::vector<std::string> values;
            for (const ir::VarDecl& d : fn_.results) values.push_back(d.name);
            emit_return(values);
        }

        // Стек: аргументы вызова, три операнда update или кортеж возврата (ссылка + индекс + значение).
        const int max_stack = static_cast<int>(fn_.params.size()) + 3;
        return make_method("public static", fn_.name, method_descriptor(fn_), mb_,
                           static_cast<int>(slot_kinds_.size()), max_stack);
    }

private:
    const ir::Module& module_;
    const ir::Function& fn_;
    const std::string& class_name_;
    MethodBuilder mb_;
    std::vector<std::string>& errors_;

    std::map<std::string, ValueKind> kinds_;
    std::set<std::string> conflicted_;
    std::map<std::string, int> slots_;
    std::vector<ValueKind> slot_kinds_;
    int label_no_ = 0;

    void error(const std::string& message) {
        const std::string text = "function '" + fn_.name + "': " + message;
        if (errors_.empty() || errors_.back() != text) errors_.push_back(text);
    }

    std::string fresh_label() { return internal_label(++label_no_); }

    // Типы временных переменных IR не объявлены: выводим их фиксированной точкой по инструкциям.
    void infer_types() {
        auto constrain = [&](const std::string& name, ValueKind kind) {
            const auto it = kinds_.find(name);
            if (it == kinds_.end()) {
                kinds_.emplace(name, kind);
                return true;
            }
            if (it->second != kind) conflicted_.insert(name);
            return false;
        };
        auto link = [&](const std::string& a, const std::string& b) {
            bool changed = false;
            const auto ia = kinds_.find(a);
            const auto ib = kinds_.find(b);
            if (ia != kinds_.end() && ib == kinds_.end()) changed |= constrain(b, ia->second);
            if (ib != kinds_.end() && ia == kinds_.end()) changed |= constrain(a, ib->second);
            return changed;
        };

        bool changed = true;
        while (changed) {
            changed = false;
            for (const ir::VarDecl& d : fn_.params) changed |= constrain(d.name, d.kind);
            for (const ir::VarDecl& d : fn_.results) changed |= constrain(d.name, d.kind);
            for (const ir::VarDecl& d : fn_.locals) changed |= constrain(d.name, d.kind);
            for (const ir::Instr& instr : fn_.instrs) {
                std::visit(
                    ast::Overloaded{
                        [&](const ir::Const& i) { changed |= constrain(i.dst, ValueKind::Int); },
                        [&](const ir::Copy& i) { changed |= link(i.dst, i.src); },
                        [&](const ir::Bin& i) {
                            changed |= constrain(i.dst, ValueKind::Int);
                            changed |= constrain(i.lhs, ValueKind::Int);
                            changed |= constrain(i.rhs, ValueKind::Int);
                        },
                        [&](const ir::Un& i) {
                            changed |= constrain(i.dst, ValueKind::Int);
                            changed |= constrain(i.operand, ValueKind::Int);
                        },
                        [&](const ir::Load& i) {
                            changed |= constrain(i.dst, ValueKind::Int);
                            changed |= constrain(i.index, ValueKind::Int);
                            changed |= constrain(i.base, ValueKind::Array);
                        },
                        [&](const ir::Update& i) {
                            changed |= constrain(i.dst, ValueKind::Array);
                            changed |= constrain(i.base, ValueKind::Array);
                            changed |= constrain(i.index, ValueKind::Int);
                            changed |= constrain(i.value, ValueKind::Int);
                        },
                        [&](const ir::IfGoto& i) { changed |= constrain(i.cond, ValueKind::Int); },
                        [&](const ir::Ret& i) {
                            for (std::size_t k = 0; k < i.values.size() && k < fn_.results.size(); ++k)
                                changed |= constrain(i.values[k], fn_.results[k].kind);
                        },
                        [&](const ir::Call& i) {
                            const ir::Function* callee = i.callee == "length" ? nullptr : module_.find(i.callee);
                            if (!callee) {
                                for (const std::string& d : i.dsts) changed |= constrain(d, ValueKind::Int);
                                return;
                            }
                            for (std::size_t k = 0; k < i.args.size() && k < callee->params.size(); ++k)
                                changed |= link(i.args[k], callee->params[k].name);
                            for (std::size_t k = 0; k < i.dsts.size() && k < callee->results.size(); ++k)
                                changed |= constrain(i.dsts[k], callee->results[k].kind);
                        },
                        [](const auto&) {},
                    },
                    instr);
            }
        }
        for (const std::string& name : conflicted_)
            error("variable '" + name + "' is used with both int and int[] values");
    }

    void assign_slots() {
        auto add = [&](const std::string& name, ValueKind kind) {
            if (name.empty() || slots_.count(name)) return;
            slots_.emplace(name, static_cast<int>(slot_kinds_.size()));
            slot_kinds_.push_back(kind);
        };
        for (const ir::VarDecl& d : fn_.params) add(d.name, d.kind);
        for (const ir::VarDecl& d : fn_.results) add(d.name, d.kind);
        for (const ir::VarDecl& d : fn_.locals) add(d.name, d.kind);
        for (const auto& [name, kind] : kinds_) add(name, kind);
        add(kRetVar, ValueKind::Array);
    }

    ValueKind kind(const std::string& name) const {
        const auto it = kinds_.find(name);
        return it == kinds_.end() ? ValueKind::Int : it->second;
    }

    int slot(const std::string& name) const {
        const auto it = slots_.find(name);
        if (it == slots_.end()) throw std::runtime_error("variable '" + name + "' has no slot");
        return it->second;
    }

    void load(const std::string& name) {
        if (kind(name) == ValueKind::Array) mb_.aload(slot(name));
        else mb_.iload(slot(name));
    }

    void store(const std::string& name) {
        if (kind(name) == ValueKind::Array) mb_.astore(slot(name));
        else mb_.istore(slot(name));
    }

    // Возврат: одно значение — как есть; кортеж — int[] в порядке returns.
    void emit_return(const std::vector<std::string>& values) {
        if (fn_.results.empty()) {
            mb_.raw("return");
            return;
        }
        if (values.size() == 1) {
            load(values[0]);
            mb_.raw(fn_.results[0].kind == ValueKind::Array ? "areturn" : "ireturn");
            return;
        }
        mb_.push_int(static_cast<std::int32_t>(values.size()));
        mb_.new_int_array();
        mb_.astore(slot(kRetVar));
        for (std::size_t k = 0; k < values.size(); ++k) {
            mb_.aload(slot(kRetVar));
            mb_.push_int(static_cast<std::int32_t>(k));
            load(values[k]);
            mb_.raw("iastore");
        }
        mb_.aload(slot(kRetVar));
        mb_.raw("areturn");
    }

    bool ends_with_return() const {
        if (fn_.instrs.empty()) return false;
        const auto* r = std::get_if<ir::Ret>(&fn_.instrs.back());
        return r && r->values.size() == fn_.results.size();
    }

    void emit(const ir::Instr& instr) {
        std::visit(
            ast::Overloaded{
                [&](const ir::Const& i) {
                    mb_.push_int(static_cast<std::int32_t>(i.value));
                    store(i.dst);
                },
                [&](const ir::Copy& i) {
                    load(i.src);
                    store(i.dst);
                },
                [&](const ir::Bin& i) { emit_bin(i); },
                [&](const ir::Un& i) {
                    load(i.operand);
                    if (i.op == ir::UnOp::Neg) {
                        mb_.raw("ineg");
                    } else {
                        // not x: на 0/1 даёт 1/0
                        mb_.push_int(1);
                        mb_.raw("ixor");
                    }
                    store(i.dst);
                },
                [&](const ir::Load& i) {
                    load(i.base);
                    load(i.index);
                    mb_.invoke_virtual(method_ref(kArrayClass, "get", "(I)I"));
                    store(i.dst);
                },
                [&](const ir::Update& i) {
                    load(i.base);
                    load(i.index);
                    load(i.value);
                    mb_.invoke_virtual(method_ref(kArrayClass, "with", "(II)" + std::string(kArrayType)));
                    store(i.dst);
                },
                [&](const ir::Goto& i) { mb_.branch("goto", i.target); },
                [&](const ir::IfGoto& i) {
                    load(i.cond);
                    mb_.branch("ifne", i.target);
                },
                [&](const ir::Call& i) { emit_call(i); },
                [&](const ir::Ret& i) { emit_return(i.values); },
                [&](const ir::Label& i) { mb_.place_label(i.name); },
            },
            instr);
    }

    void emit_bin(const ir::Bin& i) {
        using ir::BinOp;
        if (i.op == BinOp::Add || i.op == BinOp::Sub || i.op == BinOp::Mul || i.op == BinOp::Div) {
            load(i.lhs);
            load(i.rhs);
            const char* op = "iadd";
            if (i.op == BinOp::Sub) op = "isub";
            else if (i.op == BinOp::Mul) op = "imul";
            else if (i.op == BinOp::Div) op = "idiv";
            mb_.raw(op);
            store(i.dst);
            return;
        }

        // Сравнения и логические операции дают 0/1 через переходы.
        const std::string l_false = fresh_label();
        const std::string l_end = fresh_label();

        if (i.op == BinOp::And || i.op == BinOp::Or) {
            const bool is_and = i.op == BinOp::And;
            load(i.lhs);
            mb_.branch(is_and ? "ifeq" : "ifne", is_and ? l_false : l_end);
            load(i.rhs);
            mb_.branch(is_and ? "ifeq" : "ifne", is_and ? l_false : l_end);
            mb_.push_int(is_and ? 1 : 0);
            mb_.branch("goto", l_end);
            mb_.place_label(l_false);
            mb_.push_int(0);
            mb_.place_label(l_end);
            store(i.dst);
            return;
        }

        const char* jump_to_false = "if_icmpne";
        switch (i.op) {
            case BinOp::Eq: jump_to_false = "if_icmpne"; break;
            case BinOp::Ne: jump_to_false = "if_icmpeq"; break;
            case BinOp::Lt: jump_to_false = "if_icmpge"; break;
            case BinOp::Le: jump_to_false = "if_icmpgt"; break;
            case BinOp::Gt: jump_to_false = "if_icmple"; break;
            case BinOp::Ge: jump_to_false = "if_icmplt"; break;
            default: error("unsupported binary operation"); return;
        }
        load(i.lhs);
        load(i.rhs);
        mb_.branch(jump_to_false, l_false);
        mb_.push_int(1);
        mb_.branch("goto", l_end);
        mb_.place_label(l_false);
        mb_.push_int(0);
        mb_.place_label(l_end);
        store(i.dst);
    }

    void emit_call(const ir::Call& i) {
        if (i.callee == "length") {
            if (i.args.size() != 1 || i.dsts.size() != 1) {
                error("malformed call to built-in 'length'");
                return;
            }
            load(i.args[0]);
            mb_.invoke_virtual(method_ref(kArrayClass, "length", "()I"));
            store(i.dsts[0]);
            return;
        }

        const ir::Function* callee = module_.find(i.callee);
        if (!callee) {
            error("unknown function '" + i.callee + "'");
            return;
        }
        if (callee->results.size() > 1) {
            for (const ir::VarDecl& r : callee->results) {
                if (r.kind == ValueKind::Array) {
                    error("function '" + callee->name +
                          "' returns several values including int[]: the int[] tuple ABI carries only ints");
                    return;
                }
            }
        }
        if (callee->results.size() != i.dsts.size() && !(callee->results.size() == 1 && i.dsts.empty())) {
            error("call to '" + callee->name + "' binds " + std::to_string(i.dsts.size()) +
                  " result(s), expected " + std::to_string(callee->results.size()));
            return;
        }

        for (const std::string& a : i.args) load(a);
        mb_.invoke_static(method_ref(class_name_, callee->name, method_descriptor(*callee)));

        if (callee->results.size() == 1) {
            if (i.dsts.empty()) mb_.raw("pop");
            else store(i.dsts[0]);
            return;
        }
        if (callee->results.empty()) return;

        // Многозначный возврат: кортеж int[], порядок элементов = порядок returns.
        mb_.astore(slot(kRetVar));
        for (std::size_t k = 0; k < i.dsts.size(); ++k) {
            mb_.aload(slot(kRetVar));
            mb_.push_int(static_cast<std::int32_t>(k));
            mb_.raw("iaload");
            store(i.dsts[k]);
        }
    }
};

}

MethodInfo compile_function(const ir::Module& module, const ir::Function& fn, const std::string& class_name,
                            std::vector<std::string>& errors) {
    return FunctionCodegen(module, fn, class_name, errors).build();
}

}
