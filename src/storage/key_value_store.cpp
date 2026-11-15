/**
 * @file
 * @brief Adapts map and custom HashTable operations through variant visitation.
 */
#include "key_value_store.hpp"

#include <stdexcept>
#include <type_traits>
#include <utility>

KeyValueStore::KeyValueStore(Backend backend) {
    switch (backend) {
    case Backend::Map:
        break;
    case Backend::HashTable:
        store_.emplace<HashTable>();
        break;
    default:
        throw std::invalid_argument("Unknown storage backend");
    }
}

RedisValue* KeyValueStore::get(std::string_view key, TimePoint now) {
    if (isExpired(key, now)) {
        expirations_.erase(key);
        eraseStored(key);
        return nullptr;
    }
    return std::visit([key](auto& store) -> RedisValue* {
        using Store = std::decay_t<decltype(store)>;
        if constexpr (std::is_same_v<Store, Map>) {
            const auto it = store.find(key);
            return it == store.end() ? nullptr : &it->second;
        } else {
            return store.find(key);
        }
    }, store_);
}

const RedisValue* KeyValueStore::get(std::string_view key, TimePoint now) const {
    if (isExpired(key, now)) return nullptr;
    return std::visit([key](const auto& store) -> const RedisValue* {
        using Store = std::decay_t<decltype(store)>;
        if constexpr (std::is_same_v<Store, Map>) {
            const auto it = store.find(key);
            return it == store.end() ? nullptr : &it->second;
        } else {
            return store.find(key);
        }
    }, store_);
}

void KeyValueStore::set(std::string key, RedisValue value) {
    std::visit([&](auto& store) {
        store.insert_or_assign(key, std::move(value));
    }, store_);
    expirations_.erase(key);
}

bool KeyValueStore::erase(std::string_view key, TimePoint now) {
    const bool expired = isExpired(key, now);
    expirations_.erase(key);
    const bool removed = eraseStored(key);
    return removed && !expired;
}

bool KeyValueStore::eraseStored(std::string_view key) {
    return std::visit([key](auto& store) {
        using Store = std::decay_t<decltype(store)>;
        if constexpr (std::is_same_v<Store, Map>) {
            const auto it = store.find(key);
            if (it == store.end()) {
                return false;
            }
            store.erase(it);
            return true;
        } else {
            return store.erase(key);
        }
    }, store_);
}

bool KeyValueStore::exists(std::string_view key, TimePoint now) const {
    return get(key, now) != nullptr;
}

std::size_t KeyValueStore::size(TimePoint now) const noexcept {
    return std::visit([](const auto& store) { return store.size(); }, store_) - expirations_.expiredCount(now);
}

void KeyValueStore::clear() noexcept {
    expirations_.clear();
    std::visit([](auto& store) { store.clear(); }, store_);
}

void KeyValueStore::maintenanceStep() noexcept {
    if (auto* table = std::get_if<HashTable>(&store_)) {
        table->rehashStep(kRehashWorkBudget);
    }
}

bool KeyValueStore::isExpired(std::string_view key, TimePoint now) const noexcept {
    const auto deadline = expirations_.deadline(key);
    return deadline && *deadline <= now;
}

bool KeyValueStore::expire(std::string_view key, std::chrono::milliseconds ttl, TimePoint now) {
    if (ttl.count() > 0) {
        const auto maximum = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::duration::max());
        if (ttl > maximum) throw std::out_of_range("TTL exceeds clock range");
        const auto duration = std::chrono::duration_cast<Clock::duration>(ttl);
        if (now > TimePoint::max() - duration) throw std::out_of_range("TTL exceeds clock range");
    }
    if (!get(key, now)) return false;
    if (ttl.count() <= 0) {
        return erase(key, now);
    }
    expirations_.upsert(key, now + std::chrono::duration_cast<Clock::duration>(ttl));
    return true;
}

std::int64_t KeyValueStore::ttl(std::string_view key, TimePoint now) const {
    if (!get(key, now)) return -2;
    const auto deadline = expirations_.deadline(key);
    if (!deadline) return -1;
    return std::chrono::duration_cast<std::chrono::milliseconds>(*deadline - now).count();
}

bool KeyValueStore::persist(std::string_view key, TimePoint now) {
    return get(key, now) && expirations_.erase(key);
}

std::size_t KeyValueStore::processExpired(TimePoint now, std::size_t budget) {
    std::size_t removed = 0;
    while (removed < budget) {
        const auto* item = expirations_.next();
        if (!item || item->expiresAt > now) break;
        // The schedule owns the key until both the value and its timer are erased.
        eraseStored(item->key);
        expirations_.erase(item->key);
        ++removed;
    }
    return removed;
}

std::optional<KeyValueStore::TimePoint> KeyValueStore::nextExpiration() const noexcept {
    const auto* item = expirations_.next();
    return item ? std::optional<TimePoint>{item->expiresAt} : std::nullopt;
}
