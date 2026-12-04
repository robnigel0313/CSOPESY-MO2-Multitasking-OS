#include "CustomProgram.h"

#include <algorithm>
#include <charconv>
#include <iomanip>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace {
std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

[[noreturn]] void invalid() {
    throw std::invalid_argument("invalid command");
}

Operand parseOperand(const std::string& token) {
    static const std::regex variable("[A-Za-z_][A-Za-z_0-9]*");
    static const std::regex number("[+-]?[0-9]+");
    if (std::regex_match(token, variable)) {
        return Operand::var(token);
    }
    if (!std::regex_match(token, number)) {
        invalid();
    }
    try {
        return Operand::value(static_cast<std::uint16_t>(
            std::clamp(std::stoll(token), 0LL, 65535LL)));
    } catch (const std::out_of_range&) {
        return Operand::value(token.front() == '-' ? 0 : 65535);
    }
}

std::string readVariable(std::istringstream& input) {
    std::string token;
    if (!(input >> token) || !parseOperand(token).isVariable) {
        invalid();
    }
    return token;
}

std::uint64_t parseAddress(const std::string& token) {
    if (token.size() < 3 || token[0] != '0' || (token[1] != 'x' && token[1] != 'X')) {
        invalid();
    }
    std::uint64_t address = 0;
    const auto end = token.data() + token.size();
    const auto result = std::from_chars(token.data() + 2, end, address, 16);
    if (result.ec != std::errc{} || result.ptr != end) invalid();
    return address;
}

Instruction compileLine(const std::string& line, unsigned depth = 0) {
    static const std::regex print(R"rx(PRINT\s*\(\s*(?:"((?:[^"\\]|\\.)*)"\s*)?(?:\+\s*([A-Za-z_][A-Za-z_0-9]*)\s*)?\))rx");
    std::smatch match;
    if (std::regex_match(line, match, print)) {
        std::istringstream literal('"' + match[1].str() + '"');
        std::string message;
        literal >> std::quoted(message);
        return Instruction::print(message, match[2].str());
    }

    std::istringstream input(line);
    std::string command;
    input >> command;
    if (command == "READ" || command == "WRITE") {
        std::string first, second, extra;
        if (!(input >> first >> second) || (input >> extra)) invalid();
        if (command == "WRITE") {
            return Instruction::write(parseAddress(first), parseOperand(second));
        }
        if (!parseOperand(first).isVariable) invalid();
        return Instruction::read(first, parseAddress(second));
    }

    // FOR([instruction; instruction], repeat_count)
    if (line.compare(0, 3, "FOR") == 0) {
        static const std::regex loop(R"rx(FOR\s*\(\s*\[(.*)\]\s*,\s*([0-9]+)\s*\))rx");
        if (depth >= 3 || !std::regex_match(line, match, loop)) invalid();
        const std::string digits = match[2].str();
        std::uint64_t repeats = 0;
        if (std::from_chars(digits.data(), digits.data() + digits.size(), repeats).ec != std::errc{}) invalid();
        std::vector<Instruction> body;
        for (const auto& inner : splitCustomProgram('"' + match[1].str() + '"')) {
            body.push_back(compileLine(inner, depth + 1));
        }
        return Instruction::loop(std::move(body), repeats);
    }

    if (command == "DECLARE" || command == "ADD" || command == "SUBTRACT") {
        const auto destination = readVariable(input);
        std::string leftToken;
        if (!(input >> leftToken)) {
            invalid();
        }
        auto left = parseOperand(leftToken);
        std::string rightToken;
        std::string extra;
        if (command == "DECLARE") {
            if (left.isVariable || (input >> extra)) {
                invalid();
            }
            return Instruction::declare(destination, left.literal);
        }
        if (!(input >> rightToken) || (input >> extra)) {
            invalid();
        }
        auto right = parseOperand(rightToken);
        if (command == "ADD") {
            return Instruction::add(destination, left, right);
        }
        return Instruction::subtract(destination, left, right);
    }
    if (command == "SLEEP") {
        std::string token;
        std::string extra;
        if (!(input >> token) || (input >> extra) ||
            token.find_first_not_of("0123456789") != std::string::npos) {
            invalid();
        }
        const auto operand = parseOperand(token);
        if (operand.literal > 255) {
            invalid();
        }
        return Instruction::sleep(static_cast<std::uint8_t>(operand.literal));
    }
    invalid();
}
}

std::vector<std::string> splitCustomProgram(const std::string& payload) {
    const auto text = trim(payload);
    if (text.size() < 2 || text.front() != '"' || text.back() != '"') {
        invalid();
    }

    std::vector<std::string> lines;
    std::string instruction;
    bool quoted = false;
    bool escapedDelimiter = false;
    int parentheses = 0;
    int brackets = 0;
    const auto append = [&] {
        auto line = trim(instruction);
        if (line.empty() || lines.size() == 50) {
            invalid();
        }
        lines.push_back(std::move(line));
        instruction.clear();
    };

    for (std::size_t i = 1; i < text.size() - 1; ++i) {
        char ch = text[i];
        if (ch == '\\' && i + 1 < text.size() - 1) {
            const char next = text[i + 1];
            if (next == '"' && (!quoted || escapedDelimiter)) {
                if (!quoted && parentheses == 0) {
                    invalid();
                }
                quoted = !quoted;
                escapedDelimiter = quoted;
                instruction += '"';
                ++i;
                continue;
            }
            instruction += ch;
            instruction += text[++i];
            continue;
        }

        if (ch == '"') {
            if (!quoted && parentheses == 0) {
                invalid();
            }
            if (escapedDelimiter) {
                invalid();
            }
            quoted = !quoted;
        } else if (!quoted) {
            if (ch == '(') ++parentheses;
            if (ch == ')') --parentheses;
            if (ch == '[') ++brackets;
            if (ch == ']') --brackets;
            if (parentheses < 0 || brackets < 0) {
                invalid();
            }
            if (ch == ';' && parentheses == 0 && brackets == 0) {
                append();
                continue;
            }
        }
        instruction += ch;
    }
    if (quoted || parentheses != 0 || brackets != 0) {
        invalid();
    }
    append();
    return lines;
}

std::vector<Instruction> compileMo1Program(const std::vector<std::string>& lines) {
    std::vector<Instruction> program;
    for (const auto& line : lines) {
        program.push_back(compileLine(line));
    }
    return program;
}
