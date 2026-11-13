/**
 * @file
 * @brief Move-only stored database values, distinct from RESP wire values.
 */
#ifndef MINIREDIS_REDIS_VALUE_HPP
#define MINIREDIS_REDIS_VALUE_HPP

#include "sorted_set.hpp"

#include <string>
#include <variant>

/**
 * @brief Represent stored data, not a protocol message.
 * SortedSet owns unique resources, making this variant move-only.
 * A missing key is represented by a null lookup pointer, not by an extra stored null type.
 */
struct RedisValue {
    using Storage = std::variant<std::string, SortedSet>;
    Storage data;
};

#endif
