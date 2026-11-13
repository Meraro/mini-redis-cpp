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

RedisValue* KeyValueStore::get(std::string_view key) {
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

const RedisValue* KeyValueStore::get(std::string_view key) const {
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
        store.insert_or_assign(std::move(key), std::move(value));
    }, store_);
}

bool KeyValueStore::erase(std::string_view key) {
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

bool KeyValueStore::exists(std::string_view key) const {
    return get(key) != nullptr;
}

std::size_t KeyValueStore::size() const noexcept {
    return std::visit([](const auto& store) { return store.size(); }, store_);
}

void KeyValueStore::clear() noexcept {
    std::visit([](auto& store) { store.clear(); }, store_);
}

void KeyValueStore::maintenanceStep() noexcept {
    if (auto* table = std::get_if<HashTable>(&store_)) {
        table->rehashStep(kRehashWorkBudget);
    }
}
