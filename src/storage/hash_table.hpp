/**
 * @file
 * @brief Owning chained hash table with incremental migration between two bucket arrays.
 */
#ifndef HASH_TABLE_H
#define HASH_TABLE_H

#include "redis_value.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <memory>
#include <vector>
#include <optional>

/**
 * @brief Own one database key/value and the next node in a collision chain.
 * This is a database entry, not a SortedSet member or a BYOR ZNode.
 */
struct Node {
    std::string key;
    RedisValue value;
    std::size_t hash_code;

    std::unique_ptr<Node> next;
};

/** @brief Keep buckets and entry count for one migration generation; entry count differs from bucket count. */
struct Table {
    std::vector<std::unique_ptr<Node>> buckets_;
    std::size_t size_ = 0;  // Number of entries in this table, not buckets.
};

/**
 * @brief Own chained entries and migrate incrementally when growing.
 * During migration, new entries go to current_ and old_ retains entries not yet moved.
 * Each key occurs only once across both tables.
 */
class HashTable {
public:
    /** @brief Allocate initial buckets; reject a zero bucket count with invalid_argument. */
    explicit HashTable(std::size_t bucketCount = 8);
    /** @brief Clear chains iteratively to avoid recursive destruction of a long collision chain. */
    ~HashTable();

    /**
     * @brief Take ownership of a key/value, replacing the whole value for existing keys.
     * Advance a small migration budget before changing entries.
     */
    void insert_or_assign(std::string key, RedisValue value);
    /** @brief Destroy entries in both tables; keep current buckets reusable and reset migration state. */
    void clear() noexcept;
    /** @brief Borrow a mutable value from either table, or return nullptr without inserting a missing key. */
    [[nodiscard]]
    RedisValue* find(std::string_view key);
    /**
     * @brief Borrow a read-only value from either table.
     * @return nullptr if absent; do not retain the pointer across mutation or destruction.
     */
    [[nodiscard]]
    const RedisValue* find(std::string_view key) const;
    /** @brief Unlink and destroy a matching entry from either table; return true only if removed. */
    [[nodiscard]]
    bool erase(std::string_view key);
    [[nodiscard]]
    std::optional<RedisValue> extract(std::string_view key);
    /** @brief Return total entries across the current and old tables. */
    [[nodiscard]]
    std::size_t size() const noexcept;

    /**
     * @brief Move all entries synchronously to the requested bucket count.
     * Unlike rehashStep, this performs the full migration in one call; 0 is invalid.
     */
    void rehash(std::size_t newBucketCount);
    /**
     * @brief Spend at most workBudget migration units.
     * One unit visits an empty bucket or transfers one node; zero budget does nothing.
     */
    void rehashStep(std::size_t workBudget) noexcept;

    void rehashStep() noexcept;
private:
    static constexpr std::size_t kRehashWorkBudget = 16;

    Table current_; ///< Receives new entries and nodes migrated from old_.
    std::optional<Table> old_; ///< Present only while an earlier bucket array is being drained.
    std::size_t rehashIndex_ = 0; ///< Next old bucket to inspect; it may still hold a partial chain.

    [[nodiscard]]
    std::size_t bucketIndex(std::size_t hashCode) const;
    std::size_t bucketIndex(std::size_t hashCode, std::size_t bucketCount) const;

    /** @brief Allocate a larger table before handing the current table to old_ for later migration. */
    void startRehash(std::size_t newBucketCount);
};




#endif
