#include <catch2/catch_test_macros.hpp>

#include <string>

#include "executor.h"
#include "store.h"

TEST_CASE("full command flow through handleLine", "[executor]") {
    Store store;
    CHECK(handleLine(store, "SET a 1") == "OK");
    CHECK(handleLine(store, "GET a") == "1");
    CHECK(handleLine(store, "GET missing") == "(nil)");
    CHECK(handleLine(store, "EXISTS a") == "(integer) 1");
    CHECK(handleLine(store, "EXISTS missing") == "(integer) 0");
    CHECK(handleLine(store, "DEL a") == "(integer) 1");
    CHECK(handleLine(store, "DEL a") == "(integer) 0");
}

TEST_CASE("EXPIRE and TTL replies", "[executor]") {
    Store store;
    CHECK(handleLine(store, "EXPIRE a 10") == "(integer) 0");  // key does not exist yet
    CHECK(handleLine(store, "TTL a") == "(integer) -2");
    handleLine(store, "SET a 1");
    CHECK(handleLine(store, "TTL a") == "(integer) -1");
    CHECK(handleLine(store, "EXPIRE a 10") == "(integer) 1");
    const std::string ttl = handleLine(store, "TTL a");
    CHECK((ttl == "(integer) 10" || ttl == "(integer) 9"));
}

TEST_CASE("bad commands produce ERR replies and do not touch the store", "[executor]") {
    Store store;
    CHECK(handleLine(store, "FOO").rfind("ERR ", 0) == 0);
    CHECK(handleLine(store, "SET onlykey").rfind("ERR ", 0) == 0);
    CHECK(handleLine(store, "EXPIRE k abc").rfind("ERR ", 0) == 0);
    CHECK(store.size() == 0);
}
