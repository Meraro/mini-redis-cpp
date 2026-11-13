#ifndef MINIREDIS_SORTED_SET_HPP
#define MINIREDIS_SORTED_SET_HPP

#include "ordered_index.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// Unique members indexed by name and by (score, member).
// Stored scores must not be NaN; infinities are allowed.
class SortedSet {
public:
    using Entry = std::pair<double, std::string>;

    SortedSet();
    ~SortedSet() = default;

    SortedSet(const SortedSet&) = delete;
    SortedSet& operator=(const SortedSet&) = delete;
    // Moving leaves the source empty and reusable.
    SortedSet(SortedSet&& other) noexcept;
    SortedSet& operator=(SortedSet&& other) noexcept;

    // true for a new member, false for an update or unchanged score.
    // Throws invalid_argument for NaN; allocation failures preserve contents.
    [[nodiscard]] bool insert_or_assign(std::string member, double score);
    [[nodiscard]] bool erase(const std::string& member);
    [[nodiscard]] std::optional<double> score(const std::string& member) const;
    [[nodiscard]] std::optional<std::size_t> rank(const std::string& member) const;

    // Zero-based offset and maximum count, independent of Redis command syntax.
    // Returns owned copies; an out-of-range offset produces an empty vector.
    [[nodiscard]] std::vector<Entry> range(std::size_t offset,
                                          std::size_t count) const;

    [[nodiscard]] std::size_t size() const noexcept { return by_name_.size(); }
    [[nodiscard]] bool empty() const noexcept { return by_name_.empty(); }
    void clear() noexcept;

private:
    // The current custom HashTable stores RedisValue, not member scores.
    std::unordered_map<std::string, double> by_name_;
    // Null only for an empty moved-from object; recreated on its next insert.
    std::unique_ptr<OrderedIndex<Entry>> by_score_;
};

#endif
