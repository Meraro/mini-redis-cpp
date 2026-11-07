#ifndef HASH_TABLE_H
#define HASH_TABLE_H

#include <cstddef>
#include <string>
#include <string_view>
#include <memory>
#include <vector>
#include <optional>

struct Node {
    std::string key;
    std::string value;
    std::size_t hash_code;

    std::unique_ptr<Node> next;
};

class HashTable {
public:
    explicit HashTable(std::size_t bucketCount = 8);
    ~HashTable();

    void insert_or_assign(std::string key, std::string value);
    void clear() noexcept;
    [[nodiscard]]
    const std::string* find(std::string_view key) const;
    [[nodiscard]]
    bool erase(std::string_view key);
    [[nodiscard]]
    std::size_t size() const noexcept;
private:
    std::vector<std::unique_ptr<Node>> buckets_;
    std::size_t size_ = 0;

    [[nodiscard]]
    std::size_t bucketIndex(std::size_t hashCode) const;

};




#endif