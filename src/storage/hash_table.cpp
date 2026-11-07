#include "hash_table.hpp"

#include <cstddef>
#include <functional>
#include <cassert>
#include <memory>
#include <system_error>
#include <utility>

namespace {
    [[nodiscard]]
    std::size_t hashKey(std::string_view key) {
        return std::hash<std::string_view>{}(key);
    }
}

std::size_t HashTable::bucketIndex(
    std::size_t hashCode
) const {
    return hashCode % buckets_.size();
}


HashTable::HashTable(std::size_t bucketCount) {
   assert(bucketCount > 0);
   buckets_.resize(bucketCount);
}

[[nodiscard]]
std::size_t HashTable::size() const noexcept {
    return size_;
}

[[nodiscard]]
const std::string* HashTable::find(std::string_view key) const {
    const auto hashCode = hashKey(key);
    const auto index = bucketIndex(hashCode);

    for (const Node* node = buckets_[index].get(); node; node = node->next.get()) {
        if (node->key == key && node->hash_code == hashCode) {
            return &node->value;
        }
    }

    return nullptr;
}

void HashTable::insert_or_assign(std::string key, std::string value) {
    const auto hashCode = hashKey(key);
    const auto index = bucketIndex(hashCode);

    for (Node* node = buckets_[index].get(); node; node = node->next.get()) {
        if (node->key == key && node->hash_code == hashCode) {
            node->value = std::move(value);
            return;
        }
    }

    auto newNode = std::make_unique<Node>(Node{
        std::move(key),
        std::move(value),
        hashCode,
        nullptr
    });
    newNode->next = std::move(buckets_[index]);
    buckets_[index] = std::move(newNode);
    ++size_;
}

[[nodiscard]]
bool HashTable::erase(std::string_view key) {
    const auto hashCode = hashKey(key);
    const auto index = bucketIndex(hashCode);

    for (auto* link = &buckets_[index]; *link; link = &(*link)->next) {
        const Node* node = link->get();
        if (node->hash_code == hashCode && node->key == key) {
            auto removed = std::move(*link);
            *link = std::move(removed->next);
            --size_;
            return true;
        }
    }

    return false;
}
