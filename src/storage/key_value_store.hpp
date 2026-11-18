/**
 * @file
 * @brief Common key-to-RedisValue API for the selectable storage backends.
 */
#ifndef KEY_VALUE_STORE_HPP
#define KEY_VALUE_STORE_HPP

#include "hash_table.hpp"
#include "redis_value.hpp"
#include "expiration_queue.hpp"
#include "storage/value_reclaimer.hpp"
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
    explicit KeyValueStore(Backend backend = Backend::HashTable,
                           ReclaimOptions reclaimOptions = {});

    /**
     * @brief Borrow a live value; lazily remove an expired key and return nullptr.
     * Use the same now throughout one command. Do not retain the pointer across mutation or destruction.
     */
    [[nodiscard]] RedisValue* get(std::string_view key, TimePoint now = Clock::now());
    /**
     * @brief Borrow a live read-only value; expired keys are hidden without mutation.
     * Physical cleanup is deferred to a mutable lookup or processExpired.
     * Do not retain the pointer across mutation or destruction.
     */
    [[nodiscard]] const RedisValue* get(std::string_view key, TimePoint now = Clock::now()) const;
    /** @brief Replace any previous value and remove its TTL only after successful storage. */
    void set(std::string key, RedisValue value);
    /** @brief Remove value and schedule; report true only if the key was logically live at now. */
    [[nodiscard]] bool erase(std::string_view key, TimePoint now = Clock::now());
    /** @brief Check key existence independently of value content or type. */
    [[nodiscard]] bool exists(std::string_view key, TimePoint now = Clock::now()) const;
    /** @brief Count live database keys; O(number of TTL schedules), excluding expired keys. */
    [[nodiscard]] std::size_t size(TimePoint now = Clock::now()) const noexcept;
    /** @brief Destroy all stored keys and values. */
    void clear() noexcept;

    /** @brief Advance incremental hash migration; the map backend needs no maintenance step. */
    void maintenanceStep() noexcept;

    /**
     * @brief Set a relative TTL; nonpositive durations delete an existing live key.
     * @return false for an absent/expired key, true when expiration or deletion is applied.
     * @throws std::out_of_range If a positive duration or resulting deadline exceeds the clock range.
     */
    bool expire(std::string_view key, std::chrono::milliseconds ttl, TimePoint now = Clock::now());
    /** @brief Remaining milliseconds; -2 means absent, -1 means no expiration. */
    [[nodiscard]] std::int64_t ttl(std::string_view key, TimePoint now = Clock::now()) const;
    /** @brief Remove a live key's TTL; return false for an absent, expired or already persistent key. */
    bool persist(std::string_view key, TimePoint now = Clock::now());
    /**
     * @brief Delete at most budget due keys; zero budget does no work.
     * @return Number of schedules processed. Remaining due work keeps the next deadline immediately ready.
     * The budget counts keys, not time or the cost of destroying a large value.
     */
    std::size_t processExpired(TimePoint now, std::size_t budget);
    /** @brief Return the earliest scheduled deadline without mutation, or nullopt if no TTLs remain. */
    [[nodiscard]] std::optional<TimePoint> nextExpiration() const noexcept;

    /** @brief Wait until all previously submitted value reclamation has completed. */
    void waitForReclamation();

private:
    static constexpr std::size_t kRehashWorkBudget = 16;
    using Map = std::map<std::string, RedisValue, std::less<>>;
    std::variant<Map, HashTable> store_;
    ExpirationQueue expirations_; ///< Separate metadata shared by all stored value types.
    ValueReclaimer reclaimer_;

    /** @brief Test logical expiration, including equality with the deadline, without removing anything. */
    [[nodiscard]] bool isExpired(std::string_view key, TimePoint now) const noexcept;
    /** @brief Borrow physical storage without checking or removing expiration metadata. */
    [[nodiscard]] RedisValue* findStored(std::string_view key);
    [[nodiscard]]
    std::optional<RedisValue> extractStored(std::string_view key);
};

#endif
