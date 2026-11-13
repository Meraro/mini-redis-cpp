/**
 * @file
 * @brief Keeps both indexes consistent during insertion, score updates and deletion.
 */
#include "sorted_set.hpp"

#include "avl_tree.hpp"

#include <cmath>
#include <stdexcept>
#include <utility>

SortedSet::SortedSet() : by_score_(std::make_unique<AvlTree<Entry>>()) {}

SortedSet::SortedSet(SortedSet&& other) noexcept
    : by_name_(std::move(other.by_name_)), by_score_(std::move(other.by_score_)) {
    other.by_name_.clear();
}

SortedSet& SortedSet::operator=(SortedSet&& other) noexcept {
    if (this != &other) {
        by_name_ = std::move(other.by_name_);
        by_score_ = std::move(other.by_score_);
        other.by_name_.clear();
    }
    return *this;
}

bool SortedSet::insert_or_assign(std::string member, double score) {
    if (std::isnan(score)) {
        throw std::invalid_argument("SortedSet score must not be NaN");
    }
    if (!by_score_) {
        by_score_ = std::make_unique<AvlTree<Entry>>();
    }

    const auto existing = by_name_.find(member);
    if (existing != by_name_.end()) {
        if (existing->second == score) return false;

        // Prepare both keys before mutation; string copies may allocate.
        /** @brief Prepare owning keys before mutation so string-copy failure leaves existing contents intact. */
        const Entry previous{existing->second, existing->first};
        const Entry replacement{score, existing->first};
        if (!by_score_->insert(replacement)) {
            throw std::logic_error("SortedSet indexes disagree on update");
        }
        try {
            // AVL erase with these keys performs no allocation.
            if (!by_score_->erase(previous)) {
                throw std::logic_error("SortedSet old score is missing");
            }
        } catch (...) {
            (void)by_score_->erase(replacement);
            throw;
        }
        existing->second = score;
        return false;
    }

    /** @brief Insert the name first, but retain its iterator to undo that insertion if the tree update fails. */
    const auto inserted = by_name_.emplace(std::move(member), score).first;
    try {
        if (!by_score_->insert(Entry{score, inserted->first})) {
            throw std::logic_error("SortedSet indexes disagree on insertion");
        }
    } catch (...) {
        by_name_.erase(inserted);
        throw;
    }
    return true;
}

bool SortedSet::erase(const std::string& member) {
    const auto existing = by_name_.find(member);
    if (existing == by_name_.end()) return false;

    /** @brief Finish the potentially allocating key copy before changing either index. */
    const Entry entry{existing->second, existing->first};
    if (!by_score_->erase(entry)) {
        throw std::logic_error("SortedSet indexes disagree on deletion");
    }
    by_name_.erase(existing);
    return true;
}

std::optional<double> SortedSet::score(const std::string& member) const {
    const auto existing = by_name_.find(member);
    if (existing == by_name_.end()) return std::nullopt;
    return existing->second;
}

std::optional<std::size_t> SortedSet::rank(const std::string& member) const {
    const auto existing = by_name_.find(member);
    if (existing == by_name_.end()) return std::nullopt;
    return by_score_->rank(Entry{existing->second, existing->first});
}

std::vector<SortedSet::Entry> SortedSet::range(std::size_t offset,
                                             std::size_t count) const {
    return by_score_ ? by_score_->range(offset, count) : std::vector<Entry>{};
}

void SortedSet::clear() noexcept {
    by_name_.clear();
    if (by_score_) by_score_->clear();
}
