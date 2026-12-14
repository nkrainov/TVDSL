#include "lexer/lexer.hpp"

#include <cstdio>
#include <stdexcept>
#include <type_traits>

#include "automata/dfa_serialization.hpp"

namespace funny::lexer {

static_assert(std::is_same_v<automata::RuleId, token::Kind>);

namespace {

std::string describe_byte(unsigned char c) {
    char buf[64];
    if (c >= 128) std::snprintf(buf, sizeof buf, "non-ASCII byte 0x%02X", c);
    else if (c > 32 && c < 127) std::snprintf(buf, sizeof buf, "unexpected character '%c'", c);
    else std::snprintf(buf, sizeof buf, "unexpected byte 0x%02X", c);
    return buf;
}

}

Lexer::Lexer(automata::Dfa dfa) : dfa_(std::move(dfa)) {
    dfa_.validate();
    if (dfa_.accept(dfa_.start()) != automata::kNoRule)
        throw std::invalid_argument("lexer: DFA start state is accepting (a rule accepts the empty string)");
}

Lexer Lexer::from_text(std::string_view serialized_dfa) {
    return Lexer(automata::deserialize(serialized_dfa));
}

LexResult Lexer::tokenize(std::string_view input) const {
    LexResult result;
    const std::size_t n = input.size();
    const automata::StateId trap = dfa_.trap();

    // Стрелка импликации «->» (U+2192, байты E2 86 92) вне алфавита ДКА:
    // она обозначает тот же токен, что и записанная ASCII-последовательностью "->".
    automata::RuleId unicode_arrow = automata::kNoRule;
    {
        automata::StateId s = dfa_.next(dfa_.start(), static_cast<unsigned char>('-'));
        s = dfa_.next(s, static_cast<unsigned char>('>'));
        unicode_arrow = dfa_.accept(s);
    }

    std::size_t pos = 0, line = 1, column = 1;
    while (pos < n) {
        if (unicode_arrow != automata::kNoRule && pos + 2 < n &&
            static_cast<unsigned char>(input[pos]) == 0xE2 &&
            static_cast<unsigned char>(input[pos + 1]) == 0x86 &&
            static_cast<unsigned char>(input[pos + 2]) == 0x92) {
            constexpr std::string_view arrow = "->";
            result.tokens.push_back(token::Token{unicode_arrow, arrow, pos, line, column});
            pos += 3;
            ++column;
            continue;
        }

        // Комментарий — всё до конца строки, включая байты вне алфавита ДКА (не-ASCII).
        if (pos + 1 < n && input[pos] == '/' && input[pos + 1] == '/') {
            const std::size_t end = input.find('\n', pos);
            if (end == std::string_view::npos) break;
            pos = end;  // сам перевод строки обработается как пробел
            continue;
        }

        automata::StateId state = dfa_.start();
        automata::RuleId last_rule = automata::kNoRule;
        std::size_t last_end = pos;

        for (std::size_t p = pos; p < n;) {
            state = dfa_.next(state, static_cast<unsigned char>(input[p]));
            if (state == trap) break;
            ++p;
            const automata::RuleId r = dfa_.accept(state);
            if (r != automata::kNoRule) {
                last_rule = r;
                last_end = p;
            }
        }

        if (last_rule == automata::kNoRule) {
            const auto byte = static_cast<unsigned char>(input[pos]);
            result.error = LexError{pos, line, column, byte, describe_byte(byte)};
            return result;
        }

        const std::string_view lexeme = input.substr(pos, last_end - pos);
        if (!dfa_.rules()[static_cast<std::size_t>(last_rule)].skip)
            result.tokens.push_back(token::Token{last_rule, lexeme, pos, line, column});

        for (char ch : lexeme) {
            if (ch == '\n') { ++line; column = 1; }
            else ++column;
        }
        pos = last_end;
    }
    return result;
}

}