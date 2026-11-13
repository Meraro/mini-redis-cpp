/**
 * @file
 * @brief Entry point for the length-prefixed echo service.
 */
#include "echo_server.hpp"

#include <exception>
#include <iostream>

int main() {
    try {
        EchoServer server("127.0.0.1", 1234);
        server.run();
    } catch (const std::exception& error) {
        std::cerr << "server error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
