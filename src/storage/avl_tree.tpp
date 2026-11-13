/**
 * @file
 * @brief Template definitions included by avl_tree.hpp; do not compile this file separately.
 */
#include <algorithm>
#include <utility>

template <typename Key, typename Compare>
AvlTree<Key, Compare>::Node::Node(Key&& value) : key(std::move(value)) {}

template <typename Key, typename Compare>
AvlTree<Key, Compare>::AvlTree(Compare compare) : compare_(std::move(compare)) {}

template <typename Key, typename Compare>
int AvlTree<Key, Compare>::height(const Node* node) noexcept {
    return node ? node->height : 0;
}

template <typename Key, typename Compare>
std::size_t AvlTree<Key, Compare>::subtreeSize(const Node* node) noexcept {
    return node ? node->subtree_size : 0;
}

template <typename Key, typename Compare>
void AvlTree<Key, Compare>::update(Node& node) noexcept {
    node.height = 1 + std::max(height(node.left.get()), height(node.right.get()));
    node.subtree_size = 1 + subtreeSize(node.left.get()) + subtreeSize(node.right.get());
}

template <typename Key, typename Compare>
int AvlTree<Key, Compare>::balanceFactor(const Node& node) noexcept {
    return height(node.left.get()) - height(node.right.get());
}

template <typename Key, typename Compare>
void AvlTree<Key, Compare>::rotateLeft(std::unique_ptr<Node>& node) noexcept {
    auto pivot = std::move(node->right);
    node->right = std::move(pivot->left);
    update(*node);
    pivot->left = std::move(node);
    update(*pivot);
    node = std::move(pivot);
}

template <typename Key, typename Compare>
void AvlTree<Key, Compare>::rotateRight(std::unique_ptr<Node>& node) noexcept {
    auto pivot = std::move(node->left);
    node->left = std::move(pivot->right);
    update(*node);
    pivot->right = std::move(node);
    update(*pivot);
    node = std::move(pivot);
}

template <typename Key, typename Compare>
void AvlTree<Key, Compare>::rebalance(std::unique_ptr<Node>& node) noexcept {
    if (!node) return;
    update(*node);
    /** @brief Balance repair must preserve counts as well as heights for rank/select to remain valid. */
    const int balance = balanceFactor(*node);
    if (balance > 1) {
        if (balanceFactor(*node->left) < 0) rotateLeft(node->left);
        rotateRight(node);
    } else if (balance < -1) {
        if (balanceFactor(*node->right) > 0) rotateRight(node->right);
        rotateLeft(node);
    }
}

template <typename Key, typename Compare>
bool AvlTree<Key, Compare>::insertNode(std::unique_ptr<Node>& node, Key& key) {
    if (!node) {
        node = std::make_unique<Node>(std::move(key));
        return true;
    }
    bool inserted;
    if (compare_(key, node->key)) {
        inserted = insertNode(node->left, key);
    } else if (compare_(node->key, key)) {
        inserted = insertNode(node->right, key);
    } else {
        return false;
    }
    if (inserted) rebalance(node);
    return inserted;
}

template <typename Key, typename Compare>
bool AvlTree<Key, Compare>::insert(Key key) {
    return insertNode(root_, key);
}

template <typename Key, typename Compare>
std::unique_ptr<typename AvlTree<Key, Compare>::Node>
AvlTree<Key, Compare>::detachMin(std::unique_ptr<Node>& node) noexcept {
    if (!node->left) {
        auto minimum = std::move(node);
        node = std::move(minimum->right);
        return minimum;
    }
    auto minimum = detachMin(node->left);
    rebalance(node);
    return minimum;
}

template <typename Key, typename Compare>
bool AvlTree<Key, Compare>::eraseNode(std::unique_ptr<Node>& node, const Key& key) {
    if (!node) return false;
    if (compare_(key, node->key)) {
        if (!eraseNode(node->left, key)) return false;
    } else if (compare_(node->key, key)) {
        if (!eraseNode(node->right, key)) return false;
    } else {
        auto removed = std::move(node);
        if (!removed->left) {
            node = std::move(removed->right);
        } else if (!removed->right) {
            node = std::move(removed->left);
        } else {
            // Transplant the successor node; no Key assignment or allocation.
            auto successor = detachMin(removed->right);
            successor->left = std::move(removed->left);
            successor->right = std::move(removed->right);
            node = std::move(successor);
        }
    }
    rebalance(node);
    return true;
}

template <typename Key, typename Compare>
bool AvlTree<Key, Compare>::erase(const Key& key) {
    return eraseNode(root_, key);
}

template <typename Key, typename Compare>
const Key* AvlTree<Key, Compare>::find(const Key& key) const {
    const Node* node = root_.get();
    while (node) {
        if (compare_(key, node->key)) node = node->left.get();
        else if (compare_(node->key, key)) node = node->right.get();
        else return &node->key;
    }
    return nullptr;
}

template <typename Key, typename Compare>
const Key* AvlTree<Key, Compare>::lower_bound(const Key& key) const {
    const Node* node = root_.get();
    const Node* candidate = nullptr;
    while (node) {
        if (compare_(node->key, key)) {
            node = node->right.get();
        } else {
            candidate = node;
            node = node->left.get();
        }
    }
    return candidate ? &candidate->key : nullptr;
}

template <typename Key, typename Compare>
std::optional<std::size_t> AvlTree<Key, Compare>::rank(const Key& key) const {
    std::size_t before = 0;
    const Node* node = root_.get();
    while (node) {
        if (compare_(key, node->key)) {
            node = node->left.get();
        } else if (compare_(node->key, key)) {
            /** @brief Moving right skips the whole left subtree and this node, all preceding the target. */
            before += subtreeSize(node->left.get()) + 1;
            node = node->right.get();
        } else {
            return before + subtreeSize(node->left.get());
        }
    }
    return std::nullopt;
}

template <typename Key, typename Compare>
const Key* AvlTree<Key, Compare>::select(std::size_t position) const noexcept {
    const Node* node = root_.get();
    while (node) {
        const auto leftSize = subtreeSize(node->left.get());
        if (position < leftSize) {
            node = node->left.get();
        } else if (position > leftSize) {
            position -= leftSize + 1;
            node = node->right.get();
        } else {
            return &node->key;
        }
    }
    return nullptr;
}

template <typename Key, typename Compare>
void AvlTree<Key, Compare>::collectRange(const Node* node, std::size_t first,
                                        std::size_t last, std::size_t base,
                                        std::vector<Key>& result) {
    if (!node) return;
    /** @brief Convert the local node position to its absolute rank before pruning irrelevant subtrees. */
    const auto position = base + subtreeSize(node->left.get());
    if (first < position) collectRange(node->left.get(), first, last, base, result);
    if (first <= position && position < last) result.push_back(node->key);
    if (last > position + 1) {
        collectRange(node->right.get(), first, last, position + 1, result);
    }
}

template <typename Key, typename Compare>
std::vector<Key> AvlTree<Key, Compare>::range(std::size_t offset,
                                            std::size_t limit) const {
    std::vector<Key> result;
    const auto total = size();
    if (offset >= total || limit == 0) return result;
    const auto count = std::min(limit, total - offset);
    result.reserve(count);
    collectRange(root_.get(), offset, offset + count, 0, result);
    return result;
}

template <typename Key, typename Compare>
std::size_t AvlTree<Key, Compare>::size() const noexcept {
    return subtreeSize(root_.get());
}

template <typename Key, typename Compare>
void AvlTree<Key, Compare>::clear() noexcept {
    // AVL height is logarithmic, so recursive unique_ptr destruction is shallow.
    root_.reset();
}

template <typename Key, typename Compare>
typename AvlTree<Key, Compare>::Validation
AvlTree<Key, Compare>::validateNode(const Node* node, const Key* lower,
                                   const Key* upper) const {
    if (!node) return {true, 0, 0};
    if ((lower && !compare_(*lower, node->key)) ||
        (upper && !compare_(node->key, *upper))) {
        return {false, 0, 0};
    }
    const auto left = validateNode(node->left.get(), lower, &node->key);
    const auto right = validateNode(node->right.get(), &node->key, upper);
    const int expectedHeight = 1 + std::max(left.height, right.height);
    const auto expectedSize = 1 + left.size + right.size;
    const int balance = left.height - right.height;
    return {left.valid && right.valid && balance >= -1 && balance <= 1 &&
            node->height == expectedHeight && node->subtree_size == expectedSize,
            expectedHeight, expectedSize};
}

template <typename Key, typename Compare>
bool AvlTree<Key, Compare>::validate() const {
    return validateNode(root_.get(), nullptr, nullptr).valid;
}
