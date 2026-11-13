#ifndef MINIREDIS_AVL_TREE_HPP
#define MINIREDIS_AVL_TREE_HPP

#include "ordered_index.hpp"

#include <functional>
#include <memory>

// Key must be copy-constructible and movable; Compare defines a stable strict
// weak ordering. Nodes own children, while callers only borrow const keys.
template <typename Key, typename Compare = std::less<Key>>
class AvlTree final : public OrderedIndex<Key> {
public:
    explicit AvlTree(Compare compare = Compare{});
    ~AvlTree() override = default;

    AvlTree(const AvlTree&) = delete;
    AvlTree& operator=(const AvlTree&) = delete;
    AvlTree(AvlTree&&) = default;
    AvlTree& operator=(AvlTree&&) = default;

    [[nodiscard]] bool insert(Key key) override;
    [[nodiscard]] bool erase(const Key& key) override;
    [[nodiscard]] const Key* find(const Key& key) const override;
    [[nodiscard]] const Key* lower_bound(const Key& key) const override;
    [[nodiscard]] std::optional<std::size_t> rank(const Key& key) const override;
    [[nodiscard]] const Key* select(std::size_t position) const noexcept override;
    [[nodiscard]] std::vector<Key> range(std::size_t offset,
                                        std::size_t limit) const override;
    [[nodiscard]] std::size_t size() const noexcept override;
    void clear() noexcept override;

    // O(N) diagnostic: check ordering, balance, heights and subtree counts.
    [[nodiscard]] bool validate() const;

private:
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
    static void update(Node& node) noexcept;
    static int balanceFactor(const Node& node) noexcept;
    static void rotateLeft(std::unique_ptr<Node>& node) noexcept;
    static void rotateRight(std::unique_ptr<Node>& node) noexcept;
    static void rebalance(std::unique_ptr<Node>& node) noexcept;
    static std::unique_ptr<Node> detachMin(std::unique_ptr<Node>& node) noexcept;

    bool insertNode(std::unique_ptr<Node>& node, Key& key);
    bool eraseNode(std::unique_ptr<Node>& node, const Key& key);
    static void collectRange(const Node* node, std::size_t first,
                             std::size_t last, std::size_t base,
                             std::vector<Key>& result);
    Validation validateNode(const Node* node, const Key* lower,
                            const Key* upper) const;
};

#include "avl_tree.tpp"

#endif
