/**
 * @file
 * @brief Measure storage mutation and full reclamation separately, excluding dataset construction.
 */
#include "storage/key_value_store.hpp"

#include <charconv>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {
std::size_t positive(std::string_view text) {
    std::size_t value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || value == 0)
        throw std::invalid_argument("Expected a positive integer");
    return value;
}
}

int main(int argc, char* argv[]) {
    try {
        if (argc != 8) throw std::invalid_argument(
            "Usage: reclamation_bench sync|async hash|map del|set keys members workers capacity");
        const std::string_view mode = argv[1], backend = argv[2], operation = argv[3];
        if ((mode != "sync" && mode != "async") || (backend != "hash" && backend != "map") ||
            (operation != "del" && operation != "set")) throw std::invalid_argument("Invalid option");
        const auto keys = positive(argv[4]), members = positive(argv[5]);
        KeyValueStore store(backend == "hash" ? KeyValueStore::Backend::HashTable : KeyValueStore::Backend::Map,
                            ReclaimOptions{mode == "sync" ? ReclaimMode::Sync : ReclaimMode::Async,
                                           positive(argv[6]), positive(argv[7])});
        // Own key strings outside the measured region; only old-value reclamation is asynchronous.
        std::vector<std::string> names;
        for (std::size_t i = 0; i < keys; ++i) {
            names.push_back("bench:" + std::to_string(i));
            SortedSet set;
            for (std::size_t j = 0; j < members; ++j) {
                (void)set.insert_or_assign(std::to_string(j), static_cast<double>(j));
            }
            store.set(names.back(), RedisValue{std::move(set)});
        }
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        for (const auto& key : names) {
            if (operation == "del") {
                if (!store.erase(key)) throw std::runtime_error("DEL did not remove a key");
            } else {
                store.set(key, RedisValue{std::string{"replacement"}});
            }
        }
        const auto submitted = Clock::now();
        store.waitForReclamation();
        const auto completed = Clock::now();
        const auto ns = [](auto duration) {
            return std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
        };
        std::cout << "{\"mutation_ns\":" << ns(submitted - start)
                  << ",\"drain_ns\":" << ns(completed - submitted)
                  << ",\"total_ns\":" << ns(completed - start) << "}\n";
    } catch (const std::exception& error) {
        std::cerr << "benchmark error: " << error.what() << '\n';
        return 1;
    }
}
