#include "expiration_queue.hpp"

#include <utility>

void ExpirationQueue::swapEntries(std::size_t first, std::size_t second) noexcept {
    std::swap(heap_[first], heap_[second]);
    heap_[first]->position = first;
    heap_[second]->position = second;
}

void ExpirationQueue::repair(std::size_t position) noexcept {
    if (position > 0 && heap_[position]->item.expiresAt < heap_[(position - 1) / 2]->item.expiresAt) {
        while (position > 0) {
            const auto parent = (position - 1) / 2;
            if (heap_[parent]->item.expiresAt <= heap_[position]->item.expiresAt) break;
            swapEntries(parent, position);
            position = parent;
        }
        return;
    }
    // A node has children only in the first half; avoid child-index overflow.
    while (position < heap_.size() / 2) {
        auto child = position * 2 + 1;
        if (child + 1 < heap_.size() &&
            heap_[child + 1]->item.expiresAt < heap_[child]->item.expiresAt) ++child;
        if (heap_[position]->item.expiresAt <= heap_[child]->item.expiresAt) break;
        swapEntries(position, child);
        position = child;
    }
}

void ExpirationQueue::upsert(std::string_view key, TimePoint expiresAt) {
    if (const auto found = records_.find(key); found != records_.end()) {
        found->second->item.expiresAt = expiresAt;
        repair(found->second->position);
        return;
    }
    auto record = std::make_unique<Record>(Record{{std::string(key), expiresAt}, heap_.size()});
    const std::string_view ownedKey = record->item.key;
    auto* pointer = record.get();
    const auto inserted = records_.emplace(ownedKey, std::move(record)).first;
    try {
        heap_.push_back(pointer);
    } catch (...) {
        records_.erase(inserted);
        throw;
    }
    repair(pointer->position);
}

bool ExpirationQueue::erase(std::string_view key) noexcept {
    const auto found = records_.find(key);
    if (found == records_.end()) return false;
    const auto position = found->second->position;
    if (position != heap_.size() - 1) swapEntries(position, heap_.size() - 1);
    heap_.pop_back();
    if (position < heap_.size()) repair(position);
    records_.erase(found);
    return true;
}

std::optional<ExpirationQueue::TimePoint> ExpirationQueue::deadline(std::string_view key) const noexcept {
    const auto found = records_.find(key);
    return found == records_.end() ? std::nullopt : std::optional<TimePoint>{found->second->item.expiresAt};
}

const ExpirationQueue::Item* ExpirationQueue::next() const noexcept {
    return heap_.empty() ? nullptr : &heap_.front()->item;
}

std::size_t ExpirationQueue::expiredCount(TimePoint now) const noexcept {
    std::size_t count = 0;
    for (const auto* record : heap_) count += record->item.expiresAt <= now;
    return count;
}

void ExpirationQueue::clear() noexcept {
    heap_.clear();
    records_.clear();
}
