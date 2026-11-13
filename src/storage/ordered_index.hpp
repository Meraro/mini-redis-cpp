/**
 * @file
 * @brief Ordered-set contract exposing lookup, rank and ranges without exposing nodes.
 */
#ifndef MINIREDIS_ORDERED_INDEX_HPP
#define MINIREDIS_ORDERED_INDEX_HPP

#include <cstddef>
#include <optional>
#include <vector>

/**
 * @brief Provide interchangeable owning ordered-set implementations.
 * Comparator-equivalent keys are duplicates. Node layout and address stability are not part of the contract.
 */
template <typename Key>
class OrderedIndex {
public:
    virtual ~OrderedIndex() = default;

    /** @brief Take ownership of a key; return false without replacing an equivalent existing key. */
    [[nodiscard]] virtual bool insert(Key key) = 0;
    /** @brief Delete a key and return whether it was present. */
    [[nodiscard]] virtual bool erase(const Key& key) = 0;

    /** @brief Borrow a matching key or return nullptr; usable only until the next mutation. */
    [[nodiscard]] virtual const Key* find(const Key& key) const = 0;
    /** @brief Borrow the first key not ordered before the query, or return nullptr. */
    [[nodiscard]] virtual const Key* lower_bound(const Key& key) const = 0;

    /** @brief Return the zero-based rank of an existing key, or nullopt. */
    [[nodiscard]] virtual std::optional<std::size_t> rank(const Key& key) const = 0;
    /** @brief Borrow the key at a zero-based rank, or return nullptr if out of range. */
    [[nodiscard]] virtual const Key* select(std::size_t position) const noexcept = 0;

    /** @brief Return owned copies of at most limit keys beginning at offset. */
    [[nodiscard]] virtual std::vector<Key> range(std::size_t offset,
                                                std::size_t limit) const = 0;
    /** @brief Return the number of comparator-unique keys. */
    [[nodiscard]] virtual std::size_t size() const noexcept = 0;
    /** @brief Release all keys. */
    virtual void clear() noexcept = 0;

    /** @brief Use the common size contract to test emptiness. */
    [[nodiscard]] bool empty() const noexcept { return size() == 0; }
    /** @brief Use the common lookup contract to test membership. */
    [[nodiscard]] bool contains(const Key& key) const { return find(key) != nullptr; }
};

#endif
