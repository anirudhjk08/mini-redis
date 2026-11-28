#include "executor.h"

#include <optional>

#include "parser.h"

namespace {

std::string integerReply(long long value) {
    return "(integer) " + std::to_string(value);
}

}  // namespace

std::string executeCommand(Store& store, const Command& cmd) {
    switch (cmd.type) {
        case CommandType::Set:
            store.set(cmd.key, cmd.value);
            return "OK";
        case CommandType::Get: {
            const std::optional<std::string> value = store.get(cmd.key);
            return value.has_value() ? *value : std::string("(nil)");
        }
        case CommandType::Del:
            return integerReply(store.del(cmd.key) ? 1 : 0);
        case CommandType::Exists:
            return integerReply(store.exists(cmd.key) ? 1 : 0);
        case CommandType::Expire:
            return integerReply(store.expire(cmd.key, cmd.seconds) ? 1 : 0);
        case CommandType::Ttl:
            return integerReply(store.ttl(cmd.key));
        case CommandType::Invalid:
            return "ERR " + cmd.error;
    }
    return "ERR internal error";
}

std::string handleLine(Store& store, const std::string& line) {
    return executeCommand(store, parseCommand(line));
}
