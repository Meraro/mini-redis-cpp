#ifndef MINIREDIS_ORDERED_INDEX_HPP
#define MINIREDIS_ORDERED_INDEX_HPP

#include <cstddef>
#include <optional>
#include <vector>

// An in-memory ordered set of comparator-unique keys. Implementations own keys.
// No node/iterator representation or address stability is part of this contract.
template <typename Key>
class OrderedIndex {
public:
    virtual ~OrderedIndex() = default;

    // false for an equivalent key; insertion does not replace an existing key.
    [[nodiscard]] virtual bool insert(Key key) = 0;
    [[nodiscard]] virtual bool erase(const Key& key) = 0;

    // Borrowed results: use only until the next mutation or destruction.
    [[nodiscard]] virtual const Key* find(const Key& key) const = 0;
    [[nodiscard]] virtual const Key* lower_bound(const Key& key) const = 0;

    // Zero-based positions in comparator order. Missing/out-of-range -> no value.
    [[nodiscard]] virtual std::optional<std::size_t> rank(const Key& key) const = 0;
    [[nodiscard]] virtual const Key* select(std::size_t position) const noexcept = 0;

    // Copy at most limit keys starting at offset; an out-of-range offset is empty.
    [[nodiscard]] virtual std::vector<Key> range(std::size_t offset,
                                                std::size_t limit) const = 0;
    [[nodiscard]] virtual std::size_t size() const noexcept = 0;
    virtual void clear() noexcept = 0;

    [[nodiscard]] bool empty() const noexcept { return size() == 0; }
    [[nodiscard]] bool contains(const Key& key) const { return find(key) != nullptr; }
};

#endif
