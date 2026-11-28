#include "net.h"

#include <cerrno>
#include <cstddef>
#include <cstring>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace net {

namespace {

#ifdef _WIN32
using SockLen = int;
constexpr int kSendFlags = 0;
#else
using SockLen = socklen_t;
#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;  // do not die with SIGPIPE if the peer vanished
#else
constexpr int kSendFlags = 0;
#endif
#endif

}  // namespace

bool initialize() {
#ifdef _WIN32
    // RAII: the constructor runs WSAStartup once, the destructor runs WSACleanup at exit.
    struct WinsockGuard {
        bool ok = false;
        WinsockGuard() {
            WSADATA data;
            ok = (WSAStartup(MAKEWORD(2, 2), &data) == 0);
        }
        ~WinsockGuard() {
            if (ok) {
                WSACleanup();
            }
        }
    };
    static WinsockGuard guard;  // thread-safe one-time initialization (C++11)
    return guard.ok;
#else
    return true;
#endif
}

std::string lastErrorText() {
#ifdef _WIN32
    return "WSA error " + std::to_string(WSAGetLastError());
#else
    return std::strerror(errno);
#endif
}

void closeSocket(SocketHandle socket) {
    if (socket == kInvalidSocket) {
        return;
    }
#ifdef _WIN32
    ::closesocket(socket);
#else
    ::close(socket);
#endif
}

SocketHandle listenOn(unsigned short port, std::string& error) {
    if (!initialize()) {
        error = "WSAStartup failed";
        return kInvalidSocket;
    }

    SocketHandle sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == kInvalidSocket) {
        error = "socket() failed: " + lastErrorText();
        return kInvalidSocket;
    }

#ifndef _WIN32
    // Lets us restart the server right away. NOT used on Windows, where SO_REUSEADDR
    // has a different (unsafe) meaning: it lets another program share our port.
    int yes = 1;
    ::setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif

    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // 127.0.0.1: reachable only from this machine

    if (::bind(sock, reinterpret_cast<const sockaddr*>(&addr), static_cast<SockLen>(sizeof(addr))) != 0) {
        error = "bind() failed (is the port already in use?): " + lastErrorText();
        closeSocket(sock);
        return kInvalidSocket;
    }
    if (::listen(sock, SOMAXCONN) != 0) {
        error = "listen() failed: " + lastErrorText();
        closeSocket(sock);
        return kInvalidSocket;
    }
    return sock;
}

unsigned short localPort(SocketHandle socket) {
    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    SockLen length = static_cast<SockLen>(sizeof(addr));
    if (::getsockname(socket, reinterpret_cast<sockaddr*>(&addr), &length) != 0) {
        return 0;
    }
    return ntohs(addr.sin_port);
}

SocketHandle connectTo(const std::string& host, unsigned short port, std::string& error) {
    if (!initialize()) {
        error = "WSAStartup failed";
        return kInvalidSocket;
    }

    addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    const std::string portText = std::to_string(port);
    addrinfo* results = nullptr;
    if (::getaddrinfo(host.c_str(), portText.c_str(), &hints, &results) != 0) {
        error = "could not resolve host '" + host + "'";
        return kInvalidSocket;
    }

    SocketHandle connected = kInvalidSocket;
    for (addrinfo* p = results; p != nullptr; p = p->ai_next) {
        SocketHandle candidate = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (candidate == kInvalidSocket) {
            continue;
        }
        if (::connect(candidate, p->ai_addr, static_cast<SockLen>(p->ai_addrlen)) == 0) {
            connected = candidate;
            break;
        }
        closeSocket(candidate);
    }
    ::freeaddrinfo(results);

    if (connected == kInvalidSocket) {
        error = "connect() to " + host + ":" + portText + " failed: " + lastErrorText();
    }
    return connected;
}

SocketHandle acceptClient(SocketHandle listener) {
    return ::accept(listener, nullptr, nullptr);
}

int waitReadable(SocketHandle socket, int timeoutMs) {
#ifndef _WIN32
    if (socket >= FD_SETSIZE) {
        return -1;  // select() cannot handle descriptors this large
    }
#endif
    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(socket, &readSet);

    timeval timeout;
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;

#ifdef _WIN32
    const int result = ::select(0, &readSet, nullptr, nullptr, &timeout);  // first argument ignored
#else
    const int result = ::select(socket + 1, &readSet, nullptr, nullptr, &timeout);
    if (result < 0 && errno == EINTR) {
        return 0;  // interrupted by a signal: treat as a timeout
    }
#endif
    return result;
}

bool sendAll(SocketHandle socket, const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        const int n = static_cast<int>(
            ::send(socket, data.data() + sent, static_cast<int>(data.size() - sent), kSendFlags));
        if (n <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

int receiveSome(SocketHandle socket, char* buffer, int length) {
    return static_cast<int>(::recv(socket, buffer, length, 0));
}

bool readLine(SocketHandle socket, std::string& pending, std::string& line) {
    for (;;) {
        const std::size_t newline = pending.find('\n');
        if (newline != std::string::npos) {
            line = pending.substr(0, newline);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            pending.erase(0, newline + 1);
            return true;
        }
        char buffer[1024];
        const int n = receiveSome(socket, buffer, static_cast<int>(sizeof(buffer)));
        if (n <= 0) {
            return false;
        }
        pending.append(buffer, static_cast<std::size_t>(n));
    }
}

}  // namespace net
