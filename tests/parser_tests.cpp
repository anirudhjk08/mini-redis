#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>

#include "parser.h"

TEST_CASE("SET parses key and value", "[parser]") {
    const Command c = parseCommand("SET name anirudh");
    CHECK(c.type == CommandType::Set);
    CHECK(c.key == "name");
    CHECK(c.value == "anirudh");
}

TEST_CASE("command names are case-insensitive", "[parser]") {
    const Command c = parseCommand("get name");
    CHECK(c.type == CommandType::Get);
    CHECK(c.key == "name");
}

TEST_CASE("extra spaces are ignored", "[parser]") {
    const Command c = parseCommand("  DEL    user:1  ");
    CHECK(c.type == CommandType::Del);
    CHECK(c.key == "user:1");
}

TEST_CASE("EXISTS and TTL take one key", "[parser]") {
    CHECK(parseCommand("EXISTS k").type == CommandType::Exists);
    CHECK(parseCommand("TTL k").type == CommandType::Ttl);
}

TEST_CASE("EXPIRE parses key and seconds", "[parser]") {
    const Command c = parseCommand("EXPIRE k 10");
    CHECK(c.type == CommandType::Expire);
    CHECK(c.key == "k");
    CHECK(c.seconds == 10);
}

TEST_CASE("bad input becomes Invalid with an error message", "[parser]") {
    const std::string line = GENERATE(as<std::string>{},
        "", "   ", "FOO bar", "SET k", "SET k v extra", "GET", "GET a b",
        "EXPIRE k abc", "EXPIRE k -5", "EXPIRE k", "EXPIRE k 1.5",
        "EXPIRE k 99999999999999999999");
    INFO("line = \"" << line << "\"");
    const Command c = parseCommand(line);
    CHECK(c.type == CommandType::Invalid);
    CHECK_FALSE(c.error.empty());
}
