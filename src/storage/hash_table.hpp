#ifndef HASH_TABLE_H
#define HASH_TABLE_H

#include "redis_value.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <memory>
#include <vector>
#include <optional>

struct Node {
    std::string key;
    RedisValue value;
    std::size_t hash_code;

    std::unique_ptr<Node> next;
};

struct Table {
    std::vector<std::unique_ptr<Node>> buckets_;
    std::size_t size_ = 0;  // Number of entries in this table, not buckets.
};

class HashTable {
public:
    explicit HashTable(std::size_t bucketCount = 8);
    ~HashTable();

    void insert_or_assign(std::string key, RedisValue value);
    void clear() noexcept;
    [[nodiscard]]
    RedisValue* find(std::string_view key);
    [[nodiscard]]
    const RedisValue* find(std::string_view key) const;
    [[nodiscard]]
    bool erase(std::string_view key);
    [[nodiscard]]
    std::size_t size() const noexcept;

    // rehashing
    void rehash(std::size_t newBucketCount);
    // One work unit visits an empty bucket or moves a single node.
    void rehashStep(std::size_t workBudget) noexcept;
private:
    static constexpr std::size_t kRehashWorkBudget = 16;

    Table current_;
    std::optional<Table> old_;
    std::size_t rehashIndex_ = 0;

    [[nodiscard]]
    std::size_t bucketIndex(std::size_t hashCode) const;
    std::size_t bucketIndex(std::size_t hashCode, std::size_t bucketCount) const;

    // Start migration; node transfer is handled separately.
    void startRehash(std::size_t newBucketCount);
};




#endif
