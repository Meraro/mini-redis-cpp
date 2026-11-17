/** @file @brief Indexed minimum heap of owned key expiration schedules. */
#ifndef MINIREDIS_EXPIRATION_QUEUE_HPP
#define MINIREDIS_EXPIRATION_QUEUE_HPP

#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

/**
 * @brief Own one expiration record per key and index records by key and deadline.
 * records_ owns stable records; heap_ only borrows their addresses. Each record's
 * position must match its heap slot after every operation. No storage values are owned here.
 */
class ExpirationQueue {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    /** @brief An owned key and its monotonic deadline, independent of the stored value type. */
    struct Item {
        std::string key;
        TimePoint expiresAt;
    };

    ExpirationQueue() = default;
    ExpirationQueue(const ExpirationQueue&) = delete;
    ExpirationQueue& operator=(const ExpirationQueue&) = delete;
    ExpirationQueue(ExpirationQueue&&) = delete;
    ExpirationQueue& operator=(ExpirationQueue&&) = delete;

    /**
     * @brief Insert or replace a deadline; one schedule per key.
     * Copy a new key into owned storage; the caller's view need only live through this call.
     * Existing deadlines are repaired in place. New-record insertion rolls back if heap allocation fails.
     */
    void upsert(std::string_view key, TimePoint expiresAt);
    /** @brief Cancel a schedule and destroy its record; return false if none exists. Does not delete a database key. */
    bool erase(std::string_view key) noexcept;
    /** @brief Return a deadline copy, or nullopt if no TTL is scheduled; this does not test whether it is due. */
    [[nodiscard]] std::optional<TimePoint> deadline(std::string_view key) const noexcept;
    /** @brief Borrow the earliest schedule until mutation or destruction. */
    [[nodiscard]] const Item* next() const noexcept;
    /** @brief Count schedules, including due entries not yet processed. */
    [[nodiscard]] std::size_t size() const noexcept { return heap_.size(); }
    /** @brief Count due schedules in O(N), for logical database size queries. */
    [[nodiscard]] std::size_t expiredCount(TimePoint now) const noexcept;
    /** @brief Drop borrowed heap pointers before destroying all owning records. */
    void clear() noexcept;

private:
    /** @brief Stable allocation holding payload and the reverse index needed for updates/removal. */
    struct Record {
        Item item;
        std::size_t position;
    };
    // Views refer to immutable owned keys inside stable heap-allocated records.
    // Heap movement and unordered_map rehashing never move the records themselves.
    std::unordered_map<std::string_view, std::unique_ptr<Record>> records_;
    std::vector<Record*> heap_;

    /** @brief Swap borrowed pointers and update both reverse indexes; records themselves never move. */
    void swapEntries(std::size_t first, std::size_t second) noexcept;
    /** @brief Restore heap order upwards or downwards after one slot changes, without allocation. */
    void repair(std::size_t position) noexcept;
};
#endif
