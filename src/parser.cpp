#include "parser.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <sstream>
#include <vector>

namespace {

std::vector<std::string> splitWords(const std::string& line) {
    std::vector<std::string> words;
    std::istringstream stream(line);
    std::string word;
    while (stream >> word) {
        words.push_back(word);
    }
    return words;
}

std::string toUpper(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return text;
}

// Accepts only digits ("10", "0"). Rejects "-5", "abc", "", "1.5".
bool parseNonNegativeInt(const std::string& text, long long& out) {
    if (text.empty() || text.size() > 18) {
        return false;  // 18 digits always fits in long long
    }
    for (char c : text) {
        if (!std::isdigit(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    out = std::stoll(text);
    return true;
}

Command makeError(const std::string& message) {
    Command cmd;
    cmd.type = CommandType::Invalid;
    cmd.error = message;
    return cmd;
}

}  // namespace

Command parseCommand(const std::string& line) {
    const std::vector<std::string> words = splitWords(line);
    if (words.empty()) {
        return makeError("empty command");
    }

    const std::string name = toUpper(words[0]);
    const std::size_t argCount = words.size() - 1;
    Command cmd;

    if (name == "SET") {
        if (argCount != 2) {
            return makeError("SET needs exactly 2 arguments: SET key value");
        }
        cmd.type = CommandType::Set;
        cmd.key = words[1];
        cmd.value = words[2];
    } else if (name == "GET" || name == "DEL" || name == "EXISTS" || name == "TTL") {
        if (argCount != 1) {
            return makeError(name + " needs exactly 1 argument: " + name + " key");
        }
        cmd.key = words[1];
        if (name == "GET") {
            cmd.type = CommandType::Get;
        } else if (name == "DEL") {
            cmd.type = CommandType::Del;
        } else if (name == "EXISTS") {
            cmd.type = CommandType::Exists;
        } else {
            cmd.type = CommandType::Ttl;
        }
    } else if (name == "EXPIRE") {
        if (argCount != 2) {
            return makeError("EXPIRE needs exactly 2 arguments: EXPIRE key seconds");
        }
        long long seconds = 0;
        if (!parseNonNegativeInt(words[2], seconds)) {
            return makeError("EXPIRE seconds must be a non-negative integer");
        }
        cmd.type = CommandType::Expire;
        cmd.key = words[1];
        cmd.seconds = seconds;
    } else {
        return makeError("unknown command '" + words[0] + "'");
    }

    return cmd;
}
