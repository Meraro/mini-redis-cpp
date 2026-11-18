/**
 * @file
 * @brief RESP server entry point with storage and value-reclamation options.
 */
#include "kv_server.hpp"
#include "utility.hpp"

#include <charconv>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace {
constexpr const char* usage =
    "Usage: kv_server [port] [hash|map] [--reclaim sync|async] "
    "[--workers N] [--queue-capacity N]";

struct Options {
    std::uint16_t port = 1234;
    KeyValueStore::Backend backend = KeyValueStore::Backend::HashTable;
    ReclaimOptions reclaim;
};

// Require a complete positive decimal size; reject signs, overflow and trailing bytes.
std::size_t parsePositiveSize(std::string_view text) {
    std::size_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || value == 0) {
        throw std::invalid_argument("Worker count and queue capacity must be positive integers");
    }
    return value;
}

Options parseOptions(int argc, char* argv[]) {
    Options options;
    int positional = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--reclaim" || arg == "--workers" || arg == "--queue-capacity") {
            if (++i == argc) throw std::invalid_argument(usage);
            const std::string_view value = argv[i];
            if (arg == "--reclaim") {
                if (value == "sync") options.reclaim.mode = ReclaimMode::Sync;
                else if (value == "async") options.reclaim.mode = ReclaimMode::Async;
                else throw std::invalid_argument("Reclaim mode must be sync or async");
            } else if (arg == "--workers") {
                options.reclaim.workerCount = parsePositiveSize(value);
            } else {
                options.reclaim.queueCapacity = parsePositiveSize(value);
            }
        } else if (arg.substr(0, 2) == "--") {
            throw std::invalid_argument(usage);
        } else if (positional == 0) {
            options.port = dev::parsePort(arg);
            ++positional;
        } else if (positional == 1) {
            if (arg == "map") options.backend = KeyValueStore::Backend::Map;
            else if (arg != "hash") throw std::invalid_argument("Storage backend must be hash or map");
            ++positional;
        } else {
            throw std::invalid_argument(usage);
        }
    }
    return options;
}
} // namespace

int main(int argc, char* argv[]) {
    try {
        const auto options = parseOptions(argc, argv);
        KvServer server("127.0.0.1", options.port, AF_INET, SOMAXCONN,
                        options.backend, options.reclaim);
        server.run();
    } catch (const std::exception& error) {
        std::cerr << "server error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
