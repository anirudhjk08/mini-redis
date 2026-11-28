#pragma once

#include <string>

enum class CommandType { Set, Get, Del, Exists, Expire, Ttl, Invalid };

struct Command {
    CommandType type = CommandType::Invalid;
    std::string key;
    std::string value;        // only used by SET
    long long seconds = 0;    // only used by EXPIRE
    std::string error;        // only filled when type == Invalid
};
