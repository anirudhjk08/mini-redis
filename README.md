# Mini Redis

A small in-memory key-value store with a TCP server, written in C++17. It speaks a
simple line-based text protocol and supports `SET`, `GET`, `DEL`, `EXISTS`, `EXPIRE`
and `TTL`. It is a learning project: it is inspired by Redis but is **not**
protocol-compatible with it, and I have not benchmarked it.

## Build and run

Requirements: a C++17 compiler (g++ from MinGW-w64 with the *posix* thread model, or
MSVC), CMake 3.16+, and git + internet on the first configure (CMake downloads Catch2).

```
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/mini_redis_server --port 6380 --pool 8
```

In a second terminal:

```
./build/mini_redis_cli 127.0.0.1 6380
mini-redis> SET name anirudh
OK
mini-redis> GET name
anirudh
```

Server options: `--port N` (default 6380), `--pool N` (default 8; `0` = one thread per
client). The server listens on `127.0.0.1` only.

With MSVC: `cmake -S . -B build-msvc`, `cmake --build build-msvc --config Debug`; the
executables are in `build-msvc/Debug/`.

Tested with: *(fill in your `g++ --version` and `cmake --version` after running the tests)*

## Commands

| Command | Reply |
|---|---|
| `SET key value` | `OK` (also clears any expiry on the key) |
| `GET key` | the value, or `(nil)` |
| `DEL key` | `(integer) 1` if a key was removed, else `0` |
| `EXISTS key` | `(integer) 1` or `0` |
| `EXPIRE key seconds` | `(integer) 1` if set, `0` if the key does not exist |
| `TTL key` | seconds left (rounded up), `-1` no expiry, `-2` no such key |

Errors are returned as `ERR <message>`. Keys and values are single words (no spaces).

## Architecture

```
client --TCP--> accept thread --> worker thread (pool, or one per client)
                                     | read bytes, split into lines
                                     v
                                  parseCommand      (parser.cpp)
                                     v
                                  executeCommand    (executor.cpp)
                                     v
                                  Store             (store.cpp: unordered_map + shared_mutex)
                                     ^
                        cleanup thread (removes expired keys)
```

- `parser`: text line -> `Command`. No networking, no storage.
- `Store`: the data and all locking. Knows nothing about sockets or text.
- `executor`: runs a `Command` on a `Store` and formats the reply. Tests call it directly.
- `net`: small wrapper over Winsock2 (Windows) or POSIX sockets, plus an RAII `Socket`.
- `Server`: accept loop and per-connection read/answer loop.

## Concurrency design

- **One mutex type for the data:** `std::shared_mutex`. Reads (`GET`, `EXISTS`, `TTL`,
  `size`) take a shared lock, so many can run at once. Writes (`SET`, `DEL`, `EXPIRE`,
  cleanup) take an exclusive lock.
- **Lazy deletion needs a lock upgrade:** a reader that finds an expired key must erase
  it, which needs a write lock. A shared lock cannot be upgraded, so the code releases
  it, takes the write lock, and checks again before erasing (another thread may have
  replaced the key in between).
- **Background cleanup:** one thread wakes every interval using
  `std::condition_variable::wait_for` and removes expired keys. The condition variable
  lets shutdown wake it immediately instead of waiting out the sleep.
- **Serving clients:** either one thread per connection, or a fixed `ThreadPool`. In both
  modes one thread serves one connection until it closes, so a pool of N serves at most N
  connections at the same time; others wait in the queue.
- **Shutdown:** loops use `select` with a 200 ms timeout so they notice the stop flag;
  threads are joined, not detached.

## Tests

```
cmake --build build
./build/unit_tests
./build/concurrency_tests
```

- `unit_tests`: parser, store (including expiry and the cleanup thread) and executor.
- `concurrency_tests`: many threads hitting one `Store`, and 32 simultaneous TCP clients
  against both server modes, each verifying every reply.

**Breaking it on purpose.** Configure a second build with locking disabled:

```
cmake -S . -B build-nolock -G "MinGW Makefiles" -DMINI_REDIS_NO_LOCKING=ON
cmake --build build-nolock
./build-nolock/concurrency_tests
```

Without locks the behaviour is undefined: it may crash, corrupt data, or occasionally
appear to pass. A passing run does not prove the code is safe.

## Problems I hit and fixed

1. **Empty `CMakeLists.txt` built nothing.**
   - *Symptom:* CMake warned "No project() command is present", `cmake --build` printed nothing, and no `.exe` appeared.
   - *Cause:* the file had no content on disk (unsaved), so CMake saw zero targets.
   - *Fix:* save the file, delete the stale `build/` folder, and reconfigure.

2. **Backslash path failed in Git Bash.**
   - *Symptom:* `.\build\parser_tests.exe` gave "command not found" and the error showed `.buildparser_tests.exe`.
   - *Cause:* bash treats `\` as an escape character, so the slashes disappeared.
   - *Fix:* use forward slashes (`./build/parser_tests.exe`), which work in every shell.

3. **Program exited silently with code 127.**
   - *Symptom:* `unit_tests.exe` printed nothing, not even for `--version`, and `echo $?` showed 127.
   - *Cause:* in Git Bash, `/mingw64/bin` is Git's own folder. Its older `libstdc++-6.dll` was loaded instead of the one that matches my GCC 16.2 compiler, so Windows failed to load the program before `main` ran.
   - *Fix:* put `/c/mingw64/bin` first on the PATH to confirm the cause, then link the C++ runtime statically (`-static` under `if(MINGW)` in CMake) so the `.exe` carries its own copy.

4. **Stale `CMakeLists.txt` caused a misleading Catch2 error.**
   - *Symptom:* `fatal error: catch2/catch_test_macros.hpp: No such file or directory`.
   - *Cause:* the `CMakeLists.txt` on disk was the old version. It never downloaded Catch2 and still built the old `parser_tests` target, while the test source files were already the new Catch2 versions. The missing header was a symptom, not the cause.
   - *Fix:* replace the file with the complete current version and rebuild from scratch. I spotted it because the configure took 1 second instead of 20 and printed no "Found Threads" line.

5. **Red squiggles on Catch2 includes, but the build worked.**
   - *Symptom:* VS Code underlined `#include <catch2/...>` as missing.
   - *Cause:* IntelliSense didn't know about the `build/_deps/` folder where CMake puts Catch2. The compiler knew, because the build succeeded.
   - *Fix:* add those folders to `.vscode/c_cpp_properties.json`.

## Limitations and what I would improve

- Single-word keys and values, and `(nil)` is ambiguous with a stored value `(nil)`. A
  length-prefixed protocol such as RESP would fix both.
- One connection occupies one thread, so a pool of N serves at most N active
  connections. An event loop (epoll / IOCP) would scale better.
- Cleanup scans every key under the write lock, which blocks all clients during the
  scan. Redis samples a few random keys instead.
- One global lock; sharding the map into several independently locked parts would
  reduce contention.
- No persistence yet (an append-only log is the natural next step).
