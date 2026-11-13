#ifndef MINIREDIS_REDIS_VALUE_HPP
#define MINIREDIS_REDIS_VALUE_HPP

#include "sorted_set.hpp"

#include <string>
#include <variant>

// Stored data, independent of resp::Value used for protocol messages.
// Move-only because SortedSet owns its indexes. A missing key is not a value.
struct RedisValue {
    using Storage = std::variant<std::string, SortedSet>;
    Storage data;
};

#endif
