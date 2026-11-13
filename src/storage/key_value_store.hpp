/**
 * @file
 * @brief Common key-to-RedisValue API for the selectable storage backends.
 */
#ifndef KEY_VALUE_STORE_HPP
#define KEY_VALUE_STORE_HPP

#include "hash_table.hpp"
#include "redis_value.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <variant>

/**
 * @brief Own the database and adapt backend-specific operations to a common API.
 * Backend selection happens at construction, not by migrating live data between backends.
 */
class KeyValueStore {
public:
    /** @brief Select outer key storage; this does not select SortedSet's internal name index. */
    enum class Backend { Map, HashTable };

    /** @brief Initialize the chosen backend; an unknown enum value throws invalid_argument. */
    explicit KeyValueStore(Backend backend = Backend::HashTable);

    /** @brief Borrow the actual stored value; return nullptr without creating a missing key. */
    [[nodiscard]] RedisValue* get(std::string_view key);
    /** @brief Borrow a read-only value; do not retain across mutation or destruction. */
    [[nodiscard]] const RedisValue* get(std::string_view key) const;
    /** @brief Take key/value ownership and replace any previous type, including an entire SortedSet. */
    void set(std::string key, RedisValue value);
    /** @brief Remove a key and its value regardless of type; report whether it existed. */
    [[nodiscard]] bool erase(std::string_view key);
    /** @brief Check key existence independently of value content or type. */
    [[nodiscard]] bool exists(std::string_view key) const;
    /** @brief Count outer database keys, not the members inside stored collections. */
    [[nodiscard]] std::size_t size() const noexcept;
    /** @brief Destroy all stored keys and values. */
    void clear() noexcept;

    /** @brief Advance incremental hash migration; the map backend needs no maintenance step. */
    void maintenanceStep() noexcept;

private:
    static constexpr std::size_t kRehashWorkBudget = 16;
    using Map = std::map<std::string, RedisValue, std::less<>>;
    std::variant<Map, HashTable> store_;
};

#endif
