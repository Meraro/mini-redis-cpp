/**
 * @file
 * @brief Lookup, chain updates and bounded node migration during table growth.
 */
#include "hash_table.hpp"
#include "storage/redis_value.hpp"

#include <cstddef>
#include <cassert>
#include <functional>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <memory>
#include <utility>

namespace {
    [[nodiscard]]
    std::size_t hashKey(std::string_view key) {
        return std::hash<std::string_view>{}(key);
    }
}

std::size_t HashTable::bucketIndex(
    std::size_t hashCode,
    std::size_t bucketCount
) const {
    return hashCode % bucketCount;
}

std::size_t HashTable::bucketIndex(
    std::size_t hashCode
) const {
    return HashTable::bucketIndex(hashCode, current_.buckets_.size());
}


HashTable::HashTable(std::size_t bucketCount) {
    if (bucketCount == 0) {
        throw std::invalid_argument("Bucket count must be greater than zero");
    }
    current_.buckets_.resize(bucketCount);
}

HashTable::~HashTable() {
    clear();
}

void HashTable::clear() noexcept {
    /** @brief Detach next before destruction to avoid recursive cleanup of a long collision chain. */
    const auto clearTable = [](Table& table) noexcept {
        for (auto& bucket : table.buckets_) {
            while (bucket) {
                auto removed = std::move(bucket);
                bucket = std::move(removed->next);
            }
        }
        table.size_ = 0;
    };

    clearTable(current_);
    if (old_) {
        clearTable(*old_);
        old_.reset();
    }
    rehashIndex_ = 0;
}

[[nodiscard]]
std::size_t HashTable::size() const noexcept {
    return current_.size_ + (old_ ? old_->size_ : 0);
}

[[nodiscard]]
RedisValue* HashTable::find(std::string_view key) {
    // This overload starts with a mutable table; share the const lookup logic.
    return const_cast<RedisValue*>(std::as_const(*this).find(key));
}

[[nodiscard]]
const RedisValue* HashTable::find(std::string_view key) const {
    const auto hashCode = hashKey(key);
    for (const Table* table : {&current_, old_ ? &*old_ : nullptr}) {
        if (!table) {
            continue;
        }
        const auto index = bucketIndex(hashCode, table->buckets_.size());
        for (const Node* node = table->buckets_[index].get(); node;
             node = node->next.get()) {
            if (node->hash_code == hashCode && node->key == key) {
                return &node->value;
            }
        }
    }

    return nullptr;
}

void HashTable::insert_or_assign(std::string key, RedisValue value) {
    rehashStep();

    const auto hashCode = hashKey(key);
    for (Table* table : {&current_, old_ ? &*old_ : nullptr}) {
        if (!table) {
            continue;
        }
        const auto index = bucketIndex(hashCode, table->buckets_.size());
        for (Node* node = table->buckets_[index].get(); node;
             node = node->next.get()) {
            if (node->hash_code == hashCode && node->key == key) {
                node->value = std::move(value);
                return;
            }
        }
    }

    // Grow only for a new key, when the next insert would exceed load factor 1.
    if (!old_ && current_.size_ >= current_.buckets_.size()) {
        const auto bucketCount = current_.buckets_.size();
        if (bucketCount > current_.buckets_.max_size() / 2) {
            throw std::length_error("Hash table cannot grow further");
        }
        startRehash(bucketCount * 2);
    }

    const auto index = bucketIndex(hashCode);
    auto newNode = std::make_unique<Node>(Node{
        std::move(key),
        std::move(value),
        hashCode,
        nullptr
    });
    newNode->next = std::move(current_.buckets_[index]);
    current_.buckets_[index] = std::move(newNode);
    ++current_.size_;
}

[[nodiscard]]
bool HashTable::erase(std::string_view key) {
    return extract(key).has_value();
}

[[nodiscard]]
std::optional<RedisValue> HashTable::extract(std::string_view key) {
    rehashStep();

    const auto hashCode = hashKey(key);
    for (Table* table : {&current_, old_ ? &*old_ : nullptr}) {
        if (!table) {
            continue;
        }
        const auto index = bucketIndex(hashCode, table->buckets_.size());
        for (auto* link = &table->buckets_[index] ; *link ; link = &(*link)->next) {
            const Node* node = link->get();

            if (node->hash_code == hashCode && node->key ==key) {
                auto removed = std::move(*link);
                *link = std::move(removed->next);
                --table->size_;

                return std::move(removed->value);
            }
        }
    }

    return std::nullopt;
}

void HashTable::rehash(std::size_t newBucketCount) {
    if (newBucketCount == 0) {
        throw std::invalid_argument("Bucket count must be greater than zero");
    }
    if (!old_ && newBucketCount == current_.buckets_.size()) {
        return;
    }

    auto newBucket = std::vector<std::unique_ptr<Node>>();
    newBucket.resize(newBucketCount);

    const auto totalSize = size();
    for (Table* table : {&current_, old_ ? &*old_ : nullptr}) {
        if (!table) {
            continue;
        }
        for (auto& bucket : table->buckets_) {
            while (bucket) {
                auto node = std::move(bucket);
                bucket = std::move(node->next);
                const auto index = bucketIndex(node->hash_code, newBucketCount);
                node->next = std::move(newBucket[index]);
                newBucket[index] = std::move(node);
            }
        }
    }

    current_.buckets_ = std::move(newBucket);
    current_.size_ = totalSize;
    old_.reset();
    rehashIndex_ = 0;
}

void HashTable::startRehash(std::size_t newBucketCount) {
    if (old_) {
        throw std::logic_error("Rehashing is already in progress");
    }
    if (newBucketCount <= current_.buckets_.size()) {
        throw std::invalid_argument(
            "New bucket count must be greater than the current bucket count"
        );
    }

    // Allocate before changing ownership so allocation failure preserves data.
    Table newTable;
    newTable.buckets_.resize(newBucketCount);

    old_.emplace(std::move(current_));
    current_ = std::move(newTable);
    current_.size_ = 0;
    rehashIndex_ = 0;
}

void HashTable::rehashStep() noexcept {
    rehashStep(kRehashWorkBudget);
}

void HashTable::rehashStep(std::size_t workBudget) noexcept {
    if (workBudget == 0 || !old_) {
        return;
    }

    while (workBudget > 0 && old_->size_ > 0) {
        assert(rehashIndex_ < old_->buckets_.size());
        auto& bucket = old_->buckets_[rehashIndex_];
        --workBudget;

        if (!bucket) {
            ++rehashIndex_;
            continue;
        }

        auto node = std::move(bucket);
        bucket = std::move(node->next);

        const auto index = bucketIndex(node->hash_code, current_.buckets_.size());
        node->next = std::move(current_.buckets_[index]);
        current_.buckets_[index] = std::move(node);
        --old_->size_;
        ++current_.size_;
    }

    if (old_->size_ == 0) {
        old_.reset();
        rehashIndex_ = 0;
    }
}
