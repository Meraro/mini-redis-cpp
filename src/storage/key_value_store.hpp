#ifndef KEY_VALUE_STORE_HPP
#define KEY_VALUE_STORE_HPP

#include "hash_table.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <variant>

class KeyValueStore {
public:
    enum class Backend { Map, HashTable };

    explicit KeyValueStore(Backend backend = Backend::HashTable);

    // Borrowed pointer; do not retain across mutations or destruction.
    [[nodiscard]] const std::string* get(std::string_view key) const;
    void set(std::string key, std::string value);
    [[nodiscard]] bool erase(std::string_view key);
    [[nodiscard]] bool exists(std::string_view key) const;
    [[nodiscard]] std::size_t size() const noexcept;
    void clear() noexcept;

    // Map has no maintenance work; HashTable advances incremental rehashing.
    void maintenanceStep() noexcept;

private:
    static constexpr std::size_t kRehashWorkBudget = 16;
    using Map = std::map<std::string, std::string, std::less<>>;
    std::variant<Map, HashTable> store_;
};

#endif
