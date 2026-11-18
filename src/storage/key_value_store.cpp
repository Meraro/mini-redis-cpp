/**
 * @file
 * @brief Adapts map and custom HashTable operations through variant visitation.
 */
#include "key_value_store.hpp"
#include "storage/redis_value.hpp"
#include "storage/value_reclaimer.hpp"

#include <stdexcept>
#include <type_traits>
#include <utility>

KeyValueStore::KeyValueStore(Backend backend, ReclaimOptions reclaimOptions)
    : reclaimer_(reclaimOptions) {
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
        auto extracted = extractStored(key);
        if (extracted.has_value()) {
            reclaimer_.reclaim(std::move(extracted.value()));
        }
        return nullptr;
    }
    return findStored(key);
}

RedisValue* KeyValueStore::findStored(std::string_view key) {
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
    static_assert(std::is_nothrow_swappable_v<RedisValue>,
                  "Replacing values must not fail after mutation begins");
    if (auto* stored = findStored(key)) {
        // Swap without allocation: value now owns the previous contents, including expired values.
        using std::swap;
        swap(*stored, value);
        expirations_.erase(key);
        reclaimer_.reclaim(std::move(value));
        return;
    }
    // Keep key intact for schedule cancellation; failed insertion leaves metadata unchanged.
    std::visit([&](auto& store) {
        store.insert_or_assign(key, std::move(value));
    }, store_);
    expirations_.erase(key);
}

void KeyValueStore::waitForReclamation() {
    reclaimer_.waitIdle();
}

bool KeyValueStore::erase(std::string_view key, TimePoint now) {
    // Physical presence is insufficient: DEL must not count an already-expired key as removed.
    const bool expired = isExpired(key, now);
    expirations_.erase(key);
    auto extracted = extractStored(key);

    if (extracted.has_value()) {
        reclaimer_.reclaim(std::move(extracted.value()));
        return !expired;
    } else {
        return false;
    }
}

[[nodiscard]]
std::optional<RedisValue> KeyValueStore::extractStored(std::string_view key) {
    return std::visit([key](auto& store) -> std::optional<RedisValue> {
        using Store = std::decay_t<decltype(store)>;
        if constexpr (std::is_same_v<Store, Map>) {
            const auto it = store.find(key);
            if (it == store.end()) {
                return std::nullopt;
            }
            auto res = std::move(it->second);
            store.erase(it);
            return res;
        } else {
            return store.extract(key);
        }
    }, store_);
}

bool KeyValueStore::exists(std::string_view key, TimePoint now) const {
    return get(key, now) != nullptr;
}

std::size_t KeyValueStore::size(TimePoint now) const noexcept {
    // Due schedules still refer to physically stored keys until a cleanup path removes both.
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
    // Validate both duration conversion and deadline addition before performing either arithmetic.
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
    // Bound eager cleanup; lookups still hide due keys left behind when this budget is exhausted.
    std::size_t removed = 0;
    while (removed < budget) {
        const auto* item = expirations_.next();
        if (!item || item->expiresAt > now) break;
        // The schedule owns the key until both the value and its timer are erased.
        auto extracted = extractStored(item->key);
        expirations_.erase(item->key);
        if (extracted.has_value()) {
            reclaimer_.reclaim(std::move(extracted.value()));
        }

        ++removed;
    }
    return removed;
}

std::optional<KeyValueStore::TimePoint> KeyValueStore::nextExpiration() const noexcept {
    const auto* item = expirations_.next();
    return item ? std::optional<TimePoint>{item->expiresAt} : std::nullopt;
}
