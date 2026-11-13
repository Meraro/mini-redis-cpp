/**
 * @file
 * @brief RESP server entry point with port and hash/map backend selection.
 */
#include "kv_server.hpp"
#include "utility.hpp"

#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

int main(int argc, char* argv[]) {
    try {
        if (argc > 3) {
            throw std::invalid_argument("Usage: kv_server [port] [hash|map]");
        }
        const auto port = argc >= 2 ? dev::parsePort(argv[1]) : 1234;
        auto backend = KeyValueStore::Backend::HashTable;
        if (argc == 3) {
            const std::string_view name = argv[2];
            if (name == "map") {
                backend = KeyValueStore::Backend::Map;
            } else if (name != "hash") {
                throw std::invalid_argument("Storage backend must be hash or map");
            }
        }
        KvServer server("127.0.0.1", port, AF_INET, SOMAXCONN, backend);
        server.run();
    } catch (const std::exception& error) {
        std::cerr << "server error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
