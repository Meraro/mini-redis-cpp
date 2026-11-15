/**
 * @file
 * @brief Common key-to-RedisValue API for the selectable storage backends.
 */
#ifndef KEY_VALUE_STORE_HPP
#define KEY_VALUE_STORE_HPP

#include "hash_table.hpp"
#include "redis_value.hpp"
#include "expiration_queue.hpp"
#include <cstdint>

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
    using Clock = ExpirationQueue::Clock;
    using TimePoint = Clock::time_point;
    /** @brief Select outer key storage; this does not select SortedSet's internal name index. */
    enum class Backend { Map, HashTable };

    /** @brief Initialize the chosen backend; an unknown enum value throws invalid_argument. */
    explicit KeyValueStore(Backend backend = Backend::HashTable);

    /** @brief Borrow a live value; lazily remove an expired key and return nullptr. */
    [[nodiscard]] RedisValue* get(std::string_view key, TimePoint now = Clock::now());
    /** @brief Borrow a live read-only value; expired keys are hidden without mutation. */
    [[nodiscard]] const RedisValue* get(std::string_view key, TimePoint now = Clock::now()) const;
    /** @brief Replace any previous value and remove its TTL only after successful storage. */
    void set(std::string key, RedisValue value);
    /** @brief Remove a key and its value regardless of type; report whether it existed. */
    [[nodiscard]] bool erase(std::string_view key, TimePoint now = Clock::now());
    /** @brief Check key existence independently of value content or type. */
    [[nodiscard]] bool exists(std::string_view key, TimePoint now = Clock::now()) const;
    /** @brief Count live database keys; O(number of TTL schedules), excluding expired keys. */
    [[nodiscard]] std::size_t size(TimePoint now = Clock::now()) const noexcept;
    /** @brief Destroy all stored keys and values. */
    void clear() noexcept;

    /** @brief Advance incremental hash migration; the map backend needs no maintenance step. */
    void maintenanceStep() noexcept;

    /** @brief Set a relative TTL; nonpositive durations delete an existing live key. */
    bool expire(std::string_view key, std::chrono::milliseconds ttl, TimePoint now = Clock::now());
    /** @brief Remaining milliseconds; -2 means absent, -1 means no expiration. */
    [[nodiscard]] std::int64_t ttl(std::string_view key, TimePoint now = Clock::now()) const;
    bool persist(std::string_view key, TimePoint now = Clock::now());
    /** @brief Delete at most budget due keys; zero budget does no work. */
    std::size_t processExpired(TimePoint now, std::size_t budget);
    [[nodiscard]] std::optional<TimePoint> nextExpiration() const noexcept;

private:
    static constexpr std::size_t kRehashWorkBudget = 16;
    using Map = std::map<std::string, RedisValue, std::less<>>;
    std::variant<Map, HashTable> store_;
    ExpirationQueue expirations_;
    [[nodiscard]] bool isExpired(std::string_view key, TimePoint now) const noexcept;
    bool eraseStored(std::string_view key);
};

#endif
