#include <iostream>
#include <string>

#include "net.h"

// A tiny interactive client: type a command, see the server's reply.
int main(int argc, char** argv) {
    const std::string host = (argc > 1) ? argv[1] : "127.0.0.1";
    const unsigned short port = (argc > 2) ? static_cast<unsigned short>(std::stoi(argv[2])) : 6380;

    std::string error;
    net::Socket socket(net::connectTo(host, port, error));
    if (!socket.valid()) {
        std::cerr << "Could not connect: " << error << "\n";
        return 1;
    }

    std::cout << "Connected to " << host << ":" << port << ". Type commands, or 'quit' to leave.\n";

    std::string pending;
    std::string input;
    std::string reply;
    while (true) {
        std::cout << "mini-redis> " << std::flush;
        if (!std::getline(std::cin, input) || input == "quit" || input == "exit") {
            break;
        }
        if (input.empty()) {
            continue;  // the server ignores blank lines and sends no reply, so do not wait for one
        }
        if (!net::sendAll(socket.get(), input + "\n")) {
            std::cerr << "Connection lost while sending.\n";
            return 1;
        }
        if (!net::readLine(socket.get(), pending, reply)) {
            std::cerr << "Server closed the connection.\n";
            return 1;
        }
        std::cout << reply << "\n";
    }
    return 0;
}
