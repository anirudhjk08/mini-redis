#pragma once

// A thin layer over sockets so the rest of the program does not care about the OS.
// Windows: Winsock2 (link with ws2_32). Linux/macOS: POSIX sockets.

#include <string>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#endif

namespace net {

#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
#else
using SocketHandle = int;
constexpr SocketHandle kInvalidSocket = -1;
#endif

// Starts Winsock (WSAStartup) the first time it is called; cleanup (WSACleanup) happens
// automatically at program exit. Safe to call many times. No-op outside Windows.
bool initialize();

// Listens on 127.0.0.1:port. Port 0 means "let the OS choose a free port".
SocketHandle listenOn(unsigned short port, std::string& error);
unsigned short localPort(SocketHandle socket);

// Connects to host:port over IPv4.
SocketHandle connectTo(const std::string& host, unsigned short port, std::string& error);

SocketHandle acceptClient(SocketHandle listener);
void closeSocket(SocketHandle socket);

// Waits up to timeoutMs for data (or a new connection). >0 ready, 0 timeout, <0 error.
int waitReadable(SocketHandle socket, int timeoutMs);

bool sendAll(SocketHandle socket, const std::string& data);   // loops until everything is sent
int receiveSome(SocketHandle socket, char* buffer, int length);  // >0 bytes, 0 closed, <0 error

// Reads one '\n'-terminated line (the '\r' is stripped). `pending` keeps bytes that were
// received but belong to the next line, so reuse the same string for the whole connection.
bool readLine(SocketHandle socket, std::string& pending, std::string& line);

std::string lastErrorText();

// RAII owner of a socket: the destructor closes it, so we cannot forget.
class Socket {
public:
    Socket() = default;
    explicit Socket(SocketHandle handle) : handle_(handle) {}
    ~Socket() { reset(); }

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    Socket(Socket&& other) noexcept : handle_(other.handle_) { other.handle_ = kInvalidSocket; }
    Socket& operator=(Socket&& other) noexcept {
        if (this != &other) {
            reset();
            handle_ = other.handle_;
            other.handle_ = kInvalidSocket;
        }
        return *this;
    }

    SocketHandle get() const { return handle_; }
    bool valid() const { return handle_ != kInvalidSocket; }

    void reset() {
        if (handle_ != kInvalidSocket) {
            closeSocket(handle_);
            handle_ = kInvalidSocket;
        }
    }

private:
    SocketHandle handle_ = kInvalidSocket;
};

}  // namespace net
