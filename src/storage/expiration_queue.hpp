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

class ExpirationQueue {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    struct Item {
        std::string key;
        TimePoint expiresAt;
    };

    ExpirationQueue() = default;
    ExpirationQueue(const ExpirationQueue&) = delete;
    ExpirationQueue& operator=(const ExpirationQueue&) = delete;
    ExpirationQueue(ExpirationQueue&&) = delete;
    ExpirationQueue& operator=(ExpirationQueue&&) = delete;

    /** @brief Insert or replace a deadline; one schedule per key. */
    void upsert(std::string_view key, TimePoint expiresAt);
    bool erase(std::string_view key) noexcept;
    [[nodiscard]] std::optional<TimePoint> deadline(std::string_view key) const noexcept;
    /** @brief Borrow the earliest schedule until mutation or destruction. */
    [[nodiscard]] const Item* next() const noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return heap_.size(); }
    /** @brief Count due schedules in O(N), for logical database size queries. */
    [[nodiscard]] std::size_t expiredCount(TimePoint now) const noexcept;
    void clear() noexcept;

private:
    struct Record {
        Item item;
        std::size_t position;
    };
    // Views refer to immutable owned keys inside stable heap-allocated records.
    // Heap movement and unordered_map rehashing never move the records themselves.
    std::unordered_map<std::string_view, std::unique_ptr<Record>> records_;
    std::vector<Record*> heap_;

    void swapEntries(std::size_t first, std::size_t second) noexcept;
    void repair(std::size_t position) noexcept;
};
#endif
