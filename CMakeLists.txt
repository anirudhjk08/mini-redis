cmake_minimum_required(VERSION 3.16)
project(MiniRedis VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# UNSAFE demo switch: turns every lock in Store into a no-op.
# Used only for the "break it and explain" drill. Never ship with this ON.
option(MINI_REDIS_NO_LOCKING "UNSAFE: disable locking in Store (demo only)" OFF)

find_package(Threads REQUIRED)

# ---- core library: everything except the programs' main() functions ----
add_library(mini_redis_core
    src/parser.cpp
    src/store.cpp
    src/executor.cpp
    src/net.cpp
    src/server.cpp)
target_include_directories(mini_redis_core PUBLIC src)
target_link_libraries(mini_redis_core PUBLIC Threads::Threads)

if(WIN32)
    # Winsock2. Works for MinGW (-lws2_32) and MSVC (ws2_32.lib).
    target_link_libraries(mini_redis_core PUBLIC ws2_32)
endif()

if(MINI_REDIS_NO_LOCKING)
    target_compile_definitions(mini_redis_core PRIVATE MINI_REDIS_NO_LOCKING)
    message(WARNING "MINI_REDIS_NO_LOCKING is ON: Store is NOT thread safe in this build")
endif()

if(MINGW)
    # Link the C++ runtime and winpthread INTO the .exe, so it does not depend on
    # libstdc++-6.dll / libwinpthread-1.dll being found (and being the right version) at run time.
    target_link_options(mini_redis_core PUBLIC -static)
endif()

if(MSVC)
    target_compile_options(mini_redis_core PUBLIC /W4)
else()
    target_compile_options(mini_redis_core PUBLIC -Wall -Wextra -Wpedantic)
endif()

# ---- programs ----
add_executable(mini_redis_server src/server_main.cpp)
target_link_libraries(mini_redis_server PRIVATE mini_redis_core)

add_executable(mini_redis_cli src/cli_main.cpp)
target_link_libraries(mini_redis_cli PRIVATE mini_redis_core)

# ---- tests (Catch2 v3, downloaded at configure time; needs git + internet) ----
include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.5.2)
FetchContent_MakeAvailable(Catch2)

enable_testing()

add_executable(unit_tests
    tests/parser_tests.cpp
    tests/store_tests.cpp
    tests/executor_tests.cpp)
target_link_libraries(unit_tests PRIVATE mini_redis_core Catch2::Catch2WithMain)
add_test(NAME unit_tests COMMAND unit_tests)

add_executable(concurrency_tests tests/concurrency_tests.cpp)
target_link_libraries(concurrency_tests PRIVATE mini_redis_core Catch2::Catch2WithMain)
add_test(NAME concurrency_tests COMMAND concurrency_tests)