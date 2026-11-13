/**
 * @file
 * @brief AVL implementation declarations with exclusive child ownership and subtree counts.
 */
#ifndef MINIREDIS_AVL_TREE_HPP
#define MINIREDIS_AVL_TREE_HPP

#include "ordered_index.hpp"

#include <functional>
#include <memory>

/**
 * @brief Implement OrderedIndex with AVL balance and subtree counts.
 * Key must be copy-constructible and movable; Compare must provide a stable strict weak ordering.
 */
template <typename Key, typename Compare = std::less<Key>>
class AvlTree final : public OrderedIndex<Key> {
public:
    /** @brief Own the comparator and start with an empty root. */
    explicit AvlTree(Compare compare = Compare{});
    ~AvlTree() override = default;

    AvlTree(const AvlTree&) = delete;
    AvlTree& operator=(const AvlTree&) = delete;
    AvlTree(AvlTree&&) = default;
    AvlTree& operator=(AvlTree&&) = default;

    /** @brief Insert a nonduplicate key and update balance, height and counts along its path. */
    [[nodiscard]] bool insert(Key key) override;
    /** @brief Delete a key; for two children, transplant the successor node instead of assigning keys. */
    [[nodiscard]] bool erase(const Key& key) override;
    /** @brief Borrow a matching key under the OrderedIndex lifetime contract. */
    [[nodiscard]] const Key* find(const Key& key) const override;
    /** @brief Track the earliest candidate while descending by comparator order. */
    [[nodiscard]] const Key* lower_bound(const Key& key) const override;
    /** @brief Count skipped subtrees to compute a zero-based position. */
    [[nodiscard]] std::optional<std::size_t> rank(const Key& key) const override;
    /** @brief Compare the target position with left-subtree counts to locate a key. */
    [[nodiscard]] const Key* select(std::size_t position) const noexcept override;
    /**
     * @brief Visit only the requested rank interval and copy its keys.
     * Traversal takes O(log N + K), excluding key copy costs.
     */
    [[nodiscard]] std::vector<Key> range(std::size_t offset,
                                        std::size_t limit) const override;
    /** @brief Read the root's subtree count; an empty root has size zero. */
    [[nodiscard]] std::size_t size() const noexcept override;
    /** @brief Release the root; AVL balance bounds recursive child destruction depth to O(log N). */
    void clear() noexcept override;

    /** @brief Check ordering, balance, heights and counts by an O(N) diagnostic traversal. */
    [[nodiscard]] bool validate() const;

private:
    /** @brief Exclusively own a key and both children; subtree_size includes this node itself. */
    struct Node {
        explicit Node(Key&& value);

        Key key;
        std::unique_ptr<Node> left;
        std::unique_ptr<Node> right;
        int height = 1;
        std::size_t subtree_size = 1;
    };

    struct Validation {
        bool valid;
        int height;
        std::size_t size;
    };

    Compare compare_;
    std::unique_ptr<Node> root_;

    static int height(const Node* node) noexcept;
    static std::size_t subtreeSize(const Node* node) noexcept;
    /** @brief Recompute height and subtree count from child metadata. */
    static void update(Node& node) noexcept;
    static int balanceFactor(const Node& node) noexcept;
    /** @brief Raise the right child by moving ownership links; update the lower node first. */
    static void rotateLeft(std::unique_ptr<Node>& node) noexcept;
    /** @brief Perform the symmetric ownership-preserving rotation without allocating nodes. */
    static void rotateRight(std::unique_ptr<Node>& node) noexcept;
    /** @brief Update metadata and apply a single or double rotation when needed. */
    static void rebalance(std::unique_ptr<Node>& node) noexcept;
    /** @brief Detach and return ownership of the minimum node, rebalancing the remaining path. */
    static std::unique_ptr<Node> detachMin(std::unique_ptr<Node>& node) noexcept;

    bool insertNode(std::unique_ptr<Node>& node, Key& key);
    bool eraseNode(std::unique_ptr<Node>& node, const Key& key);
    /** @brief Collect ranks in [first,last); base is the global start rank of this subtree. */
    static void collectRange(const Node* node, std::size_t first,
                             std::size_t last, std::size_t base,
                             std::vector<Key>& result);
    Validation validateNode(const Node* node, const Key* lower,
                            const Key* upper) const;
};

#include "avl_tree.tpp"

#endif
