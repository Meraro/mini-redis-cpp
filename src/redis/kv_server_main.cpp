#include "kv_server.hpp"
#include "utility.hpp"

#include <exception>
#include <iostream>

int main(int argc, char* argv[]) {
    try {
        if (argc > 2) {
            throw std::invalid_argument("Usage: kv_server [port]");
        }
        const auto port = argc == 2 ? dev::parsePort(argv[1]) : 1234;
        KvServer server("127.0.0.1", port);
        server.run();
    } catch (const std::exception& error) {
        std::cerr << "server error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
