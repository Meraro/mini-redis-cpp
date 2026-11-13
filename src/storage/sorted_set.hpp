/**
 * @file
 * @brief Unique members indexed by name and by the composite (score, member) key.
 */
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

/**
 * @brief Maintain name-to-score and ordered (score, member) indexes together.
 * Both containers own their data; this implementation does not share an intrusive ZNode.
 * The indexes must agree after each completed operation.
 */
class SortedSet {
public:
    /** @brief Order by score first, then member bytes to distinguish equal-score members. */
    using Entry = std::pair<double, std::string>;

    /** @brief Create an empty AVL implementation of the ordered index. */
    SortedSet();
    ~SortedSet() = default;

    SortedSet(const SortedSet&) = delete;
    SortedSet& operator=(const SortedSet&) = delete;
    /** @brief Transfer both indexes; leave the source empty and reusable. */
    SortedSet(SortedSet&& other) noexcept;
    /** @brief Release existing contents and take both indexes; self-move is ignored. */
    SortedSet& operator=(SortedSet&& other) noexcept;

    /**
     * @brief Insert a unique member or update its score while keeping both indexes consistent.
     * @param member Owned member name, unique within this collection.
     * @param score Any non-NaN double; positive and negative infinity are allowed.
     * @return true for a new member, false for an update or unchanged score; false is not failure.
     * @throws std::invalid_argument For NaN. Allocation failure in a single-member operation preserves existing contents.
     */
    [[nodiscard]] bool insert_or_assign(std::string member, double score);
    /**
     * @brief Remove a member from both indexes; return false if absent.
     * Deletion of an empty collection's outer database key belongs to the command layer.
     */
    [[nodiscard]] bool erase(const std::string& member);
    /** @brief Return an owned score copy, or nullopt for an absent member; zero is a valid score. */
    [[nodiscard]] std::optional<double> score(const std::string& member) const;
    /** @brief Resolve the name to a composite key, then return its zero-based rank or nullopt. */
    [[nodiscard]] std::optional<std::size_t> rank(const std::string& member) const;

    /**
     * @brief Copy up to count ordered entries from a zero-based offset; out-of-range means empty.
     * Returned strings remain valid after source mutation. Redis negative indexes are handled above this layer.
     */
    [[nodiscard]] std::vector<Entry> range(std::size_t offset,
                                          std::size_t count) const;

    /** @brief Return the number of unique members. */
    [[nodiscard]] std::size_t size() const noexcept { return by_name_.size(); }
    /** @brief Test whether the collection has no members. */
    [[nodiscard]] bool empty() const noexcept { return by_name_.empty(); }
    /** @brief Empty both indexes while leaving the object reusable. */
    void clear() noexcept;

private:
    // The current custom HashTable stores RedisValue, not member scores.
    std::unordered_map<std::string, double> by_name_;
    // Null only for an empty moved-from object; recreated on its next insert.
    std::unique_ptr<OrderedIndex<Entry>> by_score_;
};

#endif
